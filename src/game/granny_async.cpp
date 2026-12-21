#include "game/granny_async.h"
#include "game/d3d_stats.h"
#include "game/granny_parallel.h"
#include "config/debug.h"
#include "config/render.h"
#include "log.h"
#include "patch.h"
#include "profiler.h"

#include <windows.h>
#include <float.h>
#include <intrin.h>
#include <xmmintrin.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
    using AdvanceTimeFn = int(__stdcall*)(void* handle, double seconds);

    AdvanceTimeFn g_origAdvanceTime = nullptr;
    void** g_originals = nullptr;           // original import targets, jumped to by the stubs

    HANDLE g_jobEvent = nullptr;            // auto reset: a job is ready
    HANDLE g_idleEvent = nullptr;           // manual reset: set while no job runs
    std::atomic<bool> g_busy{false};
    DWORD g_workerId = 0;
    void* g_jobHandle = nullptr;
    double g_jobSeconds = 0.0;
    unsigned g_jobFpu = 0;                  // the caller's x87 control word and MXCSR, for identical results
    unsigned g_jobMxcsr = 0;

    // Diagnostics, read once every few seconds.
    std::atomic<int64_t> g_advanceTicks{0}, g_waitTicks{0};
    std::atomic<uint32_t> g_jobs{0}, g_waits{0};
    std::atomic<bool> g_firstWaitPending{false};
    std::mutex g_siteMutex;
    std::unordered_map<uintptr_t, uint32_t> g_firstWaitSites;   // where the game first waited after a job started

    int64_t qpc()
    {
        LARGE_INTEGER v;
        QueryPerformanceCounter(&v);
        return v.QuadPart;
    }

    void waitIdle(uintptr_t caller)
    {
        if (!g_busy.load(std::memory_order_acquire) || GetCurrentThreadId() == g_workerId)
        {
            return;
        }
        const int64_t start = qpc();
        const int64_t startTsc = D3DStats::now();
        WaitForSingleObject(g_idleEvent, INFINITE);
        g_waitTicks.fetch_add(qpc() - start, std::memory_order_relaxed);
        if (D3DStats::isRenderThread())
        {
            D3DStats::addTime(D3DStats::TAnimationWait, D3DStats::now() - startTsc);
        }
        g_waits.fetch_add(1, std::memory_order_relaxed);
        if (g_firstWaitPending.exchange(false))
        {
            std::scoped_lock lock(g_siteMutex);
            ++g_firstWaitSites[caller];
        }
    }

    // Entered from the generated stubs, first thing in the Granny call: [esp] returns into the stub,
    // [esp + 4] is the game's return address. Clobbers only what a stdcall callee may clobber.
    void __cdecl waitFromStub()
    {
        waitIdle(reinterpret_cast<uintptr_t>(*(static_cast<void**>(_AddressOfReturnAddress()) + 1)));
    }

    // Granny's own entry guard (every API function: lock inc byte [0x1006CB38], then spin until the dword is 1) is no
    // lock: two threads entering together both see 2 and spin forever (seen: the presenting thread and the game's main
    // thread, the game frozen at two cores). A real lock around every Granny call keeps one thread inside at a time.
    CRITICAL_SECTION g_grannyLock;
    struct Returns
    {
        void* at[64];
        uint32_t depth = 0;
    };
    thread_local Returns t_returns;

    // From the stubs, after waitFromStub: takes the lock and makes the Granny call return through leaveThunk.
    void leaveThunk();
    void __cdecl enterFromStub()
    {
        EnterCriticalSection(&g_grannyLock);
        void** ret = static_cast<void**>(_AddressOfReturnAddress()) + 1;
        Returns& r = t_returns;
        if (r.depth < 64)
        {
            r.at[r.depth++] = *ret;
            *ret = reinterpret_cast<void*>(&leaveThunk);
        }
        else
        {
            LeaveCriticalSection(&g_grannyLock);     // nested too deep: this call goes unguarded
        }
    }

    void* __cdecl leaveGranny()
    {
        Returns& r = t_returns;
        void* ret = r.at[--r.depth];
        LeaveCriticalSection(&g_grannyLock);
        return ret;
    }

    // The Granny call returned here: eax, edx, ecx (and st0) as it left them, then on to the game's return address.
    __declspec(naked) void leaveThunk()
    {
        __asm
        {
            push eax
            push eax
            push edx
            push ecx
            call leaveGranny
            mov [esp + 12], eax
            pop ecx
            pop edx
            pop eax
            ret
        }
    }

    int __stdcall asyncAdvanceTime(void* handle, double seconds)
    {
        waitIdle(reinterpret_cast<uintptr_t>(_ReturnAddress()));
        if (GetCurrentThreadId() == g_workerId)
        {
            EnterCriticalSection(&g_grannyLock);
            const int result = g_origAdvanceTime(handle, seconds);
            LeaveCriticalSection(&g_grannyLock);
            return result;
        }
        g_jobHandle = handle;
        g_jobSeconds = seconds;
        g_jobFpu = _control87(0, 0);
        g_jobMxcsr = _mm_getcsr();
        ResetEvent(g_idleEvent);
        g_busy.store(true, std::memory_order_release);
        g_firstWaitPending.store(true);
        SetEvent(g_jobEvent);
        return 0;   // the only caller (0x401953) ignores the result
    }

    DWORD WINAPI worker(LPVOID)
    {
        for (;;)
        {
            WaitForSingleObject(g_jobEvent, INFINITE);
            _control87(g_jobFpu, _MCW_PC | _MCW_RC | _MCW_EM);
            _mm_setcsr(g_jobMxcsr);
            const int64_t start = qpc();
            EnterCriticalSection(&g_grannyLock);
            g_origAdvanceTime(g_jobHandle, g_jobSeconds);
            LeaveCriticalSection(&g_grannyLock);
            g_advanceTicks.fetch_add(qpc() - start, std::memory_order_relaxed);
            g_jobs.fetch_add(1, std::memory_order_relaxed);
            g_busy.store(false, std::memory_order_release);
            SetEvent(g_idleEvent);
        }
    }

    const IMAGE_IMPORT_DESCRIPTOR* grannyImports(uint8_t* base)
    {
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp)
        {
            if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), "granny.dll") == 0)
            {
                return imp;
            }
        }
        return nullptr;
    }
}

void GrannyAsync::install()
{
    InitializeCriticalSectionAndSpinCount(&g_grannyLock, 4000);
    const bool async = Config::render.asyncAnimation;
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    const IMAGE_IMPORT_DESCRIPTOR* imp = grannyImports(base);
    if (!imp)
    {
        LOG("Animation: granny.dll imports not found, staying synchronous");
        return;
    }
    auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->OriginalFirstThunk);
    auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
    size_t count = 0;
    while (names[count].u1.AddressOfData)
    {
        ++count;
    }

    // Per import: call waitFromStub; call enterFromStub; jmp [original].
    constexpr size_t kStubSize = 16;
    auto* stubs = static_cast<uint8_t*>(VirtualAlloc(nullptr, count * kStubSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    g_originals = new void*[count];
    if (!stubs)
    {
        LOG("Animation: no memory for stubs, staying synchronous");
        return;
    }
    std::vector<std::pair<uintptr_t, void*>> patches;
    for (size_t i = 0; i < count; ++i)
    {
        void* original = reinterpret_cast<void*>(slots[i].u1.Function);
        const char* name = IMAGE_SNAP_BY_ORDINAL(names[i].u1.Ordinal)
            ? ""
            : reinterpret_cast<const char*>(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData)->Name);
        if (async && std::strcmp(name, "_GrannyAdvanceTime@12") == 0)
        {
            g_origAdvanceTime = reinterpret_cast<AdvanceTimeFn>(original);
            patches.emplace_back(reinterpret_cast<uintptr_t>(&slots[i].u1.Function), reinterpret_cast<void*>(&asyncAdvanceTime));
            continue;
        }
        g_originals[i] = original;
        uint8_t* stub = stubs + i * kStubSize;
        stub[0] = 0xE8;
        const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&waitFromStub) - reinterpret_cast<uintptr_t>(stub + 5));
        std::memcpy(stub + 1, &rel, 4);
        stub[5] = 0xE8;
        const int32_t relEnter = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&enterFromStub) - reinterpret_cast<uintptr_t>(stub + 10));
        std::memcpy(stub + 6, &relEnter, 4);
        stub[10] = 0xFF;
        stub[11] = 0x25;
        void** target = &g_originals[i];
        std::memcpy(stub + 12, &target, 4);
        patches.emplace_back(reinterpret_cast<uintptr_t>(&slots[i].u1.Function), stub);
    }
    DWORD old = 0;
    VirtualProtect(stubs, count * kStubSize, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), stubs, count * kStubSize);
    if (!async || !g_origAdvanceTime)
    {
        for (const auto& [slot, target] : patches)
        {
            Patch::write(slot, &target, sizeof(target));
        }
        LOG("Animation: synchronous{}, {} Granny imports behind one lock", async ? " (GrannyAdvanceTime not imported)" : "",
            count);
        return;
    }

    g_jobEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_idleEvent = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    HANDLE thread = CreateThread(nullptr, 0, &worker, nullptr, 0, &g_workerId);
    if (!g_jobEvent || !g_idleEvent || !thread)
    {
        LOG("Animation: worker thread could not start, staying synchronous");
        return;
    }
    // Animation finishing late holds up the frame: keep up with the render thread.
    SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
    CloseHandle(thread);
    if (Config::debug.profiler)
    {
        Profiler::addThread(g_workerId);
    }

    for (const auto& [slot, target] : patches)
    {
        Patch::write(slot, &target, sizeof(target));
    }
    LOG("Animation: GrannyAdvanceTime runs on worker thread {}, {} other Granny imports wait for it, all behind one lock",
        g_workerId, count - 1);
}

void GrannyAsync::onFrame()
{
    static uint32_t frames = 0;
    static int64_t lastReport = 0;
    if (!g_origAdvanceTime)
    {
        return;
    }
    ++frames;
    const int64_t now = qpc();
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    if (!lastReport)
    {
        lastReport = now;
        return;
    }
    if (now - lastReport < 5 * freq.QuadPart)
    {
        return;
    }
    lastReport = now;
    // DDrawCompat limits the process to one CPU by default (CpuAffinity = 1); then nothing runs in parallel.
    DWORD_PTR process = 0, system = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &process, &system);
    static DWORD_PTR loggedMask = 0;
    if (process != loggedMask)
    {
        loggedMask = process;
        LOG("Animation: process may use {} of {} CPUs (mask {:x}){}", __popcnt(static_cast<unsigned>(process)),
            __popcnt(static_cast<unsigned>(system)), process,
            __popcnt(static_cast<unsigned>(process)) < 2 ? ": the worker can't run in parallel (DDrawCompat CpuAffinity)" : "");
    }
    const double ms = 1000.0 / static_cast<double>(freq.QuadPart) / std::max<uint32_t>(frames, 1);
    std::vector<std::pair<uintptr_t, uint32_t>> sites;
    {
        std::scoped_lock lock(g_siteMutex);
        sites.assign(g_firstWaitSites.begin(), g_firstWaitSites.end());
        g_firstWaitSites.clear();
    }
    std::sort(sites.begin(), sites.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string top;
    for (size_t i = 0; i < std::min<size_t>(sites.size(), 4); ++i)
    {
        top += Fmt::format(" {:08x} x{}", sites[i].first, sites[i].second);
    }
    // What the walk holds now (0 and 0 when AnimationThreads is off): it grows over a session when the game keeps
    // controls or skeletons alive (the advance went from 2 to 11 ms in A4's 47 h).
    const GrannyParallel::WalkSize walk = GrannyParallel::lastWalk();
    LOG("Animation: per frame advance {:.2f} ms on the worker, game waited {:.2f} ms ({:.1f} waits); {} controls on {} "
        "skeletons; first waits at{}",
        g_advanceTicks.exchange(0) * ms, g_waitTicks.exchange(0) * ms,
        static_cast<double>(g_waits.exchange(0)) / std::max<uint32_t>(frames, 1), walk.controls, walk.skeletons,
        top.empty() ? " -" : top);
    g_jobs.exchange(0);
    frames = 0;
}

namespace
{
    using GetModelFn = uintptr_t(__fastcall*)(void* self, void* edx, uint32_t a, uint32_t b);   // thiscall, ret 8
    GetModelFn g_origGetModel = nullptr;

    uintptr_t __fastcall hookGetModel(void* self, void* edx, uint32_t a, uint32_t b)
    {
        waitIdle(reinterpret_cast<uintptr_t>(_ReturnAddress()));
        return g_origGetModel(self, edx, a, b);
    }
}

namespace
{
    // bindTextures (0x401BE0) drains Granny's global new-texture queue and formats each
    // entry's name with sprintf("%s.TGA"). The name points into the .grn that registered
    // the texture; if that file was freed before the queue drained (e.g. a weapon model
    // replaced right after a slot switch) the pointer dangles and sprintf faults (4502AE).
    constexpr uintptr_t kTgaSprintfCall = 0x401C57;
    constexpr uintptr_t kSprintf = 0x849AE1;
    using SprintfFn = int(__cdecl*)(char*, const char*, ...);

    bool readableName(const char* name)
    {
        if (!name)
        {
            return false;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                             PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        {
            return false;
        }
        const auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        for (size_t i = 0; i < 64; ++i)
        {
            if (reinterpret_cast<uintptr_t>(name + i) >= end)
            {
                return false;
            }
            const auto c = static_cast<unsigned char>(name[i]);
            if (c == 0)
            {
                return i > 0;
            }
            if (c < 0x20 || c > 0x7E)
            {
                return false;
            }
        }
        return false;
    }

    int __cdecl guardedTgaName(char* buf, const char* fmt, const char* name)
    {
        if (!readableName(name))
        {
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) < 20)
            {
                LOG("GrannyAsync: dangling texture name {:08x} in bindTextures, skipped", reinterpret_cast<uintptr_t>(name));
            }
            name = "x";   // a file that does not exist; the loop must still drain the queue
        }
        return reinterpret_cast<SprintfFn>(kSprintf)(buf, fmt, name);
    }
}

void GrannyAsync::installModelGuard()
{
    Patch::hook(g_origGetModel, static_cast<uintptr_t>(0x411F50), &hookGetModel, "cGrannyModelManager::getModel");

    const auto* site = reinterpret_cast<const uint8_t*>(kTgaSprintfCall);
    int32_t rel = 0;
    std::memcpy(&rel, site + 1, 4);
    if (site[0] == 0xE8 && kTgaSprintfCall + 5 + rel == kSprintf &&
        Patch::redirectCall(kTgaSprintfCall, reinterpret_cast<const void*>(&guardedTgaName)))
    {
        LOG("GrannyAsync: texture-name guard installed");
    }
    else
    {
        LOG("GrannyAsync: texture-name guard not installed (unexpected bytes at {:08x})", kTgaSprintfCall);
    }
}

GrannyAsync::ModelLock::ModelLock()
{
    const uintptr_t granny = *reinterpret_cast<const uintptr_t*>(0xAA42C4);
    if (granny)
    {
        cs = reinterpret_cast<void*>(granny + 0x10);
        EnterCriticalSection(static_cast<CRITICAL_SECTION*>(cs));
    }
}

GrannyAsync::ModelLock::~ModelLock()
{
    if (cs)
    {
        LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(cs));
    }
}
