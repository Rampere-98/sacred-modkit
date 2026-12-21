#include "game/save_zlib.h"
#include "log.h"
#include "patch.h"

#include <cstdint>
#include <cstring>

bool SaveZlib::install(int level)
{
    if (level < 1 || level > 9)
    {
        return false;
    }
    // `push 9; add ecx, eax` before `call compress2` (0x664CD0, at 0x6075CF) in the chunk compressor 0x607520 (the Items,
    // Particles and Quest blocks of cEngine::save), in the unpacked exe in memory.
    constexpr uintptr_t kPushLevel = 0x6075C3;
    constexpr uintptr_t kCall = 0x6075CF;
    constexpr uintptr_t kCompress2 = 0x664CD0;
    if (!Patch::verify(kPushLevel, {0x6A, 0x09, 0x03, 0xC8}))
    {
        LOG("SaveZlib: the save compressor is not where level 9 is pushed: left as it is");
        return false;
    }
    // The call after it must go to compress2: a `push 9` of another build that happens to match is left alone.
    int32_t rel = 0;
    std::memcpy(&rel, reinterpret_cast<const void*>(kCall + 1), sizeof(rel));
    if (*reinterpret_cast<const uint8_t*>(kCall) != 0xE8 || kCall + 5 + static_cast<uintptr_t>(rel) != kCompress2)
    {
        LOG("SaveZlib: the call after the pushed level is not to compress2: left as it is");
        return false;
    }
    if (level == 9)
    {
        LOG("SaveZlib: level 9 asked, the game's own: left as it is");
        return true;
    }
    const uint8_t code[] = {0x6A, static_cast<uint8_t>(level)};
    const bool ok = Patch::write(kPushLevel, code, sizeof(code));
    LOG("SaveZlib: the game's save compresses at zlib level {} instead of 9: {}", level, ok ? "done" : "FAILED");
    return ok;
}
