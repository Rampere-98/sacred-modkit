#include "mind.h"
#include "hero_profile.h"
#include "game/act.h"
#include "game/agent_save.h"
#include "game/cheats.h"
#include "game/aim_assist.h"
#include "game/auto_attack.h"
#include "game/slot_retry.h"
#include "game/gear.h"
#include "game/combat_state.h"
#include "game/hero_build.h"
#include "game/tactics.h"
#include "game/granny_async.h"
#include "game/map_memory.h"
#include "game/modkit_menu.h"
#include "input/inject.h"
#include "log.h"
#include "sacred/object.h"
#include "sacred/ui.h"
#include "sig.h"

#include <imgui.h>
#include <algorithm>
#include <mutex>
#include <cmath>
#include <vector>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <format>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>

using namespace Sacred;

// Addresses and layouts: docs/ITEMS_RE.md (ENG build; found by their bytes).
namespace
{
    struct Settings
    {
        bool equip = true;
        bool sell = false;
        bool buy = false;
        int keepGoldPercent = 50;   // buying spends at most the rest
        bool trips = true;      // to a merchant when the backpack is full
        bool runes = true;
        bool scrolls = true;
        bool weaponSlots = true;    // fill the weapon slots and fight with the best one against each enemy    // read the scrolls and books of the backpack (the encyclopedia: monsters, the undead)      // read the runes in the backpack (learn the art, or a level more)
    };
    Settings g_settings;

    uintptr_t g_inventoryPtr = 0, g_typeMgrPtr = 0;     // the globals holding cInventory* and the type manager
    uintptr_t g_getEntry = 0, g_findFree = 0, g_putItem = 0, g_removeItem = 0, g_typeSize = 0, g_getInfo = 0,
              g_getValue = 0, g_equip = 0, g_getEquipped = 0, g_canUse = 0, g_slotAccepts = 0, g_price = 0,
              g_addGoldCall = 0, g_useItem = 0, g_mouseClear = 0;
    uintptr_t g_addGold = 0;
    const Sig::Entry kSigs[] = {
        {"cInventory", "8B 35 ?? ?? ?? ?? 85 F6 74 1A 8B CE C7 05 ?? ?? ?? ?? 00 00 00 00 E8 ?? ?? ?? ?? 56 E8 ?? ?? ?? ?? 83 C4 04 5E C3 90 90 90 90 90 90 90 90 90 8B 44 24 04 66 3D 20 00", 2,
            Sig::Take::Abs32, &g_inventoryPtr},
        {"typeMgr", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28", 2, Sig::Take::Abs32, &g_typeMgrPtr},
        {"getEntry", "8B 44 24 04 66 3D 20 00 73 1B 25 FF FF 00 00", 0, Sig::Take::Match, &g_getEntry},
        {"findFree", "8A 44 24 10 53 55 56 57 8B F9 84 C0", 0, Sig::Take::Match, &g_findFree},
        {"putItem", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 78 53 8B", 0,
            Sig::Take::Match, &g_putItem},
        {"removeItem", "83 EC 08 53 55 56 57 8B F9 33 D2 33 C0", 0, Sig::Take::Match, &g_removeItem},
        {"typeSize", "8B 44 24 04 53 56 ?? ?? ?? ?? 00 57 7D 36", 0, Sig::Take::Match, &g_typeSize},
        {"getInfo", "66 8B 44 24 04 56 66 3D FF FF 0F 85", 0, Sig::Take::Match, &g_getInfo},
        {"getValue", "55 56 8B F1 6A FF E8 ?? ?? ?? ?? 8B E8", 0, Sig::Take::Match, &g_getValue},
        {"equip", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 ?? ?? ?? ?? 00 00 53 55 8B ?? ?? ?? ?? 00 00 33 DB 56 66 83 FD 12",
            0, Sig::Take::Match, &g_equip},
        {"getEquipped", "8B 44 24 04 56 ?? ?? ?? ?? 00 8D ?? ?? ?? ?? 00 00", 0, Sig::Take::Match, &g_getEquipped},
        {"canUseItem", "8B 44 24 04 56 57 6A 00 68 ?? ?? ?? ?? 8B F9 8B 0D ?? ?? ?? ?? 68 ?? ?? ?? ?? 6A 00 50 E8 ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 8B F0 83 C4 14 85 F6 0F 84", 0,
            Sig::Take::Match, &g_canUse},
        {"slotAccepts", "53 56 8B 74 24 10 32 DB 81 FE 00 16 00 00", 0, Sig::Take::Match, &g_slotAccepts},
        {"price", "8B 44 24 04 8B 0D ?? ?? ?? ?? 56 57", 0, Sig::Take::Match, &g_price},
        // addGold (ENG 0057FD80) has a twin of the same bytes; it is taken from a call to it (the horse's healing).
        {"addGoldCall", "E8 ?? ?? ?? ?? 8B 56 0C 8B CB 52 E8 ?? ?? ?? ??", 0, Sig::Take::Match, &g_addGoldCall},
        // cCreature::useItem(id) (ENG 0054AA80): what a right click in the backpack does, also playing alone (it sends
        // the item the use event; a rune then learns its art or raises it, and goes from the backpack once used).
        {"useItem", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 48 53 8B 5C 24 5C", 0,
            Sig::Take::Match, &g_useItem},
    };
    bool g_ready = false;

    using GetEntry = uint8_t*(__fastcall*)(void* inv, void*, int idx, int idx2);
    using FindFree = uint8_t(__fastcall*)(uint8_t* entry, void*, int w, int h, uint16_t* cell, int zero);
    using PutItem = uint8_t(__fastcall*)(uint8_t* entry, void*, int cell, uint32_t id, int w, int h, int net);
    using RemoveItem = uint8_t(__fastcall*)(uint8_t* entry, void*, uint32_t id, int net);
    using TypeSize = void(__fastcall*)(void* typeMgr, void*, uint32_t type, int* w, int* h);
    using GetInfo = uint8_t*(__fastcall*)(cObject* item, void*, int idx);
    using GetValue = uint32_t(__fastcall*)(cObject* item, void*);
    using Equip = uint32_t(__fastcall*)(cCreature* c, void*, int slot, uint32_t id, int net);
    using GetEquipped = uint32_t(__fastcall*)(cCreature* c, void*, int slot);
    using CanUse = uint8_t(__fastcall*)(cCreature* c, void*, uint32_t id, int classOnly);
    using SlotAccepts = uint8_t(__fastcall*)(void* typeMgr, void*, int slot, uint32_t type);
    using Price = uint32_t(__fastcall*)(void* inv, void*, uint32_t id, int buy);
    using AddGold = void(__fastcall*)(void* stats, void*, int delta);
    using UseItem = uint8_t(__fastcall*)(cCreature* c, void*, uint32_t id);
    using MouseClear = void(__fastcall*)(void* mouse, void*);

    // Runes: cItemUpgrade (vtable ENG 00891D90), types 0x14FF..0x1696. Each tried once: one of another class, or a
    // requirement not met, stays in the backpack and is not tried again.
    constexpr uintptr_t kRuneVtable = 0x891D90;
    // Runes tried, with the hero's level then: one refused (a level requirement) is tried again once the hero has
    // gone up a level (the player, 2026-11-09: runes are to be used as soon as they can be).
    std::unordered_map<uint32_t, int> g_runesTried;

    template <class F>
    F fn(uintptr_t a)
    {
        return reinterpret_cast<F>(a);
    }

    constexpr size_t kStats = 0x3A8;
    constexpr size_t kGold = kStats + 0x46;
    std::unordered_map<uint32_t, DWORD> g_takenOff;   // items taken off by an upgrade: when (game thread only)
    // Against the gear swinging (the player's game, 2026-11-13: two items took each other's place in slot 17 every
    // 1.5 s for 13 minutes, 368 times; one sold for 2 316 and bought back 6 s later for 11 242): an item taken off is
    // not put on again for 10 minutes, one sold is never bought back, one bought is not sold for an hour.
    std::unordered_map<uint32_t, DWORD> g_noPutOn, g_bought;
    // The weapons the agent put in a weapon slot this run (the reviewer, P5: a slot the player made is never emptied).
    std::unordered_set<uint32_t> g_agentPut;
    // The weapons seen in the hero's weapon slots or hands in the last 30 min (Gear's work, about once a second): his
    // own, picked up again whatever their grade if they land on the ground (A2, 2026-11-17: a bow and a crossbow thrown
    // by Throwing Blades, left lying as «white»).
    std::unordered_map<uint32_t, DWORD> g_heldAt;
    std::mutex g_heldLock;

    void noteHeld(const cCreature* hero, const uint8_t* pack)
    {
        const DWORD now = GetTickCount();
        const auto* equipment = reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x1A4);
        std::lock_guard lock(g_heldLock);
        const auto note = [&](uint32_t id) {
            if (id)
            {
                g_heldAt[id] = now;
            }
        };
        for (int slot = 0; slot < 5; ++slot)
        {
            note(*reinterpret_cast<const uint32_t*>(pack + 0xC18 + slot * 0x18));
            note(*reinterpret_cast<const uint32_t*>(pack + 0xC18 + slot * 0x18 + 0xC));
        }
        note(equipment[12]);
        note(equipment[13]);
        note(equipment[14]);
        if (g_heldAt.size() > 64)
        {
            std::erase_if(g_heldAt, [&](const auto& e) { return now - e.second > 1800000; });
        }
    }
    std::unordered_set<uint32_t> g_sold;
    // The hero values his money (the owner, 2026-11-17 14:30: «el agente también tiene que saber valorizar su
    // dinero»; A7 bought a healing potion for 256 and sold it for 91, in a loop). Each trade by item type: none sold
    // that was bought in the last 30 min, none bought that was sold then; a type bought and sold twice in 10 min is
    // left out of trade for an hour. The gold in and out by reason, logged every hour.
    struct Trade
    {
        DWORD at = 0;
        bool buy = false;
        uint32_t type = 0;
    };
    std::deque<Trade> g_trades;
    std::unordered_map<uint32_t, DWORD> g_typeFrozen;   // type -> until
    std::unordered_map<std::string, uint64_t> g_goldIn, g_goldOut;
    DWORD g_ledgerSince = 0;
    bool tradeBlocked(bool buy, uint32_t type)
    {
        const DWORD now = GetTickCount();
        if (const auto f = g_typeFrozen.find(type); f != g_typeFrozen.end())
        {
            if (static_cast<int>(now - f->second) < 0)
            {
                return true;
            }
            g_typeFrozen.erase(f);
        }
        return std::any_of(g_trades.begin(), g_trades.end(), [&](const Trade& t) {
            return t.type == type && t.buy != buy && now - t.at < 1800000;
        });
    }
    void noteTrade(bool buy, uint32_t type, uint32_t price, const std::string& why)
    {
        const DWORD now = GetTickCount();
        while (!g_trades.empty() && now - g_trades.front().at > 3600000)
        {
            g_trades.pop_front();
        }
        g_trades.push_back({now, buy, type});
        (buy ? g_goldOut : g_goldIn)[why] += price;
        if (type)
        {
            int bought = 0, sold = 0;
            for (const Trade& t : g_trades)
            {
                if (t.type == type && now - t.at < 600000)
                {
                    ++(t.buy ? bought : sold);
                }
            }
            if (bought >= 2 && sold >= 2 && !g_typeFrozen.count(type))
            {
                g_typeFrozen[type] = now + 3600000;
                LOG("Gear: type {:x} bought {} and sold {} times in 10 min: a buy-and-sell loop, its trade stopped for 1 h",
                    type, bought, sold);
            }
        }
        if (!g_ledgerSince)
        {
            g_ledgerSince = now;
        }
        else if (now - g_ledgerSince > 3600000)
        {
            const auto list = [](const std::unordered_map<std::string, uint64_t>& m) {
                std::string out;
                uint64_t total = 0;
                for (const auto& [k, v] : m)
                {
                    out += (out.empty() ? "" : ", ") + k + " " + std::to_string(v);
                    total += v;
                }
                return std::to_string(total) + (out.empty() ? "" : " (" + out + ")");
            };
            LOG("Gear: gold in the last {} min: in {}; out {}", (now - g_ledgerSince) / 60000, list(g_goldIn),
                list(g_goldOut));
            g_goldIn.clear();
            g_goldOut.clear();
            g_ledgerSince = now;
        }
    }
    // The gold kept back for upgrades by the hero's level (500 a level, from level 5): small buys (potions past the
    // need, the other potions) do not spend it; the upgrades and the craftsmen do.
    uint32_t upgradeReserve()
    {
        const int level = HeroProfile::current().level;
        return level >= 5 ? static_cast<uint32_t>(level) * 500u : 0u;
    }
    bool merchantTakes(uint32_t type);
    int tabFor(uint32_t type);
    bool packFull(uint8_t* pack);
    bool packNearlyFull(uint8_t* pack);
    // The trades (+0x200's bits) of the creatures on the screen within 1500 px of the hero, read on the presenting
    // thread twice a second (Gear::onFrame); 0x1000 smith, 0x2000 merchant, 0x4000 combo master, 0x4000000 stable.
    std::atomic<uint32_t> g_tradesNear{0};
    constexpr size_t kItemType = 0x10;
    constexpr size_t kItemFlags = 0x14;
    constexpr uint32_t kQuestItem = 0x800;
    constexpr int kSlots = 18;          // 0..17; 18 is the mount
    constexpr int kFirstStockPage = 0x14, kStockPages = 3;
    constexpr size_t kTrade = 0x23000;  // cInventory: the merchant traded with, 0 for none

    void* inventory() { return g_inventoryPtr ? *reinterpret_cast<void**>(g_inventoryPtr) : nullptr; }
    void* typeMgr() { return g_typeMgrPtr ? *reinterpret_cast<void**>(g_typeMgrPtr) : nullptr; }

    uint8_t* entryOf(int idx)
    {
        void* inv = inventory();
        return inv ? fn<GetEntry>(g_getEntry)(inv, nullptr, idx & 0xFFFF, idx & 0xFFFF) : nullptr;
    }

    // The backpack grid: cells of 12 bytes from +0x18, width/height at +0x115C/+0x115E.
    template <class F>
    void eachItem(uint8_t* entry, F&& f)
    {
        const int w = *reinterpret_cast<uint16_t*>(entry + 0x115C), h = *reinterpret_cast<uint16_t*>(entry + 0x115E);
        if (w <= 0 || h <= 0 || w * h > 0x100)
        {
            return;
        }
        for (int i = 0; i < w * h; ++i)
        {
            const uint8_t* cell = entry + 0x18 + 12 * i;
            const uint32_t id = *reinterpret_cast<const uint32_t*>(cell);
            // Only the item's top-left cell holds its id (+4 bit 0 marks every occupied cell, that one too: seen live).
            if (id)
            {
                f(id, i, static_cast<int>(cell[5]), static_cast<int>(cell[6]));
            }
        }
    }

    struct Worth
    {
        float primary = 0.0f;   // weapon damage (mean of min and max, all kinds) or armor (all kinds)
        float mods = 0.0f;      // its bonus modifiers' strengths, summed
        float score = 0.0f;     // primary + mods: what pieces are compared by
        float value = 0.0f;     // the game's value: the tie-breaker
        int set = -1;           // the set it belongs to (index in the game's set table), -1 none
        bool weapon = false;
        int grade = -1;         // rarity level: 0..15 (white 0-4, blue 5-11, yellow 12-14, unique 15), 16 set, -1 unknown
        bool exclusive = false; // only the hero's class may wear it (ownClassOnly)
        uint32_t id = 0;
    };
    bool ownClassOnly(cCreature* hero, uint32_t id);
    int gradeOf(uint32_t id, bool equipment);
    int rarityLevel(uint32_t id);

    // The game's sets (bin\sets.bin, loaded to typeMgr +0x563244 .. +0x563248): records of 0x70 bytes, the pieces'
    // info ids (the item's info +0x00) at +0x00..+0x24, 0 ending. Seen live: 0x54E in set 6, Lilith's wings in set 7.
    // (The weapon-info record's +0x23 is 0 on set pieces too: not the set id.) Read once.
    int setOf(uint32_t infoId)
    {
        static std::unordered_map<uint32_t, int> sets;
        static bool read = false;
        if (!read)
        {
            const uint8_t* types = static_cast<const uint8_t*>(typeMgr());
            const uint8_t* begin = types ? *reinterpret_cast<const uint8_t* const*>(types + 0x563244) : nullptr;
            const uint8_t* end = types ? *reinterpret_cast<const uint8_t* const*>(types + 0x563248) : nullptr;
            if (begin && end > begin && (end - begin) % 0x70 == 0 && (end - begin) / 0x70 < 1000)
            {
                for (int s = 0; s < (end - begin) / 0x70; ++s)
                {
                    const uint32_t* ids = reinterpret_cast<const uint32_t*>(begin + s * 0x70);
                    for (int i = 0; i < 10 && ids[i] && ids[i] != 0xCCCCCCCC; ++i)
                    {
                        sets.emplace(ids[i], s);
                    }
                }
                read = true;
                LOG("Gear: {} sets, {} set pieces", (end - begin) / 0x70, sets.size());
            }
        }
        const auto it = sets.find(infoId);
        return it == sets.end() ? -1 : it->second;
    }

    // A piece's resistances (Manolito, block BH 4): its base at info+0x32..+0x38 (physical, fire, magic, poison) and the
    // flat bonuses 0x321..0x324 with the mark 0x8000 (of 8 bonuses: marks u16 +0x3A+2i, id u16 +0x4A+4i, scale u8
    // +0x4C+4i, strength s16 +0x6A+2i; scale 1-6 times an attribute's hundredth). The percentages and set bonuses left
    // out (not seen on a real item yet).
    void resistOf(const cCreature* hero, uint32_t id, float out[4])
    {
        std::fill(out, out + 4, 0.0f);
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects && id ? objects->object(id) : nullptr;
        const uint8_t* info = item && g_getInfo ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        if (!info)
        {
            return;
        }
        const auto* base = reinterpret_cast<const int16_t*>(info + 0x32);
        for (int k = 0; k < 4; ++k)
        {
            out[k] = static_cast<float>(std::max<int16_t>(base[k], 0));
        }
        const uint8_t* st = hero ? reinterpret_cast<const uint8_t*>(hero) + kStats : nullptr;
        static constexpr size_t kAttribute[7] = {0, 0x10, 0x14, 0x12, 0x16, 0x18, 0x1A};
        for (int i = 0; i < 8; ++i)
        {
            const uint16_t marks = *reinterpret_cast<const uint16_t*>(info + 0x3A + 2 * i);
            const uint16_t bonus = *reinterpret_cast<const uint16_t*>(info + 0x4A + 4 * i);
            const uint8_t scale = info[0x4C + 4 * i];
            const int16_t strength = *reinterpret_cast<const int16_t*>(info + 0x6A + 2 * i);
            if (bonus < 0x321 || bonus > 0x324 || !(marks & 0x8000) || ((marks & 0xFF) != 0 && (marks & 0xFF) != 0x0D))
            {
                continue;
            }
            float v = strength;
            if (scale >= 1 && scale <= 6 && st)
            {
                v = strength * *reinterpret_cast<const uint16_t*>(st + kAttribute[scale]) * 0.01f;
            }
            out[bonus - 0x321] += std::max(v, 0.0f);
        }
    }

    // The damage each region's creatures deal, % physical / fire / magic / poison (Manolito, block BH 5:
    // docs/Sacred/Regiones-dano.tsv, by how many of its sectors each creature kind fills: an order of magnitude).
    constexpr int8_t kRegionDamage[][4] = {
        {0, 0, 0, 0},
        {91, 0, 3, 6},
        {74, 1, 12, 14},
        {54, 0, 27, 19},
        {76, 0, 13, 12},
        {79, 0, 4, 17},
        {61, 0, 25, 14},
        {72, 0, 10, 18},
        {76, 0, 0, 24},
        {73, 1, 2, 24},
        {89, 6, 2, 4},
        {70, 1, 17, 12},
        {64, 0, 20, 16},
        {28, 0, 38, 34},
        {79, 9, 5, 6},
        {71, 0, 2, 28},
        {28, 0, 38, 34},
        {50, 0, 40, 10},
        {93, 0, 4, 3},
        {0, 0, 0, 0},
        {72, 0, 5, 23},
        {72, 0, 5, 23},
        {72, 0, 5, 23},
        {0, 0, 0, 0},
        {73, 0, 5, 22},
        {20, 0, 80, 0},
        {40, 0, 60, 0},
        {0, 0, 0, 0},
        {38, 0, 62, 0},
        {0, 0, 0, 0},
        {53, 0, 28, 19},
        {70, 0, 8, 21},
        {72, 3, 4, 21},
        {55, 2, 4, 38},
        {64, 1, 11, 24},
        {0, 0, 0, 0},
        {52, 0, 6, 42},
        {42, 5, 12, 41},
        {28, 1, 27, 44},
        {16, 3, 75, 6},
        {49, 6, 28, 18},
        {70, 11, 15, 4},
        {9, 0, 75, 16},
        {33, 0, 17, 50},
        {38, 0, 62, 0},
        {0, 0, 0, 0},
        {67, 0, 14, 18},
        {0, 0, 0, 0},
        {47, 0, 14, 39},
        {84, 1, 0, 15},
        {0, 0, 0, 0},
        {50, 0, 0, 50},
        {44, 16, 17, 22},
        {51, 16, 16, 16},
        {0, 0, 0, 0},
        {47, 23, 15, 15},
        {51, 13, 18, 18},
        {0, 0, 0, 0},
        {35, 19, 42, 5},
        {34, 26, 29, 10},
        {34, 26, 29, 10},
        {51, 16, 16, 16},
    };
    // The zone's weight on each resistance for the equipping (the elements' shares of where the hero is going, once it
    // has stayed the same a minute: no swinging as the goal flips); 0 while none.
    std::atomic<int> g_zoneShare[4] = {};
    std::atomic<int> g_zoneRegion{-1};

    Worth worth(uint32_t id)
    {
        Worth w;
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects ? objects->object(id) : nullptr;
        if (!item)
        {
            return w;
        }
        if (const uint8_t* info = fn<GetInfo>(g_getInfo)(item, nullptr, -1))
        {
            // The bonus modifiers (seen live): 5 x (u16 id, u16 param) at +0x4A, their strengths u16[5] at +0x6A. What
            // each id does is not known yet: every point counts alike.
            const auto* mods = reinterpret_cast<const uint16_t*>(info + 0x4A);
            const auto* strength = reinterpret_cast<const uint16_t*>(info + 0x6A);
            for (int m = 0; m < 5; ++m)
            {
                if (mods[2 * m])
                {
                    w.mods += strength[m];
                }
            }
            w.set = setOf(*reinterpret_cast<const uint32_t*>(info));
            const auto* lo = reinterpret_cast<const uint16_t*>(info + 0x1C);
            const auto* hi = reinterpret_cast<const uint16_t*>(info + 0x24);
            const auto* armor = reinterpret_cast<const int16_t*>(info + 0x32);
            float damage = 0.0f, defense = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                damage += (lo[k] + hi[k]) * 0.5f;
                defense += std::max<int16_t>(armor[k], 0);
            }
            w.weapon = damage > 0.0f;
            w.primary = w.weapon ? damage : defense;
            w.score = w.primary + w.mods;
            // Where the hero is going: its elements' resistances count twice more by their share there (the player,
            // 2026-11-16: «equipamiento con resistencia a la zona donde van»). The base resistance is in the armour
            // already; physical is everywhere.
            if (!w.weapon && g_zoneRegion.load() >= 0)
            {
                float r[4];
                resistOf(cObjectManager::instance() ? cObjectManager::instance()->hero() : nullptr, id, r);
                for (int k = 1; k < 4; ++k)
                {
                    w.score += 2.0f * r[k] * static_cast<float>(g_zoneShare[k].load()) * 0.01f;
                }
            }
        }
        w.value = static_cast<float>(fn<GetValue>(g_getValue)(item, nullptr));
        w.grade = rarityLevel(id);
        if (cCreature* hero = objects->hero())
        {
            w.exclusive = ownClassOnly(hero, id);
        }
        w.id = id;
        return w;
    }

    // The rarity's own level (Manolito, block BT, 2026-11-17): u32 object+0x11C bits 16-19, 0..0xF, only on a generated
    // object (its top byte 0x91 or 0xA1: & 0x30000000; a template, 0x80, counts white); a set piece (its weapon record
    // 0x434030(type) +0x23 not 0, or its info id in the sets' table) above all: 16. Higher rarer: set >= unique (0xF) >
    // yellow (0xC-0xE) > blue (5-0xB) > white (0-4), and within a group the higher level.
    int rarityLevel(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        const auto* o = reinterpret_cast<const uint8_t*>(objects ? objects->object(id) : nullptr);
        if (!o)
        {
            return -1;
        }
        void* types = *reinterpret_cast<void* const*>(0xAAB5E4);
        using WeaponRecord = const uint8_t*(__fastcall*)(void* types, void*, uint32_t type);
        const uint32_t type = *reinterpret_cast<const uint32_t*>(o + kItemType);
        const uint8_t* record = types && type ? reinterpret_cast<WeaponRecord>(0x434030)(types, nullptr, type) : nullptr;
        if ((record && record[0x23]) || setOf(*reinterpret_cast<const uint32_t*>(o + 0x118)) >= 0)
        {
            return 16;
        }
        const uint32_t f = *reinterpret_cast<const uint32_t*>(o + 0x11C);
        return f & 0x30000000u ? static_cast<int>((f >> 16) & 0xF) : 0;
    }

    int gradeOf(uint32_t id, bool equipment)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects ? objects->object(id) : nullptr;
        const uint8_t* info = item && g_getInfo ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        if (!info)
        {
            return -1;
        }
        const auto* lo = reinterpret_cast<const uint16_t*>(info + 0x1C);
        const auto* hi = reinterpret_cast<const uint16_t*>(info + 0x24);
        const auto* armor = reinterpret_cast<const int16_t*>(info + 0x32);
        bool gear = false;
        for (int k = 0; k < 4; ++k)
        {
            gear = gear || lo[k] || hi[k] || armor[k] > 0;
        }
        if (!gear && !equipment)
        {
            return -1;
        }
        if (setOf(*reinterpret_cast<const uint32_t*>(info)) >= 0)
        {
            return 4;
        }
        const int nibble = info[6] & 0xF;
        return nibble <= 4 ? 0 : nibble <= 0xB ? 1 : nibble <= 0xE ? 2 : 3;
    }

    // The rarer always first (the owner, 2026-11-17 17:12: «el agente tiene que dar preferencia siempre a los objetos
    // con mayor rareza»): between two pieces for the same place, the higher grade wins, the score only at the same
    // grade (a set piece's, with its set bonus, as ever). +1 a rarer, -1 b rarer, 0 the same or not known.
    const char* gradeName(int level)
    {
        return level >= 16 ? "set" : level == 15 ? "unique" : level >= 12 ? "yellow" : level >= 5 ? "blue" : "white";
    }
    // The hero's class's own before all (the owner, 2026-11-17 18:05: «la preferencia es para los objetos exclusivos,
    // después la rareza»), then the rarer.
    int rarerOf(const Worth& a, const Worth& b)
    {
        if (a.exclusive != b.exclusive)
        {
            return a.exclusive ? 1 : -1;
        }
        if (a.grade < 0 || b.grade < 0 || a.grade == b.grade)
        {
            return 0;
        }
        return a.grade > b.grade ? 1 : -1;
    }
    // A score with the grade first, for picking the best of many (the grade's step above any score)
    float rarityScore(const Worth& w)
    {
        return w.score + (w.grade > 0 ? static_cast<float>(w.grade) * 10000.0f : 0.0f) + (w.exclusive ? 1e6f : 0.0f);
    }
    // a over b for one place: the rarer, else the score over the margin
    bool beats(uint32_t a, uint32_t b, float margin)
    {
        const Worth wa = worth(a), wb = worth(b);
        if (const int r = rarerOf(wa, wb))
        {
            return r > 0;
        }
        return wa.score > wb.score * (1.0f + margin);
    }
    void tellRarity(const Worth& winner, const Worth& loser, const char* where)
    {
        static std::unordered_set<uint64_t> s_told;
        const bool exclusive = winner.exclusive && !loser.exclusive;
        if ((!exclusive && (winner.grade < 0 || loser.grade < 0 || winner.grade <= loser.grade)) ||
            !s_told.insert((static_cast<uint64_t>(winner.id) << 32) | loser.id).second)
        {
            return;
        }
        if (exclusive)
        {
            LOG("Gear: {}: {:x} over {:x} (exclusive over {} {}; score {:.0f} against {:.0f})", where, winner.id, loser.id,
                gradeName(loser.grade), loser.grade, winner.score, loser.score);
            return;
        }
        LOG("Gear: {}: {:x} over {:x} (rarity {} {} over {} {}; score {:.0f} against {:.0f})", where, winner.id, loser.id,
            gradeName(winner.grade), winner.grade, gradeName(loser.grade), loser.grade, winner.score, loser.score);
    }

    // Pieces of each set the hero wears (by set index).
    std::unordered_map<int, int> setsWorn(cCreature* hero)
    {
        std::unordered_map<int, int> worn;
        for (int slot = 0; slot < kSlots; ++slot)
        {
            if (const uint32_t id = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot))
            {
                if (const int set = worth(id).set; set >= 0)
                {
                    ++worn[set];
                }
            }
        }
        return worn;
    }

    // A set piece's score with what wearing it adds to its set: the set's bonuses come at piece counts, so a piece
    // joining pieces worn counts a tenth more for each of them (up to half again).
    float scoreWith(const Worth& w, const std::unordered_map<int, int>& worn, bool wornNow)
    {
        if (w.set < 0)
        {
            return w.score;
        }
        const auto it = worn.find(w.set);
        const int others = (it == worn.end() ? 0 : it->second) - (wornNow ? 1 : 0);
        return w.score * (1.0f + std::min(0.5f, 0.1f * std::max(others, 0)));
    }

    // `candidate` clearly better than `current` (0: an empty slot): by score (damage or armor plus its bonuses, set
    // pieces counting more with others of their set worn), over `margin` (a change for less only makes the gear
    // swing back and forth), the game's value breaking ties. A piece of a set the hero wears two or more of is kept
    // unless the candidate is of the same set.
    // exclusiveFirst false: the hands of the slot in use, where the score rules over the class's own (the player,
    // 2026-11-16 22:50); the rarity still first there.
    bool better(const Worth& candidate, uint32_t current, float margin, const std::unordered_map<int, int>& worn,
                bool exclusiveFirst = true)
    {
        if (!current)
        {
            return true;
        }
        const Worth now = worth(current);
        if (candidate.weapon != now.weapon)
        {
            return false;       // a shield for a weapon or the other way round: the player's choice
        }
        if (now.set >= 0 && candidate.set != now.set)
        {
            const auto it = worn.find(now.set);
            if (it != worn.end() && it->second >= 2)
            {
                return false;
            }
        }
        Worth c = candidate, n = now;
        if (!exclusiveFirst)
        {
            c.exclusive = n.exclusive = false;
        }
        if (const int r = rarerOf(c, n))
        {
            if (r > 0)
            {
                tellRarity(c, n, "equipping");
            }
            return r > 0;
        }
        const float mine = scoreWith(candidate, worn, false), theirs = scoreWith(now, worn, true);
        if (mine > theirs * (1.0f + margin) + 0.5f)
        {
            return true;
        }
        const bool same = mine >= theirs * (1.0f - margin * 0.5f);
        return same && candidate.value > now.value * (1.0f + 2.0f * margin) + 1.0f;
    }

    uint32_t typeOf(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* o = objects ? objects->object(id) : nullptr;
        return o ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(o) + kItemType) : 0;
    }

    uint32_t flagsOf(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* o = objects ? objects->object(id) : nullptr;
        return o ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(o) + kItemFlags) : 0;
    }

    // A weapon that takes both hands, by the game's own test (Manolito, block AW, 2026-11-14, static: 0x5CECD0
    // thiscall(cObject* weapon), no arguments; it reads the type's item record only).
    bool twoHanded(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* o = objects ? objects->object(id) : nullptr;
        if (!o || !worth(id).weapon)
        {
            return false;
        }
        using TwoHanded = uint8_t(__fastcall*)(cObject* weapon, void*);
        return reinterpret_cast<TwoHanded>(0x5CECD0)(o, nullptr) != 0;
    }

    // The hand the game holds a weapon in (Manolito, block AW-1: 0x5CEC00's classes, from the subclass as it reads them):
    // 1 hand 0 only (the shield's: bows, crossbows and subclass 3, the big axes), 2 both, 3 one hand (hand 1, the
    // weapon's; hand 0 only for a second weapon with the skill for two). 0: no weapon or not known.
    bool damageOf(uint32_t id, float out[4]);

    int handClass(uint32_t id)
    {
        float dmg[4] = {};
        if (!id || !damageOf(id, dmg))
        {
            return 0;
        }
        const uint8_t kind = HeroProfile::itemWeaponKind(id);
        if (kind == 3 || kind == 7 || kind == 12)   // as bowHand: 0x5CEC00's class 1
        {
            return 1;
        }
        return twoHanded(id) ? 2 : 3;
    }

    // The game's own «may this go into this hand of this weapon slot» (Manolito, block AW: canDrop 0x6E09C0
    // thiscall(taskbar, u16 slot, u8 hand, id, u32* displaced, flag 0), ret 0x14: 0 no, 1 free, 2 it would displace
    // what is there, 4 it goes to the other hand; hand 0 the shield's, 1 the weapon's). -1: no taskbar to ask.
    // The setter 0x5D8730 checks none of it (a shield beside a two-handed weapon, the player, 2026-11-13).
    int canDrop(uint32_t slot, uint32_t hand, uint32_t id)
    {
        cUI_Manager* ui = cUI_Manager::instance();
        void* taskbar = ui ? static_cast<void*>(ui->taskbar()) : nullptr;
        if (!taskbar)
        {
            return -1;
        }
        uint32_t displaced = 0;
        using CanDrop = uint32_t(__fastcall*)(void* taskbar, void*, uint32_t slot, uint32_t hand, uint32_t id,
                                              uint32_t* displaced, uint32_t flag);
        return static_cast<int>(reinterpret_cast<CanDrop>(0x6E09C0)(taskbar, nullptr, slot, hand, id, &displaced, 0) & 0xFF);
    }

    // The slot `id` would best go to, and what is there now; -1 if it is better nowhere. Of the rings and amulets,
    // the weakest worn.
    bool ownClassOnly(cCreature* hero, uint32_t id);
    int slotsOpen(const cCreature* hero);
    int slotElement(uint32_t id);
    uint32_t slotWeapon(const uint8_t* pack, int slot);
    bool elementsFit(const uint8_t* pack, int open, int except, uint32_t candidate);

    int bestSlot(cCreature* hero, uint32_t id, float margin, uint32_t* replaced = nullptr, bool* fits = nullptr,
                 bool ownFirst = true)
    {
        // The hero's class's own first, in every piece of the equipment (the player, 2026-11-16: option 2 for the
        // weapon slots, then «no te olvides de ningún equipamiento»): one of its own replaces a common one whatever
        // they score; a common one never replaces one of its own; between two alike, the score as ever. Not in the
        // hands of the slot in use (the player, 2026-11-16 22:50: «haz la obligación de tenerlas equipadas, no de
        // usarlas, las armas exclusivas»): there the score alone; the slots not in use keep the class's own.
        const bool own = ownClassOnly(hero, id);
        const uint32_t type = typeOf(id);
        void* types = typeMgr();
        if (!type || !types)
        {
            return -1;
        }
        const Worth w = worth(id);
        const std::unordered_map<int, int> worn = setsWorn(hero);
        int best = -1;
        float bestGain = 0.0f;
        for (int slot = 0; slot < kSlots; ++slot)
        {
            if (!fn<SlotAccepts>(g_slotAccepts)(types, nullptr, slot, type))
            {
                continue;
            }
            if (fits)
            {
                *fits = true;
            }
            const uint32_t current = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot);
            // The weapon hands (12, 13) go with the taskbar's weapon sets: an empty one is the player's choice.
            // But a shield into the free hand 12 beside a one-handed weapon (the player, 2026-11-16: «sí, que lo
            // ponga»: every class may carry one, the agent only kept the shield a hero started with).
            // And a second one-handed weapon there too, of the same kind or another, for a hero with the skill for
            // two (the player, 2026-11-16: «un método legal del juego que te permite equiparte 2 armas … con la
            // condición de que no sean armas a dos manos»): the game's canDrop below says if the skill allows it.
            const bool weaponBesideOneHanded = handClass(fn<GetEquipped>(g_getEquipped)(hero, nullptr, 13)) == 3;
            const bool shieldBeside = slot == 12 && !current && !w.weapon && handClass(id) == 0 && weaponBesideOneHanded;
            const bool secondBeside = slot == 12 && !current && handClass(id) == 3 && weaponBesideOneHanded;
            // With the skill, a second weapon takes the shield's place (better() never swaps a shield for a weapon).
            const bool secondOverShield = slot == 12 && current && handClass(id) == 3 && !worth(current).weapon &&
                                          weaponBesideOneHanded;
            // And a hero with no weapon in hand at all takes one: a main-hand weapon into 13, a bow into 12 (A2,
            // 2026-11-17: his weapons thrown away by Throwing Blades, five empty slots and nothing ever put on again).
            const uint32_t heldOther = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot == 12 ? 13 : 12);
            const bool unarmed = !current && !heldOther &&
                                 ((slot == 13 && (handClass(id) == 2 || handClass(id) == 3)) || (slot == 12 && handClass(id) == 1));
            if (!current && (slot == 12 || slot == 13) && !shieldBeside && !secondBeside && !unarmed)
            {
                continue;
            }
            if (shieldBeside)
            {
                // The game's own test on the slot in use, as a player's drop (canDrop: 1 free, 2 displaces).
                const uint8_t* entry = entryOf(static_cast<int>(hero->id));
                const uint32_t inUse = entry ? *reinterpret_cast<const uint16_t*>(entry + 0xD58) : 0xFFFFu;
                const int may = inUse < 5 ? canDrop(inUse, 0, id) : 0;
                if (may != 1 && may != 2)
                {
                    continue;
                }
            }
            const bool handSlot = slot == 12 || slot == 13;
            const bool currentOwn = !handSlot && current && ownClassOnly(hero, current);
            if (currentOwn && !own)
            {
                continue;
            }
            const bool ownOverCommon = ownFirst && !handSlot && own && current && !currentOwn;
            if (!ownOverCommon && !secondOverShield && !better(w, current, margin, worn, !handSlot))
            {
                continue;
            }
            // The hands (12 the shield's, 13 the weapon's): never a two-handed weapon beside what the other hand
            // holds, nor a shield beside a two-handed weapon. A player would have to empty the other hand first.
            // And a weapon only in the hand the game holds it in (the player, 2026-11-16: A2 «está sujetando mal el
            // hacha»: a subclass-3 axe, a hand-0 weapon, had gone to 13): hand class 1 never in 13. A one-handed
            // weapon in 12 only as the second weapon of the skill for two: another one-handed one in 13 and the
            // game's own test on the slot in use (canDrop: the skill, AW-1 step 7), since the equipping runs none
            // (the player, 2026-11-16: A7's Dwarf held his pistol in the shield hand, the weapon hand empty).
            if (slot == 13 && handClass(id) == 1)
            {
                continue;
            }
            if (slot == 12 && handClass(id) == 3)
            {
                const uint32_t weaponHand = fn<GetEquipped>(g_getEquipped)(hero, nullptr, 13);
                const uint8_t* entry = entryOf(static_cast<int>(hero->id));
                const uint32_t inUse = entry ? *reinterpret_cast<const uint16_t*>(entry + 0xD58) : 0xFFFFu;   // kActiveSlot
                const int may = weaponHand && handClass(weaponHand) == 3 && inUse < 5 ? canDrop(inUse, 0, id) : 0;
                if (may != 1 && may != 2)
                {
                    continue;
                }
            }
            if (slot == 12 || slot == 13)
            {
                const uint32_t other = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot == 12 ? 13 : 12);
                if (other && (twoHanded(id) || twoHanded(other)))
                {
                    continue;
                }
                // Never an element another weapon slot holds (the player, 2026-11-16 23:00: «nunca armas del mismo
                // elemento en ranuras diferentes»).
                const uint8_t* pack = entryOf(static_cast<int>(hero->id));
                if (pack && !elementsFit(pack, slotsOpen(hero), *reinterpret_cast<const uint16_t*>(pack + 0xD58), id))
                {
                    continue;
                }
            }
            const Worth now = current ? worth(current) : Worth{};
            const float gain = !current        ? 1e9f
                               : ownOverCommon || secondOverShield ? 1e8f + scoreWith(w, worn, false)
                                               : (scoreWith(w, worn, false) - scoreWith(now, worn, true)) +
                                                     (w.value - now.value) * 0.01f;
            if (best < 0 || gain > bestGain)
            {
                best = slot;
                bestGain = gain;
                if (replaced)
                {
                    *replaced = current;
                }
            }
        }
        return best;
    }

    bool sizeOf(uint32_t id, int& w, int& h)
    {
        void* types = typeMgr();
        const uint32_t type = typeOf(id);
        if (!types || !type)
        {
            return false;
        }
        w = h = 0;
        fn<TypeSize>(g_typeSize)(types, nullptr, type, &w, &h);
        return w > 0 && h > 0;
    }

    // One piece put on: out of the backpack, onto the hero, what it wore into the backpack. False if nothing to do.
    bool equipOne(cCreature* hero, uint8_t* pack)
    {
        bool done = false;
        eachItem(pack, [&](uint32_t id, int cell, int w, int h) {
            if (done || (flagsOf(id) & kQuestItem) || !fn<CanUse>(g_canUse)(hero, nullptr, id, 0))
            {
                return;
            }
            if (const auto t = g_noPutOn.find(id); t != g_noPutOn.end() && GetTickCount() - t->second < 600000)
            {
                return;     // taken off a moment ago: not put on again (the gear would swing)
            }
            uint32_t old = 0;
            const int slot = bestSlot(hero, id, 0.05f, &old);
            if (slot < 0)
            {
                return;
            }
            int ow = 0, oh = 0;
            if (old && !sizeOf(old, ow, oh))
            {
                return;
            }
            if (!Act::allowed(Act::Kind::Equip, "put a better item on"))
            {
                return;
            }
            fn<RemoveItem>(g_removeItem)(pack, nullptr, id, 1);
            uint16_t free = 0;
            if (old && !fn<FindFree>(g_findFree)(pack, nullptr, ow, oh, &free, 0))
            {
                fn<PutItem>(g_putItem)(pack, nullptr, cell, id, w, h, 1);     // no room for the old one: as it was
                return;
            }
            const uint32_t previous = fn<Equip>(g_equip)(hero, nullptr, slot, id, 1);
            if (old && previous)
            {
                fn<PutItem>(g_putItem)(pack, nullptr, free, previous, ow, oh, 1);
                g_takenOff[previous] = GetTickCount();
                g_noPutOn[previous] = GetTickCount();
            }
            LOG("Gear: put on {:x} (type {:x}) in slot {}{}", id, typeOf(id), slot, old ? ", the old one to the backpack" : "");
            done = true;
        });
        return done;
    }

    std::atomic<uint32_t> g_socketBase{0};     // the item kept for the smith while a socketing is wanted
    bool socketable(uint32_t id);

    // At a merchant: one item sold (worse than the worn one for every slot it fits, or not for this class).
    // The merchant's tab a thing sold goes to (the player, 2026-11-14: «el comerciante tiene la pestaña de armas /
    // armaduras / varios»: with Shift + click or dragging, a player cannot put an armour on the weapons' tab nor a
    // weapon on the armours', nor either on the others'; every merchant takes everything, each thing on its own
    // tab). The three stock pages are the three tabs. Which is which is read from the shelves themselves: the page
    // that already holds things of the item's kind; with none on any shelf, weapons the first, armour the second,
    // the rest the third. The kinds by the type's category byte (+0x2E): 5 a weapon; 8, 0x1C, 7 and 0xF armour
    // (Manolito, block AW: the table of the tab that takes 8 takes those too).
    int kindOfCategory(int category)
    {
        return category == 5 ? 0 : category == 8 || category == 0x1C || category == 7 || category == 0xF ? 1 : 2;
    }

    int tabFor(uint32_t type)
    {
        const auto* types = static_cast<const uint8_t*>(typeMgr());
        if (!types || !type)
        {
            return -1;
        }
        const int kind = kindOfCategory(types[type * 0x80 + 0x2E]);
        int byShelves = -1;
        for (int page = 0; page < kStockPages; ++page)
        {
            uint8_t* stock = entryOf(kFirstStockPage + page);
            if (!stock)
            {
                continue;
            }
            int same = 0, other = 0;
            eachItem(stock, [&](uint32_t id, int, int, int) {
                const uint32_t t = typeOf(id);
                if (t)
                {
                    (kindOfCategory(types[t * 0x80 + 0x2E]) == kind ? same : other) += 1;
                }
            });
            if (same > other && same > 0)
            {
                byShelves = page;
                break;
            }
        }
        return byShelves >= 0 ? byShelves : kind;
    }

    // Why each thing of the last pass was not sold, for the trip's closing line (the stuck solver, 2026-11-16: A7's
    // backpack stayed full through 15 trips, «nothing more to sell», and the log did not say with what).
    // 0 quest item, 1 taken off lately, 2 for the smith, 3 rune, 4 an upgrade, 5 healing potion kept, 6 usable and not
    // worn (gems, scrolls...), 7 set piece, 8 no tab, 9 bought lately, 10 not allowed, 11 the merchant's tab is full.
    int g_sellWhy[13] = {};     // 12: kept for the storage chest
    std::unordered_set<uint32_t> g_storageKeep;    // the pieces kept for other zones (backpack and storage)
    int g_sellSeen = 0, g_sellPotions = 0;
    bool healingType(uint32_t type);    // defined below

    // The level an item asks for: u8 info+0x14 (info = GetInfo(item, -1), object+0x118; canUseItem 0x54ABE0 checks
    // info+0x14..+0x18 against the hero's level and attributes, AGENT_ADDRESSES «Gladiador y arco»). Read live in A1,
    // 2026-11-16: everything the level-20 Seraphim wears is at 16 or less, her backpack holds pieces up to 17 (I: the
    // level byte; +0x19 runs 4-6 above it). -1: not known.
    int levelOf(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects && id ? objects->object(id) : nullptr;
        const uint8_t* info = item && g_getInfo ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        return info ? info[0x14] : -1;
    }

    int heroLevelOf(const cCreature* hero)
    {
        return *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kStats + 0x56);
    }

    constexpr int kFutureLevels = 3;    // a future upgrade: its level at most this far above the hero's

    // The future upgrades worth keeping: of the class (canUse mode 1) but not wearable now (mode 0), their level
    // within kFutureLevels of the hero's, better than what is worn by the score alone (the class's own first is for
    // pieces wearable now), and only the best of them for each body slot, the storage's counted too. Never a weapon:
    // one the hero cannot wear yet is sold (the player, 2026-11-16: «las armas no van al almacén, solo armaduras y
    // varios»).
    std::unordered_set<uint32_t> futureKeep(cCreature* hero, uint8_t* pack, uint8_t* store = nullptr)
    {
        std::unordered_map<int, std::pair<uint32_t, float>> best;
        const int level = heroLevelOf(hero);
        const auto look = [&](uint32_t id, int, int, int) {
            if ((flagsOf(id) & kQuestItem) || worth(id).weapon || !fn<CanUse>(g_canUse)(hero, nullptr, id, 1) ||
                fn<CanUse>(g_canUse)(hero, nullptr, id, 0))
            {
                return;
            }
            const int need = levelOf(id);
            if (need < 0 || need > level + kFutureLevels)
            {
                return;
            }
            bool fits = false;
            const int slot = bestSlot(hero, id, 0.05f, nullptr, &fits, false);
            if (slot < 0)
            {
                return;
            }
            const Worth wf = worth(id);
            const float score = wf.primary + (wf.grade > 0 ? static_cast<float>(wf.grade) * 10000.0f : 0.0f) +
                                (wf.exclusive ? 1e6f : 0.0f);   // exclusive, then rarer, then the score
            auto [at, fresh] = best.try_emplace(slot, id, score);
            if (!fresh && score > at->second.second)
            {
                at->second = {id, score};
            }
        };
        eachItem(pack, look);
        if (store)
        {
            eachItem(store, look);
        }
        std::unordered_set<uint32_t> keep;
        for (const auto& [slot, piece] : best)
        {
            keep.insert(piece.first);
        }
        return keep;
    }

    int g_keptNow = 0, g_keptFuture = 0;

    int styleOf(uint32_t id);
    const char* elementName(int k);

    // A weapon the weapon slots want: one the hero can use now, for a main hand, of an element no slot holds while a
    // slot not in use is empty, or better by 5 % than the weapon of its element in a slot not in use. The sale only
    // kept the upgrades of the hands in use, so these were sold and the slots stayed empty (the player, 2026-11-17:
    // «investiga por qué los agentes están usando solamente 1 ranura»: A2, A5, A6, A7, A8 with one weapon slot).
    bool slotsWant(cCreature* hero, const uint8_t* pack, uint32_t id)
    {
        void* types = typeMgr();
        if (!types || slotElement(id) < 0 || styleOf(id) < 0 ||
            (!fn<SlotAccepts>(g_slotAccepts)(types, nullptr, 13, typeOf(id)) && !HeroProfile::rangedKind(HeroProfile::itemWeaponKind(id))) || !fn<CanUse>(g_canUse)(hero, nullptr, id, 0))
        {
            return false;
        }
        const int open = slotsOpen(hero);
        const int active = *reinterpret_cast<const uint16_t*>(pack + 0xD58);   // kActiveSlot
        for (int slot = 0; slot < open; ++slot)
        {
            if (slot == active)
            {
                continue;
            }
            const uint32_t w = slotWeapon(pack, slot);
            if ((!w || beats(id, w, 0.05f)) && elementsFit(pack, open, slot, id))
            {
                return true;
            }
        }
        return false;
    }

    struct ExtraPotion
    {
        uint32_t types[3];
        int want;
        const char* name;
    };
    constexpr ExtraPotion kExtraPotions[] = {
        {{0x1432, 0x1418, 0x1413}, 2, "antidote"},
        {{0x1431, 0x1417, 0x1412}, 1, "Mentor"},
        {{0x1434, 0x141A, 0x1415}, 1, "concentration"},
    };
    // The scrolls read or refused once (readScroll)
    std::unordered_set<uint32_t> g_scrollsTried;
    bool isScroll(const cObject* item);
    // Each item's first sight in the backpack (the owner, 2026-11-17 14:35: «hay objetos en el inventario que ni los
    // usan, ni los venden, ni les dan utilidad»): one of the class with no slot and no use of its own (not a potion
    // the fights drink, a gem, a rune, a scroll to read) held over 30 min is sold.
    std::unordered_map<uint32_t, DWORD> g_packSince;
    int extraKind(uint32_t type)
    {
        for (int k = 0; k < static_cast<int>(std::size(kExtraPotions)); ++k)
        {
            const ExtraPotion& e = kExtraPotions[k];
            if (type == e.types[0] || type == e.types[1] || type == e.types[2])
            {
                return k;
            }
        }
        return -1;
    }
    int g_sellExtra[3] = {}, g_sellGems = 0;
    constexpr int kGemsKept = 4;
    // What a player would do with it, for the log: use, sell, store, socket, swap, keep, and why.
    // The set pieces worth keeping (the owner, 2026-11-17 19:03: A1 «kept 13: ... 13 sets», the backpack always full):
    // of a set the hero wears, a piece he does not wear already, one of each (the storage's first, then the
    // backpack's). The copies of a piece, or of one worn, are sold as any other.
    std::unordered_set<uint32_t> setKeep(cCreature* hero, uint8_t* pack, uint8_t* store)
    {
        std::unordered_set<uint32_t> keep;
        cObjectManager* objects = cObjectManager::instance();
        if (!objects || !hero)
        {
            return keep;
        }
        const auto infoOf = [&](uint32_t id) -> uint32_t {
            const auto* o = reinterpret_cast<const uint8_t*>(objects->object(id));
            return o ? *reinterpret_cast<const uint32_t*>(o + 0x118) : 0;
        };
        const std::unordered_map<int, int> worn = setsWorn(hero);
        std::unordered_set<uint32_t> pieces;    // the info ids worn or kept already
        for (int slot = 0; slot < kSlots; ++slot)
        {
            if (const uint32_t id = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot))
            {
                pieces.insert(infoOf(id));
            }
        }
        const auto look = [&](uint32_t id, int, int, int) {
            const Worth w = worth(id);
            if (w.weapon || w.set < 0 || !worn.count(w.set) || (flagsOf(id) & kQuestItem) ||
                !fn<CanUse>(g_canUse)(hero, nullptr, id, 1))
            {
                return;
            }
            if (const uint32_t info = infoOf(id); info && pieces.insert(info).second)
            {
                keep.insert(id);
            }
        };
        if (store)
        {
            eachItem(store, look);
        }
        if (pack)
        {
            eachItem(pack, look);
        }
        return keep;
    }

    std::string destinyOf(cCreature* hero, uint8_t* pack, uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        const cObject* item = objects ? objects->object(id) : nullptr;
        const auto* o = reinterpret_cast<const uint8_t*>(item);
        const uint32_t type = typeOf(id);
        if (flagsOf(id) & kQuestItem)
        {
            return "keep: a quest item";
        }
        if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable)
        {
            return fn<CanUse>(g_canUse)(hero, nullptr, id, 1) ? "use: read (its class's rune)"
                                                               : "swap: at a combo master (runes are never sold)";
        }
        if (healingType(type))
        {
            return "use: drunk in fights";
        }
        if (extraKind(type) >= 0)
        {
            return std::string("use: drunk when due (") + kExtraPotions[extraKind(type)].name + "), past twice the guide's stock sold";
        }
        if (socketable(id))
        {
            return "socket: at a smith with a free socket (4 kept, the rest sold)";
        }
        if (item && isScroll(item))
        {
            return g_scrollsTried.count(id) ? "sell: read already or refused" : "use: read";
        }
        if (g_storageKeep.count(id))
        {
            return "store: kept for another zone's resistances";
        }
        if (worth(id).set >= 0 && setKeep(hero, pack, entryOf(0x11)).count(id))
        {
            return "keep: a piece of a set worn, not worn nor held twice";
        }
        const bool classOk = fn<CanUse>(g_canUse)(hero, nullptr, id, 1) != 0;
        if (classOk && slotsWant(hero, pack, id))
        {
            return "use: a weapon slot";
        }
        bool fits = false;
        if (classOk && bestSlot(hero, id, 0.05f, nullptr, &fits) >= 0)
        {
            return fn<CanUse>(g_canUse)(hero, nullptr, id, 0) ? "use: an upgrade to put on" : "keep: an upgrade once wearable";
        }
        if (classOk && !fits)
        {
            return "sell: of the class, no slot nor use (after 30 min)";
        }
        return classOk ? "sell: worse than what is worn" : "sell: not for this class";
    }
    // Every 10 min, the items held over 30 min: one line each (once in 2 h) with its destination, and a count by it.
    void notePackAges(cCreature* hero, uint8_t* pack)
    {
        const DWORD now = GetTickCount();
        static DWORD s_seenAt = 0, s_toldAt = 0;
        if (s_seenAt && now - s_seenAt < 60000)
        {
            return;
        }
        s_seenAt = now;
        std::unordered_set<uint32_t> here;
        eachItem(pack, [&](uint32_t id, int, int, int) {
            here.insert(id);
            g_packSince.try_emplace(id, now);
        });
        std::erase_if(g_packSince, [&](const auto& e) { return !here.count(e.first); });
        if (s_toldAt && now - s_toldAt < 600000)
        {
            return;
        }
        s_toldAt = now;
        static std::unordered_map<uint32_t, DWORD> s_itemTold;
        std::unordered_map<std::string, int> byDest;
        int old = 0, lines = 0;
        for (const auto& [id, since] : g_packSince)
        {
            if (now - since <= 1800000)
            {
                continue;
            }
            ++old;
            const std::string dest = destinyOf(hero, pack, id);
            ++byDest[dest.substr(0, dest.find(':'))];
            DWORD& told = s_itemTold[id];
            if (lines < 12 && (!told || now - told > 7200000))
            {
                told = now ? now : 1;
                ++lines;
                LOG("Gear: item {:x} (type {:x}) held {} min -> {}", id, typeOf(id), (now - since) / 60000, dest);
            }
        }
        if (old)
        {
            std::string list;
            for (const auto& [k, v] : byDest)
            {
                list += (list.empty() ? "" : ", ") + k + " " + std::to_string(v);
            }
            LOG("Gear: backpack: {} items held over 30 min ({})", old, list);
        }
    }

    int wantHealing();
    bool sellOne(cCreature* hero, uint8_t* pack)
    {
        void* inv = inventory();
        bool done = false;
        const DWORD now = GetTickCount();
        std::fill(std::begin(g_sellWhy), std::end(g_sellWhy), 0);
        g_sellSeen = 0;
        g_sellPotions = 0;
        std::fill(std::begin(g_sellExtra), std::end(g_sellExtra), 0);
        g_sellGems = 0;
        g_keptNow = g_keptFuture = 0;
        const std::unordered_set<uint32_t> future = futureKeep(hero, pack, entryOf(0x11));    // 0x11: the storage
        const std::unordered_set<uint32_t> setsKept = setKeep(hero, pack, entryOf(0x11));
        // With gold to spare (over 500 000: the laboratory's endless gold) the healing potions beyond twice the stock are
        // sold too. The runes are never sold (the player, 2026-11-09): the combo master takes them.
        const bool rich = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold) >= 500000;
        std::erase_if(g_takenOff, [now](const auto& e) { return now - e.second > 60000; });
        // The commonest sold first, the rarest last (the owner, 2026-11-17 17:12): a pass a grade, white to set; the
        // counts of the last pass made are the ones told.
        int pass = 0;
        const auto one = [&](uint32_t id, int cell, int w, int h) {
            if (done)
            {
                return;
            }
            ++g_sellSeen;
            if (flagsOf(id) & kQuestItem)
            {
                ++g_sellWhy[0];
                return;
            }
            // Not one taken off moments ago: its model is still queued for release on the drawing thread, and
            // selling destroys the object under it (A4 2026-11-12: «put on 9a9 in slot 2», «sold 859» 1.5 s later,
            // a C++ exception on the drawing thread 2 s after).
            if (const auto t = g_takenOff.find(id); t != g_takenOff.end() && now - t->second < 15000)
            {
                ++g_sellWhy[1];
                return;
            }
            // Not the item on its way to the smith (the live verifier, 2026-11-10: «589 has 1 free sockets … off to
            // a smith», then «sold 589» at the merchant on the way).
            // Nor the gems and runes it is to take (the code reviewer).
            if (id == g_socketBase.load() || (g_socketBase.load() && socketable(id)))
            {
                ++g_sellWhy[2];
                return;
            }
            // Runes are never sold (the player, 2026-11-09): another class's rune is traded at the combo master for one
            // of the hero's own, worth far more than the 2 gold a merchant gives (seen live: sold 0x1501, 0x1527, 0x1694
            // for 2 gold). By their class only: the torches 0x1600/0x1601 lie in the runes' type range.
            if (cObjectManager* objects = cObjectManager::instance())
            {
                const auto* o = reinterpret_cast<const uint8_t*>(objects->object(id));
                if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable)
                {
                    ++g_sellWhy[3];
                    return;
                }
            }
            bool fits = false;
            const bool classOk = fn<CanUse>(g_canUse)(hero, nullptr, id, 1) != 0;
            // An upgrade by the same 5 % margin the equipping asks for: one better by less is never put on, and kept
            // it only filled the backpack (the player, 2026-11-12: «A2 nunca vacía su inventario»: the Gladiator, who
            // can use nearly all, had sold nothing in two days). And only one the hero can wear now (canUse mode 0,
            // what the equipping asks), or one of the future upgrades kept (the best per body slot, near his level):
            // a piece of the class he will never wear is sold as any other (the player, 2026-11-16, the Seraphim).
            const bool wearable = classOk && fn<CanUse>(g_canUse)(hero, nullptr, id, 0) != 0;
            uint32_t replaced = 0;
            const int slot = classOk ? bestSlot(hero, id, 0.05f, &replaced, &fits) : -1;
            // The rarity first, then the stats (the owner, 2026-11-19): a piece less rare than the one worn there is
            // never put on, so it is no upgrade, whatever its score: sold.
            const bool lowerRarity = slot >= 0 && replaced && rarityLevel(id) < rarityLevel(replaced);
            // An "upgrade" or a weapon the slots want, held over an hour and never put on, is no upgrade the equipping
            // will take (it judges by rarity first, this by the score): sold, or the backpack stays full for hours
            // (the owner, 2026-11-19: «estás con el inventario lleno hace horas»; A2 kept 54 of 58 as "use").
            const auto heldSince = g_packSince.find(id);
            const bool unusedLong = heldSince != g_packSince.end() && now - heldSince->second > 3600000;
            if (classOk && !unusedLong && slotsWant(hero, pack, id))
            {
                ++g_keptNow;
                ++g_sellWhy[4];
                return;
            }
            if (classOk && fits && slot >= 0 && (unusedLong || lowerRarity || (!wearable && !future.count(id))))
            {
                // of the class, not wearable now nor a future upgrade kept: on to the sale
            }
            else if (classOk && (!fits || slot >= 0))
            {
                if (fits)
                {
                    ++(wearable ? g_keptNow : g_keptFuture);
                }
                // Potions, runes, gems...; or an upgrade (perhaps once the hero is stronger). Rich: the healing potions
                // beyond twice the stock go.
                const bool potion = healingType(typeOf(id));
                const bool surplusPotion = rich && !fits && potion && ++g_sellPotions > std::max(2 * Mind::now().potionStock, wantHealing());   // never the ones bought (A7, 2026-11-17: bought at 17 of 20, sold over 16)
                // No slot for it: each kind its use, the rest sold (the owner, 2026-11-17 14:35). The other potions the
                // fights drink kept up to the guide's stock; gems up to 4 for the smith; a scroll until read; anything
                // else held over 30 min with no use goes.
                bool noUse = false;
                if (!fits && !potion)
                {
                    const uint32_t type = typeOf(id);
                    const auto since = g_packSince.find(id);
                    const bool old = since != g_packSince.end() && now - since->second > 1800000;
                    cObjectManager* objects = cObjectManager::instance();
                    if (const int k = extraKind(type); k >= 0)
                    {
                        noUse = ++g_sellExtra[k] > 2 * kExtraPotions[k].want;
                    }
                    else if (socketable(id))
                    {
                        noUse = ++g_sellGems > kGemsKept;
                    }
                    else if (objects && isScroll(objects->object(id)))
                    {
                        noUse = g_scrollsTried.count(id) && old;    // read or refused: kept only a while
                    }
                    else
                    {
                        noUse = old;
                    }
                }
                if (!surplusPotion && !noUse)
                {
                    ++g_sellWhy[fits ? 4 : potion ? 5 : 6];
                    return;
                }
            }
            if (setsKept.count(id))
            {
                ++g_sellWhy[7];
                return;     // a piece of a set the hero wears, not worn nor a copy: kept for the set
            }
            const int tab = tabFor(typeOf(id));
            if (tab < 0)
            {
                ++g_sellWhy[8];
                return;
            }
            if (const auto b = g_bought.find(id); b != g_bought.end() && now - b->second < 1800000)
            {
                ++g_sellWhy[9];
                return;     // bought within 30 min: not sold back at a loss
            }
            if (tradeBlocked(false, typeOf(id)))
            {
                ++g_sellWhy[9];
                return;     // its type bought within 30 min, or in a buy-and-sell loop
            }
            if (g_storageKeep.count(id))
            {
                ++g_sellWhy[12];
                return;     // kept for the storage chest: a zone's resistance
            }
            const int level = rarityLevel(id);
            if ((worth(id).exclusive ? 5 : level >= 16 ? 4 : level == 15 ? 3 : level >= 12 ? 2 : level >= 5 ? 1 : 0) > pass)
            {
                return;     // rarer than this pass's: in a later one
            }
            if (!Act::allowed(Act::Kind::Sell, "sell what the hero does not use"))
            {
                ++g_sellWhy[10];
                return;
            }
            // On its own tab only; with no room there it is not sold (a player could not either).
            for (int page = tab; page == tab; ++page)
            {
                uint8_t* stock = entryOf(kFirstStockPage + page);
                uint16_t free = 0;
                if (!stock || !fn<FindFree>(g_findFree)(stock, nullptr, w, h, &free, 0))
                {
                    continue;
                }
                g_sold.insert(id);
                // What the weapon slots made of it (the player, 2026-11-17: «los agentes continúan usando solo una
                // ranura»: no weapon was ever kept for them; its element, whether the hero can use it now, a main hand).
                std::string weaponNote;
                if (styleOf(id) >= 0)
                {
                    void* types = typeMgr();
                    weaponNote = std::format(" [weapon: element {}, use now {}, main hand {}, slots want {}]",
                                             slotElement(id) >= 0 ? elementName(slotElement(id)) : "?",
                                             fn<CanUse>(g_canUse)(hero, nullptr, id, 0) != 0,
                                             types && fn<SlotAccepts>(g_slotAccepts)(types, nullptr, 13, typeOf(id)) != 0,
                                             slotsWant(hero, pack, id));
                }
                const uint32_t price = fn<Price>(g_price)(inv, nullptr, id, 0);
                fn<RemoveItem>(g_removeItem)(pack, nullptr, id, 1);
                fn<PutItem>(g_putItem)(stock, nullptr, free, id, w, h, 1);
                fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, static_cast<int>(price));
                LOG("Gear: sold {:x} (type {:x}) for {} gold on the {} tab{}", id, typeOf(id), price,
                    page == 0 ? "first" : page == 1 ? "second" : "third", classOk ? "" : " (not for this class)");
                LOG("Gear: item {:x} (type {:x}) -> sell: {}", id, typeOf(id), destinyOf(hero, pack, id));
                noteTrade(false, typeOf(id), price, healingType(typeOf(id)) ? "potions sold" : "items sold");
                if (!weaponNote.empty())
                {
                    LOG("Gear: sold {:x}{}", id, weaponNote);
                }
                done = true;
                return;
            }
            ++g_sellWhy[11];
        };
        for (pass = 0; pass <= 5 && !done; ++pass)   // 5: the hero's class's own, the very last
        {
            std::fill(std::begin(g_sellWhy), std::end(g_sellWhy), 0);
            g_sellSeen = 0;
            g_sellPotions = 0;
            std::fill(std::begin(g_sellExtra), std::end(g_sellExtra), 0);
            g_sellGems = 0;
            g_keptNow = g_keptFuture = 0;
            eachItem(pack, one);
        }
        (void)hero;
        return done;
    }

    // Healing potions (ITEM_FUNCTIONS.md: 0x1433 «Schwacher Heiltrank», 0x1419, 0x1414): how many the backpack holds,
    // and at a merchant one bought while under 5 (the analyst, 2026-11-10: out of them mid-fight at 59 of 158).
    bool healingType(uint32_t type)
    {
        return type == 0x1433 || type == 0x1419 || type == 0x1414;
    }
    int g_healing = -1;     // in the backpack at the last look (-1: not counted yet)
    int g_hirelingsNow = 0;
    uint32_t g_potionPrice = 600;   // the cheapest healing potion last seen on sale (the reserve for equipment buys)
    // Healing potions kept, by the class's mind (8 for the melee classes, 5 for the Mage: docs/Mentalidades.md), 2 more
    // a hireling (they drink from the hero's stock); up to 20 with gold to spare, over 5 times what the potions up to 20
    // cost (the coordinator, 2026-11-17: A2 bought 8 and was back at the merchant 15-20 min later, 30 of its 88 min in
    // shops, with 60-80 000 gold).
    int wantHealing()
    {
        constexpr int kRich = 20;
        const int base = std::min(kRich, Mind::now().potionStock + 2 * std::max(0, g_hirelingsNow));
        const cCreature* hero = cObjectManager::instance() ? cObjectManager::instance()->hero() : nullptr;
        const uint64_t gold = hero ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold) : 0;
        return gold > 5ull * static_cast<uint64_t>(kRich - base) * g_potionPrice ? kRich : base;
    }

    int countHealing(uint8_t* pack)
    {
        int n = 0;
        eachItem(pack, [&](uint32_t id, int, int, int) { n += healingType(typeOf(id)) ? 1 : 0; });
        return n;
    }

    bool buyPotion(cCreature* hero, uint8_t* pack)
    {
        if (countHealing(pack) >= wantHealing())
        {
            return false;
        }
        void* inv = inventory();
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        // The gold at the visit's start (no potion bought for a minute: a new visit): each potion at most a quarter of
        // it, and the potions together at most 60 % of it (the analyst, 2026-11-10: a quarter of the gold left took
        // one potion a visit).
        static uint32_t s_visitGold = 0;
        static DWORD s_lastBuy = 0;
        const DWORD now = GetTickCount();
        if (!s_lastBuy || now - s_lastBuy > 60000 || gold > s_visitGold)
        {
            s_visitGold = gold;
        }
        // Short of half the stock, potions come before anything else: only 300 gold kept back (the live verifier,
        // 2026-11-11: two bought of eight with 2002 and 4842 gold left, then 14 of 15 deaths with no potion).
        // Up to the whole stock at every visit, 300 gold kept back (the analyst, 2026-11-12, docs/Criterios.md: 99 of
        // 190 deaths with no potion, the median gold at death 2815 and visits leaving with 4 of 5-8; the 40 % kept
        // back bought two a visit).
        const int have = countHealing(pack);
        // Past the class's own stock (the potions of gold to spare), none into a backpack nearly full: selling comes
        // before it fills (the owner's rule).
        if (have >= Mind::now().potionStock && packNearlyFull(pack))
        {
            return false;
        }
        const bool urgent = have < wantHealing();
        if (!urgent && gold < s_visitGold * 2 / 5)
        {
            return false;
        }
        bool done = false;
        const char* why = "no healing potion on sale";
        // The cheapest healing potion on sale first (more of them for the gold; the analyst, 2026-11-10: 3-5 a visit
        // at 585 each did not last the melee classes).
        uint32_t cheapest = 0xFFFFFFFFu;
        for (int page = 0; page < kStockPages; ++page)
        {
            if (uint8_t* stock = entryOf(kFirstStockPage + page))
            {
                eachItem(stock, [&](uint32_t id, int, int, int) {
                    if (healingType(typeOf(id)))
                    {
                        cheapest = std::min(cheapest, fn<Price>(g_price)(inv, nullptr, id, 1));
                    }
                });
            }
        }
        if (cheapest != 0xFFFFFFFFu)
        {
            g_potionPrice = cheapest;
        }
        for (int page = 0; page < kStockPages && !done; ++page)
        {
            uint8_t* stock = entryOf(kFirstStockPage + page);
            if (!stock)
            {
                continue;
            }
            eachItem(stock, [&](uint32_t id, int, int w, int h) {
                if (done || !healingType(typeOf(id)))
                {
                    return;
                }
                const uint32_t price = fn<Price>(g_price)(inv, nullptr, id, 1);
                uint16_t free = 0;
                // Potions before the gold kept back: at most a quarter of the visit's gold on one, 40 % of it kept.
                if (price > cheapest)
                {
                    return;
                }
                if (urgent ? gold < price + 300 : (price > s_visitGold / 4 || gold - price < s_visitGold * 2 / 5))
                {
                    why = "gold kept back";
                    return;
                }
                if (!fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
                {
                    why = "no room in the backpack";
                    return;
                }
                // Past the class's own stock (the potions of gold to spare): not out of the upgrades' reserve
                if (have >= Mind::now().potionStock && gold < price + upgradeReserve())
                {
                    why = "the upgrades' reserve kept";
                    return;
                }
                if (tradeBlocked(true, typeOf(id)))
                {
                    why = "its type sold within 30 min or in a buy-and-sell loop";
                    return;
                }
                if (!Act::allowed(Act::Kind::Buy, "buy a healing potion"))
                {
                    why = "not allowed";
                    return;
                }
                cObject* item = cObjectManager::instance()->object(id);
                fn<RemoveItem>(g_removeItem)(stock, nullptr, id, 1);
                fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price));
                if (uint8_t* info = item ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr)
                {
                    *reinterpret_cast<uint32_t*>(info + 4) &= ~0x200000u;
                }
                fn<PutItem>(g_putItem)(pack, nullptr, free, id, w, h, 1);
                LOG("Gear: bought healing potion {:x} (type {:x}) for {} gold (of {}); potions: have {}, want {} (why: {})",
                    id, typeOf(id), price, gold, countHealing(pack), wantHealing(),
                    have < Mind::now().potionStock ? "the class's stock" : "gold to spare, up to the want");
                noteTrade(true, typeOf(id), price, "healing potions");
                done = true;
                s_lastBuy = now;
            });
        }
        if (!done)
        {
            static DWORD s_toldAt = 0;
            if (now - s_toldAt > 30000)
            {
                s_toldAt = now;
                LOG("Gear: potions: have {}, want {}, no more bought ({}; gold {}, cheapest {})", have, wantHealing(), why,
                    gold, cheapest == 0xFFFFFFFFu ? 0u : cheapest);
            }
        }
        return done;
    }

    // The other potions the guides keep (Builds.md §1.1, ITEM_FUNCTIONS.md §2): an antidote or two (E: poison), one
    // Mentor (W: a big fight or a boss) and one concentration (R: the arts and combos recharged). Tactics drinks them;
    // none was ever bought. Only with the healing stock full and two healing potions' gold left over, and none
    // dearer than a healing potion's double.

    bool buyExtraPotion(cCreature* hero, uint8_t* pack)
    {
        // The class's own stock (not the 20 of gold to spare: the antidotes and the rest are not held for them)
        if (countHealing(pack) < std::min(wantHealing(), Mind::now().potionStock))
        {
            return false;
        }
        static DWORD s_lastBuy = 0;
        const DWORD now = GetTickCount();
        if (s_lastBuy && now - s_lastBuy < 1500)
        {
            return false;
        }
        void* inv = inventory();
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        for (const ExtraPotion& kind : kExtraPotions)
        {
            const auto isKind = [&](uint32_t type) {
                return type == kind.types[0] || type == kind.types[1] || type == kind.types[2];
            };
            int have = 0;
            eachItem(pack, [&](uint32_t id, int, int, int) { have += isKind(typeOf(id)) ? 1 : 0; });
            if (have >= kind.want)
            {
                continue;
            }
            bool done = false;
            for (int page = 0; page < kStockPages && !done; ++page)
            {
                uint8_t* stock = entryOf(kFirstStockPage + page);
                if (!stock)
                {
                    continue;
                }
                eachItem(stock, [&](uint32_t id, int, int w, int h) {
                    if (done || !isKind(typeOf(id)))
                    {
                        return;
                    }
                    const uint32_t price = fn<Price>(g_price)(inv, nullptr, id, 1);
                    uint16_t free = 0;
                    if (!price || price > 2 * g_potionPrice || gold < price + 2 * g_potionPrice + 300 + upgradeReserve() ||
                        !fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0) || tradeBlocked(true, typeOf(id)))
                    {
                        return;
                    }
                    if (!Act::allowed(Act::Kind::Buy, "buy a potion (antidote, mentor, concentration)"))
                    {
                        return;
                    }
                    cObject* item = cObjectManager::instance()->object(id);
                    fn<RemoveItem>(g_removeItem)(stock, nullptr, id, 1);
                    fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price));
                    if (uint8_t* info = item ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr)
                    {
                        *reinterpret_cast<uint32_t*>(info + 4) &= ~0x200000u;
                    }
                    fn<PutItem>(g_putItem)(pack, nullptr, free, id, w, h, 1);
                    LOG("Gear: bought a {} potion {:x} (type {:x}) for {} gold (of {}); have {}, want {} (why: the guide's "
                        "stock)",
                        kind.name, id, typeOf(id), price, gold, have + 1, kind.want);
                    noteTrade(true, typeOf(id), price, "other potions");
                    done = true;
                });
            }
            if (done)
            {
                s_lastBuy = now;
                return true;
            }
        }
        return false;
    }

    // At a merchant: one item bought that would be clearly better than what the hero wears, within the gold to spend.
    bool buyOne(cCreature* hero, uint8_t* pack)
    {
        // Nothing but potions bought into a full backpack: it only adds to what cannot be sold.
        if (packFull(pack))
        {
            return false;
        }
        void* inv = inventory();
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        // C7 (docs/Criterios.md: 6 of 7 cheapest upgrades out of a budget of half the gold; A8 dead with 21 916): the
        // gold less a whole restock of potions and 300, never less than the old share.
        const uint64_t reserve = static_cast<uint64_t>(wantHealing()) * g_potionPrice + 300;
        const uint32_t share = static_cast<uint32_t>(gold * static_cast<uint64_t>(100 - g_settings.keepGoldPercent) / 100);
        const uint32_t budget = std::max<uint32_t>(share, gold > reserve ? static_cast<uint32_t>(gold - reserve) : 0u);
        // The cheapest upgrade seen over budget, told once per merchant (what it would buy with more gold).
        static uint32_t toldFor = 0;
        uint32_t cheapest = 0, cheapestPrice = 0;
        for (int page = 0; page < kStockPages; ++page)
        {
            uint8_t* stock = entryOf(kFirstStockPage + page);
            if (!stock)
            {
                continue;
            }
            bool done = false;
            eachItem(stock, [&](uint32_t id, int, int w, int h) {
                if (done || !fn<CanUse>(g_canUse)(hero, nullptr, id, 0) || bestSlot(hero, id, 0.15f) < 0)
                {
                    return;
                }
                const uint32_t price = fn<Price>(g_price)(inv, nullptr, id, 1);
                uint16_t free = 0;
                if (price > budget)
                {
                    if (!cheapest || price < cheapestPrice)
                    {
                        cheapest = id;
                        cheapestPrice = price;
                    }
                    return;
                }
                if (!fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
                {
                    return;
                }
                if (g_sold.count(id) || tradeBlocked(true, typeOf(id)))
                {
                    return;     // the hero's own, sold: never bought back for more; nor a type sold within 30 min
                }
                // Price against value: over 5 times what selling it gives back, only a clear upgrade (30 %)
                const uint32_t back = fn<Price>(g_price)(inv, nullptr, id, 0);
                const bool clear = bestSlot(hero, id, 0.30f) >= 0;
                if (back && price > 5u * back && !clear)
                {
                    return;
                }
                if (!Act::allowed(Act::Kind::Buy, "buy a better item"))
                {
                    return;
                }
                g_bought[id] = GetTickCount();
                // As the shop's buy (ENG 006D9840) does it.
                cObject* item = cObjectManager::instance()->object(id);
                fn<RemoveItem>(g_removeItem)(stock, nullptr, id, 1);
                fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price));
                if (uint8_t* info = item ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr)
                {
                    *reinterpret_cast<uint32_t*>(info + 4) &= ~0x200000u;
                }
                fn<PutItem>(g_putItem)(pack, nullptr, free, id, w, h, 1);
                LOG("Gear: bought {:x} (type {:x}) for {} gold (of {}; sold back {}) (why: an upgrade {})", id, typeOf(id),
                    price, gold, back, clear ? "by 30 % or more" : "by 15 % or more");
                noteTrade(true, typeOf(id), price, "upgrades");
                done = true;
            });
            if (done)
            {
                return true;
            }
        }
        const uint32_t merchant = *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(inv) + kTrade);
        if (cheapest && toldFor != merchant)
        {
            toldFor = merchant;
            LOG("Gear: the cheapest upgrade here, {:x} (type {:x}), costs {} gold; {} to spend of {}", cheapest,
                typeOf(cheapest), cheapestPrice, budget, gold);
        }
        return false;
    }

    // The Vampiress in her vampire form: her creature type +0x10 is 7, not 6 (AGENT_ADDRESSES «Forma viva»), and the
    // game's class test (canUseItem 0x54ABE0 through the item's vfunc +0x38 on that type) then refuses her own runes
    // (the player, 2026-11-12: «tiene 3 runas que no las usa y puede»). Her runes are judged in her knight's form only.
    bool vampireShape(const cCreature* hero)
    {
        const HeroProfile::Class cls = HeroProfile::current().cls;
        return (cls == HeroProfile::Class::Vampiress || cls == HeroProfile::Class::VampiressNight) &&
               *(reinterpret_cast<const uint8_t*>(hero) + 0x10) == 7;
    }

    bool readRune(cCreature* hero, uint8_t* pack)
    {
        if (vampireShape(hero))
        {
            return false;
        }
        const int heroLevel = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kStats + 0x56);
        cObjectManager* objects = cObjectManager::instance();
        uint32_t rune = 0;
        eachItem(pack, [&](uint32_t id, int, int, int) {
            cObject* item = rune || !objects ? nullptr : objects->object(id);
            const auto* o = reinterpret_cast<const uint8_t*>(item);
            const uint32_t type = o ? *reinterpret_cast<const uint32_t*>(o + kItemType) & 0xFFFF : 0;
            const auto tried = g_runesTried.find(id);
            // By its class (the type range alone holds the torches 0x1600/0x1601 too, cWeapon3D: ITEM_FUNCTIONS).
            if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable && type >= 0x14FF && type <= 0x1696 &&
                (tried == g_runesTried.end() || tried->second < heroLevel))
            {
                // C7 (docs/Criterios.md: 76 readings refused, 14 runes, ~7 s each): another class's rune is never read
                // (canUseItem(id, 1), the class alone, false; the code reviewer); it waits for the rune swap.
                if (g_canUse && !fn<CanUse>(g_canUse)(hero, nullptr, id, 0) && fn<CanUse>(g_canUse)(hero, nullptr, id, 1) == 0)
                {
                    g_runesTried[id] = 0x7FFFFFFF;
                    return;
                }
                rune = id;
            }
        });
        if (!rune)
        {
            return false;
        }
        if (!Act::allowed(Act::Kind::Runes, "read a rune"))
        {
            return false;
        }
        g_runesTried[rune] = heroLevel;
        const bool used = fn<UseItem>(g_useItem)(hero, nullptr, rune) != 0;
        LOG("Gear: rune {:x} (type {:x}) read: {}", rune, typeOf(rune), used ? "done" : "refused (class or requirement)");
        return true;
    }

    // The scrolls in the backpack (cScroll3D, by RTTI): read once each with the use that potions take (Manolito,
    // 2026-11-09: useItem 0x54AA80 accepts their category 0x10; most are books for the encyclopedia, of monsters and
    // the undead among them, which the player wants the agent to know). One a call, while calm.

    bool isScroll(const cObject* item)
    {
        struct TypeDescriptor
        {
            const void* vtable;
            void* spare;
            char name[1];
        };
        struct Locator
        {
            uint32_t signature, offset, cdOffset;
            const TypeDescriptor* type;
        };
        const auto* locator = reinterpret_cast<const Locator* const*>(*reinterpret_cast<const void* const*>(item))[-1];
        return locator && locator->type && std::strcmp(locator->type->name, ".?AVcScroll3D@@") == 0;
    }

    bool readScroll(cCreature* hero, uint8_t* pack)
    {
        cObjectManager* objects = cObjectManager::instance();
        uint32_t scroll = 0;
        eachItem(pack, [&](uint32_t id, int, int, int) {
            cObject* item = scroll || !objects || g_scrollsTried.count(id) ? nullptr : objects->object(id);
            if (item && isScroll(item))
            {
                scroll = id;
            }
        });
        if (!scroll)
        {
            return false;
        }
        if (!Act::allowed(Act::Kind::Scrolls, "read a scroll or a book"))
        {
            return false;
        }
        g_scrollsTried.insert(scroll);
        const bool used = fn<UseItem>(g_useItem)(hero, nullptr, scroll) != 0;
        LOG("Gear: scroll {:x} (type {:x}) read: {}", scroll, typeOf(scroll), used ? "done" : "refused");
        return true;
    }

    bool g_calm = false;
    std::atomic<bool> g_working{false};

    // On the window's thread, where the game's own windows do the same.
    // A merchant trip (the backpack full, [Gear] Trips): the agent walks the hero there and opens the shop; meanwhile
    // selling is on whatever the menu says, and once nothing more is sold or bought the shop is closed.
    std::atomic<bool> g_full{false};
    std::atomic<bool> g_nearFull{false};    // under 15 % of the backpack's squares free: a trip before it is full
    std::atomic<int> g_packFreeCells{-1};   // the backpack's free squares at the last pass, -1 not read yet
    std::atomic<bool> g_tripShop{false};    // the shop open now is the trip's
    std::atomic<bool> g_tripDone{false};    // the trip's shop has nothing more: to be closed
    std::atomic<bool> g_tripLeftFull{false};    // the trip over with the backpack still full
    std::atomic<bool> g_closeShop{false};
    std::atomic<uint32_t> g_storageId{0};       // the storage chest the agent used (0: no visit; Gear's storage below)   // the trip is over: the merchant's window closed the game's own way
    int g_idleWorks = 0;
    std::atomic<DWORD> g_noTripUntil{0};    // full with nothing to sell: no trip again for a while
    std::atomic<DWORD> g_askPotionsUntil{0};    // the auto attack asked for healing potions until then (0: not)

    // Full: no room left for a 2x2 piece (a helmet, gloves; armor needs more).
    bool packFull(uint8_t* pack)
    {
        uint16_t free = 0;
        return !fn<FindFree>(g_findFree)(pack, nullptr, 2, 2, &free, 0);
    }

    // ---- Room for what lies on the ground ------------------------------------------------------
    // The backpack full and a better piece on the ground (the player, 2026-11-16: «muchos objetos se están dejando en el
    // suelo, muchos útiles, por falta de espacio»): the worst piece the hero would sell anyway is dropped, as a player
    // drags it out of the inventory, and the better one is taken. The game's cEngine::dropItem 0x611620 (Manolito, block
    // BO): thiscall(engine from 0x60D6C0(-1), id, from = the hero's position +0x18, to = 0 at the feet), the engine's
    // thread; it takes the item out of the backpack itself. The game does not check quest items, runes or worn pieces.
    std::atomic<uint32_t> g_roomFor{0};
    std::atomic<DWORD> g_roomAskedAt{0};
    std::mutex g_droppedLock;
    std::unordered_set<uint32_t> g_dropped;
    std::unordered_map<uint32_t, int> g_questDrops;     // pieces dropped for a quest item lying about, by its id
    constexpr int kMaxQuestDrops = 2;
    DWORD g_dropAt = 0;
    uint32_t g_dropId = 0;

    void dropOnEngine(void*)
    {
        cObjectManager* objects = cObjectManager::instance();
        cCreature* hero = objects ? objects->hero() : nullptr;
        if (!hero || !g_dropId)
        {
            return;
        }
        using GetEngine = void*(__cdecl*)(int);
        void* engine = reinterpret_cast<GetEngine>(0x60D6C0)(-1);
        if (!engine)
        {
            return;
        }
        using DropItem = uint8_t(__fastcall*)(void*, void*, uint32_t, void*, void*);
        reinterpret_cast<DropItem>(0x611620)(engine, nullptr, g_dropId, reinterpret_cast<uint8_t*>(hero) + 0x18, nullptr);
    }

    bool dropForRoom(cCreature* hero, uint8_t* pack)
    {
        const uint32_t ground = g_roomFor.load();
        const DWORD now = GetTickCount();
        if (!ground || now - g_roomAskedAt.load() > 4000 || (g_dropAt && now - g_dropAt < 8000))
        {
            return false;
        }
        g_roomFor = 0;
        cObjectManager* objects = cObjectManager::instance();
        if (!objects || !objects->object(ground))
        {
            return false;
        }
        {
            const std::lock_guard lock(g_droppedLock);
            if (g_dropped.count(ground))
            {
                return false;
            }
        }
        int gw = 0, gh = 0;
        // A quest item lying about (a quest's axe, a bag of herbs) is worth more than any piece: it takes the worst one
        // whatever its own grade (15054, 15016 of A4/A5, 16-18-12).
        const bool questGround = (flagsOf(ground) & kQuestItem) != 0;
        const int groundGrade = questGround ? 99 : gradeOf(ground, true);
        if (groundGrade < 2 || !sizeOf(ground, gw, gh))
        {
            return false;
        }
        // At most 2 pieces dropped for one quest item (review Q2): a piece that still leaves no room would otherwise be
        // followed by another every 8 s, down to a good one.
        if (questGround)
        {
            const std::lock_guard lock(g_droppedLock);
            const auto done = g_questDrops.find(ground);
            if (done != g_questDrops.end() && done->second >= kMaxQuestDrops)
            {
                return false;
            }
        }
        uint32_t worstId = 0;
        int worstGrade = 99, worstArea = 0;
        eachItem(pack, [&](uint32_t id, int, int w, int h) {
            if ((flagsOf(id) & kQuestItem) || healingType(typeOf(id)) || id == g_socketBase.load() || w * h < gw * gh)
            {
                return;
            }
            const auto* o = reinterpret_cast<const uint8_t*>(objects->object(id));
            if (!o || *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable)
            {
                return;
            }
            if (const auto b = g_bought.find(id); b != g_bought.end() && now - b->second < 600000)
            {
                return;
            }
            if (worth(id).set >= 0)
            {
                return;     // any piece of a set stays
            }
            bool fits = false;
            const bool classOk = fn<CanUse>(g_canUse)(hero, nullptr, id, 1) != 0;
            const int slot = classOk ? bestSlot(hero, id, 0.05f, nullptr, &fits) : -1;
            if (classOk && (!fits || slot >= 0))
            {
                return;     // potions, gems...; or an upgrade
            }
            const int grade = gradeOf(id, true);
            if (grade < 0 || grade >= groundGrade)
            {
                return;
            }
            if (grade < worstGrade || (grade == worstGrade && w * h < worstArea))
            {
                worstId = id;
                worstGrade = grade;
                worstArea = w * h;
            }
        });
        if (!worstId || !Act::allowed(Act::Kind::Drop, "drop the worst piece of the full backpack for a better one lying about"))
        {
            return false;
        }
        {
            const std::lock_guard lock(g_droppedLock);
            if (g_dropped.size() > 512)
            {
                g_dropped.clear();
            }
            g_dropped.insert(worstId);
            if (questGround)
            {
                if (g_questDrops.size() > 512)
                {
                    g_questDrops.clear();
                }
                const int count = ++g_questDrops[ground];
                if (count >= kMaxQuestDrops)
                {
                    LOG("Gear: quest item {:x}: {} pieces dropped for it, no more", ground, count);
                }
            }
        }
        g_dropAt = now;
        g_dropId = worstId;
        if (questGround)
        {
            LOG("Gear: room made for quest item {:x} ({}x{}): {:x} (grade {}, {} squares) dropped from the full backpack",
                ground, gw, gh, worstId, worstGrade, worstArea);
        }
        else
        {
            LOG("Gear: backpack full: {:x} (grade {}, {} squares) dropped for {:x} lying about (grade {}, {}x{})", worstId,
                worstGrade, worstArea, ground, groundGrade, gw, gh);
        }
        Inject::engineCall(&dropOnEngine, nullptr);
        return true;
    }

    // The count of pieces dropped for a quest item starts over once the item is in the backpack (review R5: it would
    // otherwise stay at the cap for the item's whole life, and a second time lying about it would find no room made).
    void forgetPickedQuestDrops(uint8_t* pack)
    {
        static DWORD s_sweptAt = 0;
        const DWORD now = GetTickCount();
        if (now - s_sweptAt < 5000)
        {
            return;
        }
        s_sweptAt = now;
        const std::lock_guard lock(g_droppedLock);
        if (g_questDrops.empty())
        {
            return;
        }
        eachItem(pack, [&](uint32_t id, int, int, int) {
            if (g_questDrops.erase(id))
            {
                LOG("Gear: quest item {:x} picked up: its count of pieces dropped for room starts over", id);
            }
        });
    }

    // Under 15 % of the squares free (the player, 2026-11-16: «muchos objetos se están dejando en el suelo [...] por falta
    // de espacio»): the trip to the merchant goes before the backpack is full, not after the loot is left lying.
    bool packNearlyFull(uint8_t* pack)
    {
        const int w = *reinterpret_cast<uint16_t*>(pack + 0x115C), h = *reinterpret_cast<uint16_t*>(pack + 0x115E);
        if (w <= 0 || h <= 0 || w * h > 0x100)
        {
            return false;
        }
        int used = 0;
        eachItem(pack, [&](uint32_t, int, int iw, int ih) { used += iw * ih; });
        return (w * h - used) * 100 < w * h * 15;
    }

    // The free squares of a grid (the backpack's, the storage's), its squares in `cells`; 0 and 0 when unreadable.
    int freeCellsOf(uint8_t* entry, int* cells)
    {
        *cells = 0;
        if (!entry)
        {
            return 0;
        }
        const int w = *reinterpret_cast<uint16_t*>(entry + 0x115C), h = *reinterpret_cast<uint16_t*>(entry + 0x115E);
        if (w <= 0 || h <= 0 || w * h > 0x400)
        {
            return 0;
        }
        int used = 0;
        eachItem(entry, [&](uint32_t, int, int iw, int ih) { used += iw * ih; });
        *cells = w * h;
        return std::max(0, w * h - used);
    }

    // An item left in the cursor's hand (seen live, 2026-11-09: a healing potion picked up while the inventory was
    // open stayed there): into the backpack once it has been held 3 s (a drag of the player's is quicker). The hand:
    // cMouse at [0xCDDB5C], +0x68 the held entry (+0 u16 kind, 1 an item; +4 its id), Manolito's catalogue «Objeto en el
    // cursor». Put into the backpack first, then the hand emptied (cMouse::clear keeps the item).
    void stashHeld(uint8_t* pack)
    {
        static uint32_t s_heldId = 0;
        static DWORD s_heldSince = 0;
        uint8_t* mouse = g_mouseClear ? *reinterpret_cast<uint8_t**>(0xCDDB5C) : nullptr;
        const uint8_t* held = mouse ? *reinterpret_cast<uint8_t* const*>(mouse + 0x68) : nullptr;
        // +0 is a u16 kind (1 an item); the u16 after it is something else (0x19 seen live with a glaive held).
        const uint32_t id = held && *reinterpret_cast<const uint16_t*>(held) == 1 ? *reinterpret_cast<const uint32_t*>(held + 4) : 0;
        const DWORD now = GetTickCount();
        if (!id || id != s_heldId)
        {
            s_heldId = id;
            s_heldSince = now;
            return;
        }
        if (now - s_heldSince < 3000 || !cObjectManager::instance()->object(id))
        {
            return;
        }
        int w = 0, h = 0;
        uint16_t free = 0;
        if (!sizeOf(id, w, h) || !fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
        {
            static uint32_t s_told = 0;
            if (s_told != id)
            {
                s_told = id;
                LOG("Gear: {:x} (type {:x}) held on the cursor: no room in the backpack", id, typeOf(id));
            }
            return;
        }
        fn<PutItem>(g_putItem)(pack, nullptr, free, id, w, h, 1);
        fn<MouseClear>(g_mouseClear)(mouse, nullptr);
        LOG("Gear: {:x} (type {:x}) held on the cursor {} s: put into the backpack", id, typeOf(id),
            (now - s_heldSince) / 1000);
        s_heldId = 0;
    }

    // --- The weapon slots (the player's wish, 2026-11-10: each slot a build, the agent fights with the best one) ------
    // Manolito, AGENT_ADDRESSES «Ranuras de armas (bloque H)»: in the hero's inventory entry (the backpack's), 5 slots x
    // 2 hands x 12 bytes at +0xC18 (hand 0 = equipment 12: shield, bow, second weapon; hand 1 = 13: the main weapon),
    // the active slot u16 at +0xD58, the slots open by level (1: 1, 2-7: 2, 8-15: 3, 16-29: 4, 30+: 5). The taskbar
    // copies equipment 12/13 into the active slot every frame. selectWeaponSlot (the keys 1-5) thiscall(taskbar, slot,
    // 1); setSlotHand thiscall(entry, slot, hand, id, net). Weapon damage by kind (physical, fire, magic, poison):
    // info +0x1C.. min, +0x24.. max; the hero's multiplier of kind k = st+0x96+4k + st+0xA6+4k; an enemy's resistance
    // = st+0x66+4k x st+0xD6+4k; through it gets dealt^2 / (dealt + resistance) (the manual's formula).
    uintptr_t g_selectSlot = 0, g_setSlotHand = 0;
    using SelectSlot = void(__fastcall*)(void* taskbar, void*, uint32_t slot, uint32_t flag);
    using SetSlotHand = uint8_t(__fastcall*)(uint8_t* entry, void*, uint32_t slot, uint32_t hand, uint32_t id, uint32_t net);
    constexpr size_t kSlotHands = 0xC18, kActiveSlot = 0xD58;
    // Weapon slot 5 (index 4) is the free one (the player, 2026-11-24: «pon la ranura 5 para escoger armas de forma
    // libre, sin criterios de rareza y exclusividad, apenas la ranura 5»; «la ranura donde el agente escogerá la mejor
    // arma según su propio criterio»): the backpack's weapon worth most by the agent's score, whatever its rarity, its
    // class or its style and element; the other slots' rules neither bind it nor count it.
    constexpr int kFreeSlot = 4;
    constexpr size_t kHeroLevel = 0x3FE;
    bool g_slotsReady = false;

    int slotsOpen(const cCreature* hero)
    {
        const int level = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kHeroLevel);
        return level >= 30 ? 5 : level >= 16 ? 4 : level >= 8 ? 3 : level >= 2 ? 2 : 1;
    }

    uint32_t slotItem(const uint8_t* entry, int slot, int hand)
    {
        return *reinterpret_cast<const uint32_t*>(entry + kSlotHands + slot * 0x18 + hand * 0xC);
    }

    // A weapon's mean damage of each kind (physical, fire, magic, poison); false if it is no weapon.
    bool damageOf(uint32_t id, float out[4])
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects && id ? objects->object(id) : nullptr;
        const uint8_t* info = item ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        if (!info)
        {
            return false;
        }
        const auto* lo = reinterpret_cast<const uint16_t*>(info + 0x1C);
        const auto* hi = reinterpret_cast<const uint16_t*>(info + 0x24);
        float sum = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            out[k] = (lo[k] + hi[k]) * 0.5f;
            sum += out[k];
        }
        return sum > 0.0f;
    }

    // The kind a weapon deals most of (0 physical, 1 fire, 2 magic, 3 poison); -1 none.
    int mainKind(uint32_t id)
    {
        float d[4] = {};
        if (!damageOf(id, d))
        {
            return -1;
        }
        int best = 0;
        for (int k = 1; k < 4; ++k)
        {
            best = d[k] > d[best] ? k : best;
        }
        return best;
    }

    const char* kindName(int k)
    {
        static const char* const names[] = {"physical", "fire", "magic", "poison"};
        return k >= 0 && k < 4 ? names[k] : "none";
    }

    float resistanceOf(const cCreature* c, int k)
    {
        const uint8_t* st = reinterpret_cast<const uint8_t*>(c) + kStats;
        const float r = *reinterpret_cast<const float*>(st + 0x66 + 4 * k) * *reinterpret_cast<const float*>(st + 0xD6 + 4 * k);
        return r > 0.0f && r < 100000.0f ? r : 0.0f;
    }

    // A slot's expected damage against `target` (null: plain, no resistances), with the hero's multipliers.
    // Each weapon's panel damage over its bare estimate, learned while it is the active one (the skills' bonuses for
    // its kind, the bow's for the Wood Elf): the others are judged by their estimate times theirs (or the mean of
    // those known). Without it the estimate ran 1.5 times the panel and the slots swapped every 5-10 s (the analyst,
    // 2026-11-10: 11 switches in 8 minutes, the active slot 0.67 of itself idle).
    // Still the ping-pong (the analyst, 2026-11-10 17:14: the Dwarf 11 switches in 4 min, the active slot 0.5-0.64 of
    // itself idle): the panel lags a switch, so a ratio learned then was the other weapon's. Now learned only once
    // the panel has settled (3 s after a switch), and every slot, the active one too, judged the same way (its
    // estimate times its ratio), so none looks better only for being idle.
    std::unordered_map<uint32_t, float> g_panelRatio;
    DWORD g_slotSwitchAt = 0;

    // A slot's damage from its weapons alone (multipliers by kind, through the target's resistances).
    float estimateDamage(const cCreature* hero, const uint8_t* entry, int slot, const cCreature* target)
    {
        const uint8_t* st = reinterpret_cast<const uint8_t*>(hero) + kStats;
        float total = 0.0f;
        for (int hand = 0; hand < 2; ++hand)
        {
            float d[4] = {};
            if (!damageOf(slotItem(entry, slot, hand), d))
            {
                continue;
            }
            for (int k = 0; k < 4; ++k)
            {
                float mult = *reinterpret_cast<const float*>(st + 0x96 + 4 * k) +
                             *reinterpret_cast<const float*>(st + 0xA6 + 4 * k);
                if (!(mult > 0.1f && mult < 20.0f))
                {
                    mult = 1.0f;
                }
                // What gets through a resistance (the official manual's formula; Manolito: resistDamage 0x43EEE0):
                // dealt^2 / (dealt + resistance), kind by kind.
                const float dealt = d[k] * mult;
                const float r = target ? resistanceOf(target, k) : 0.0f;
                total += dealt > 0.0f ? dealt * dealt / (dealt + r) : 0.0f;
            }
        }
        return total;
    }

    // What each weapon really did on the panel, plain (no resistances), learned while it was the active one and the
    // panel had settled (the analyst, 2026-11-10 17:46: with a ratio to the estimate the idle slot still came out
    // 1.5-2 times itself active, every slot switched at each enemy). Every slot is judged from it, the active one too:
    // the panel's plain damage times what gets through this target's resistances (by the estimate's kinds); one never
    // held yet by its estimate times the mean ratio of those known (it is tried once, then known).
    std::unordered_map<uint32_t, float> g_panelPlain;

    float slotDamage(const cCreature* hero, const uint8_t* entry, int slot, const cCreature* target)
    {
        const uint8_t* st = reinterpret_cast<const uint8_t*>(hero) + kStats;
        const bool active = slot == *reinterpret_cast<const uint16_t*>(entry + kActiveSlot);
        // The slot's weapon (the weapon hand first): hand 0 is the shield's or the bow's, empty beside a sword, and its
        // id 0 was the key of every such slot, all judged by the active one's panel (A5, A7, A8, 2026-11-17: never a
        // switch in hours, the idle slots only that panel times what gets through).
        const uint32_t weapon = slotWeapon(entry, slot);
        const float plainEstimate = estimateDamage(hero, entry, slot, nullptr);
        const float estimate = target ? estimateDamage(hero, entry, slot, target) : plainEstimate;
        const float through = plainEstimate > 0.5f ? std::clamp(estimate / plainEstimate, 0.0f, 1.0f) : 1.0f;
        if (active)
        {
            // The hero's own weapon damage (st+0x86 min, st+0x76 max, the panel's «Arma»), its multipliers in it.
            float panel = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                const float lo = *reinterpret_cast<const float*>(st + 0x86 + 4 * k);
                const float hi = *reinterpret_cast<const float*>(st + 0x76 + 4 * k);
                panel += lo >= 0.0f && hi >= 0.0f && hi < 100000.0f ? (lo + hi) * 0.5f : 0.0f;
            }
            if (weapon && panel > 0.0f && GetTickCount() - g_slotSwitchAt > 3000)
            {
                auto [it, fresh] = g_panelPlain.try_emplace(weapon, panel);
                if (!fresh)
                {
                    it->second = it->second * 0.8f + panel * 0.2f;
                }
                if (plainEstimate > 1.0f)
                {
                    g_panelRatio[weapon] = std::clamp(panel / plainEstimate, 0.1f, 10.0f);
                }
            }
        }
        if (const auto it = g_panelPlain.find(weapon); it != g_panelPlain.end())
        {
            return it->second * through;
        }
        float ratio = 0.0f;
        for (const auto& [id, r] : g_panelRatio)
        {
            ratio += r;
        }
        ratio = g_panelRatio.empty() ? 1.0f : ratio / static_cast<float>(g_panelRatio.size());
        return estimate * ratio;
    }

    // Out of a fight: an empty open slot (not the active one) gets a weapon from the backpack, one of a kind the slots
    // do not have yet first (a fire sword beside the plain one), else the strongest. Main hand only (no shields, bows or
    // a second weapon: those need the game's own drop checks). One a call.
    // A weapon slot holds a ranged weapon (bow, crossbow, throwing weapon, gun) in either hand.
    bool slotRanged(const uint8_t* pack, int slot)
    {
        return HeroProfile::rangedKind(HeroProfile::itemWeaponKind(slotItem(pack, slot, 0))) ||
               HeroProfile::rangedKind(HeroProfile::itemWeaponKind(slotItem(pack, slot, 1)));
    }

    bool g_rangedRefused = false;   // the game took no ranged weapon into a slot: not tried again this run

    // The weapon subclasses the game puts in hand 0, the bow hand (canDrop 0x6E09C0 through 0x5CEC00: 3, 7, 12); the
    // others, the dwarf's guns (13, 14) and throwing weapons (6) among them, go to hand 1. The slot setter 0x5D8730
    // takes either without that check.
    bool bowHand(uint8_t kind)
    {
        return kind == 3 || kind == 7 || kind == 12;
    }

    // Every weapon slot a style and an element of its own (the player, 2026-11-16: «si en una ranura tiene daño a
    // distancia, no puede usar otra ranura para daño a distancia, la misma regla para las otras categorías [...] su
    // elemento [...] el agente decide pero con el criterio de que no puede repetir»). The style by the game's
    // weapon-info subclass (HeroProfile::itemWeaponKind): 0 ranged (throwing, bow, crossbow, gun), 1 staff or spear,
    // 2 two-handed (subclass 2 or the game's own two-hand test), 3 one-handed. -1: no weapon.
    int styleOf(uint32_t id)
    {
        const uint8_t kind = id ? HeroProfile::itemWeaponKind(id) : 0;
        if (!kind)
        {
            // Subclass 0 is a weapon too, a one-handed one (0x5CEC00's class 3): A5's Dark Elf, 2026-11-16 23:40, two
            // blades of subclass 0 (TYPE_WEAPON_DUNKELELF_05, TYPE_WEAPON_2403), both physical, in slots 1 and 2 beside
            // a physical two-handed sword in use: taken for no weapon, no slot rule saw them. A weapon by the type's
            // category (+0x2E 5) and its damage.
            const auto* types = static_cast<const uint8_t*>(typeMgr());
            const uint32_t type = id ? typeOf(id) : 0;
            float d[4] = {};
            if (!types || !type || type > 0x10000 || types[type * 0x80 + 0x2E] != 5 || !damageOf(id, d))
            {
                return -1;
            }
            return twoHanded(id) ? 2 : 3;
        }
        // Five styles, one a slot (the player, 2026-11-16: «5 categorías que todos pueden usar, una por cada ranura»):
        // 0 ranged (bow 7, crossbow 12, the dwarf's guns 13 and 14: Manolito, block BK, 0x54A2A0; throwing knives, 6,
        // are melee there), 1 staff or spear (4), 2 two-handed (2, 3 or the game's own two-hand test), 3 one-handed
        // (1, 6, the dark elf's blades 10), 4 dagger (5). The reach does not part them (block BK: the melee reach is the
        // creature's, not the weapon's); the way of fighting does.
        if (kind == 7 || kind == 12 || kind == 13 || kind == 14)
        {
            return 0;
        }
        if (kind == 4)
        {
            return 1;
        }
        if (kind == 5)
        {
            return 4;
        }
        return kind == 2 || kind == 3 || twoHanded(id) ? 2 : 3;
    }

    const char* styleName(int st)
    {
        static const char* const names[] = {"ranged", "staff/spear", "two-handed", "one-handed", "dagger"};
        return st >= 0 && st < 5 ? names[st] : "none";
    }

    // A slot's element, five of them (the player, 2026-11-16: «5 categorías de elementos»): the game deals four kinds
    // (physical, fire, magic, poison; lightning is magic). Every weapon deals some physical damage, so one dealing any
    // fire is a fire weapon, and so on (the player, 2026-11-17: «si inflige daño de fuego, el arma es considerada de
    // fuego … un arma que inflige daño del elemento fuego ya es una arma del elemento fuego»); two or three of them,
    // 4 «mixed»; physical only, 0. -1: no damage.
    int slotElement(uint32_t id)
    {
        float d[4] = {};
        if (!damageOf(id, d))
        {
            return -1;
        }
        int element = 0, kinds = 0;
        for (int k = 1; k < 4; ++k)
        {
            if (d[k] > 0.0f)
            {
                element = k;
                ++kinds;
            }
        }
        return kinds > 1 ? 4 : element;
    }

    // The elements a weapon deals: physical always (every weapon deals some), and fire, magic, poison when it deals
    // any. Bits 0..3 as the game's damage kinds. 0: no damage.
    int elementMask(uint32_t id)
    {
        float d[4] = {};
        if (!id || !damageOf(id, d))
        {
            return 0;
        }
        int mask = 1;
        for (int k = 1; k < 4; ++k)
        {
            mask |= d[k] > 0.0f ? 1 << k : 0;
        }
        return mask;
    }

    bool assignElements(const int* masks, int n, int used)
    {
        if (n == 0)
        {
            return true;
        }
        for (int k = 0; k < 4; ++k)
        {
            if ((masks[0] >> k & 1) && !(used >> k & 1) && assignElements(masks + 1, n - 1, used | 1 << k))
            {
                return true;
            }
        }
        return false;
    }

    // Each weapon slot a different element, its weapon one dealing it (the player, 2026-11-17: «difícilmente un arma
    // tenga solamente un elemento, lo que no puede coincidir es que el arma para el estilo de batalla fuego no
    // inflija daño de fuego»): the slots' weapons but `except`'s (and `candidate` wherever it is), with `candidate`
    // added, can each be given an element of their own among those they deal. A fire and poison weapon serves as
    // the fire slot's or the poison slot's; two physical only weapons never.
    bool elementsFit(const uint8_t* pack, int open, int except, uint32_t candidate)
    {
        int masks[8] = {};
        int n = 0;
        for (int slot = 0; slot < open && n < 7; ++slot)
        {
            const uint32_t w = slot == except || slot == kFreeSlot ? 0 : slotWeapon(pack, slot);
            if (w && w != candidate)
            {
                if (const int m = elementMask(w))
                {
                    masks[n++] = m;
                }
            }
        }
        if (candidate)
        {
            const int m = elementMask(candidate);
            if (!m)
            {
                return false;
            }
            masks[n++] = m;
        }
        return assignElements(masks, n, 0);
    }

    const char* elementName(int k)
    {
        return k == 4 ? "mixed" : kindName(k);
    }

    // A weapon of the hero's class alone (the player, 2026-11-16: «en las ranuras obligatoriamente armas exclusivas
    // para su personaje»): its class mask one bit only, and the game's class test (canUse mode 1) passed by the hero.
    bool ownClassOnly(cCreature* hero, uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects && id ? objects->object(id) : nullptr;
        const uint8_t* info = item && g_getInfo ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        if (!info || !g_canUse)
        {
            return false;
        }
        // u32 info+4 (Manolito, block BK-4, cArmor3D::canUse 0x5BA0E0): bits 0-5 Seraphim, Gladiator, Mage, Dark Elf,
        // Wood Elf, Vampiress; 22 Dwarf, 23 Daemon (0xC0003F all eight); 0 the base type's, not known here: not alone.
        const uint32_t mask = *reinterpret_cast<const uint32_t*>(info + 4) & 0xC0003Fu;
        return mask && !(mask & (mask - 1)) && fn<CanUse>(g_canUse)(hero, nullptr, id, 1) != 0;
    }

    // The equipment told on request (the owner, 2026-11-17: «el equipo detallado de A2»; tools/equipo.py): a file
    // SacredBild.equipo beside the game's exe asks it; the table goes to SacredBild-equipo.md there and the request is
    // deleted. Read only: what the equipping itself reads (worth, rarity, resistances), nothing moved.
    void dumpGear(cCreature* hero, uint8_t* pack)
    {
        static DWORD s_lookAt = 0;
        const DWORD now = GetTickCount();
        if (now - s_lookAt < 2000)
        {
            return;
        }
        s_lookAt = now;
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring dir = exe;
        dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
        const std::wstring ask = dir + L"SacredBild.equipo";
        if (GetFileAttributesW(ask.c_str()) == INVALID_FILE_ATTRIBUTES || !hero || !pack)
        {
            return;
        }
        DeleteFileW(ask.c_str());
        const auto* st = reinterpret_cast<const uint8_t*>(hero) + kStats;
        const auto f32 = [&](size_t at) { return *reinterpret_cast<const float*>(st + at); };
        std::string out;
        const auto row = [&](const std::string& where, uint32_t id) {
            if (!id)
            {
                out += std::format("| {} | — | | | | | | | |\n", where);
                return;
            }
            const Worth w = worth(id);
            float v[4] = {};
            std::string stats;
            if (damageOf(id, v))
            {
                stats = std::format("dmg {:.0f}/{:.0f}/{:.0f}/{:.0f}", v[0], v[1], v[2], v[3]);
            }
            else
            {
                resistOf(hero, id, v);
                stats = std::format("res {:.0f}/{:.0f}/{:.0f}/{:.0f}", v[0], v[1], v[2], v[3]);
            }
            out += std::format("| {} | {:x} | {:x} | {} {} | {} | {} | {} | {} | {:.0f} |\n", where, id, typeOf(id),
                               gradeName(w.grade), w.grade, w.set >= 0 ? std::to_string(w.set) : "—",
                               w.exclusive ? "sí" : "no", levelOf(id), stats, w.score);
        };
        const uint8_t* entry = entryOf(static_cast<int>(hero->id));
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(st + 0x46);
        out += std::format("# Equipo (nivel {}, oro {}, ranura activa {})\n\n",
                           *reinterpret_cast<const uint16_t*>(st + 0x56), gold,
                           entry ? *reinterpret_cast<const uint16_t*>(entry + kActiveSlot) + 1 : 0);
        out += std::format("Defensa {:.0f}; resistencias (fís/fuego/magia/veneno) {:.0f}/{:.0f}/{:.0f}/{:.0f}\n\n",
                           f32(0x5E), f32(0x66) * f32(0xD6), f32(0x6A) * f32(0xDA), f32(0x6E) * f32(0xDE),
                           f32(0x72) * f32(0xE2));
        out += "| hueco | id | tipo | rareza | set | exclusivo | nivel | daño o resistencias (fís/fuego/magia/veneno) | "
               "score |\n|---|---|---|---|---|---|---|---|---|\n";
        for (int slot = 0; slot < kSlots; ++slot)
        {
            row("cuerpo " + std::to_string(slot), fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot));
        }
        for (int slot = 0; slot < 5; ++slot)
        {
            for (int hand = 0; hand < 2; ++hand)
            {
                row(std::format("ranura {} mano {}", slot + 1, hand), slotItem(pack, slot, hand));
            }
        }
        int inPack = 0, inStore = 0;
        eachItem(pack, [&](uint32_t, int, int, int) { ++inPack; });
        if (uint8_t* store = entryOf(0x11))
        {
            eachItem(store, [&](uint32_t, int, int, int) { ++inStore; });
        }
        out += std::format("\nMochila: {} piezas; almacén: {} piezas\n", inPack, inStore);
        const std::wstring path = dir + L"SacredBild-equipo.md";
        if (FILE* file = _wfopen(path.c_str(), L"wb"))
        {
            fwrite(out.data(), 1, out.size(), file);
            fclose(file);
        }
        LOG("Gear: the equipment told on request ({} bytes to SacredBild-equipo.md)", out.size());
    }

    // The agents' copies (SacredA1..A8), never the player's folder.
    bool agentCopy()
    {
        static const bool s_agentCopy = [] {
            wchar_t exe[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring dir = exe;
            dir = dir.substr(0, dir.find_last_of(L"\\/"));
            return dir.substr(dir.find_last_of(L"\\/") + 1).rfind(L"SacredA", 0) == 0;
        }();
        return s_agentCopy;
    }

    // A slot's weapon: the hand that holds one (the weapon hand first; a shield is none).
    uint32_t slotWeapon(const uint8_t* pack, int slot)
    {
        for (int hand : {1, 0})
        {
            const uint32_t id = slotItem(pack, slot, hand);
            if (styleOf(id) >= 0)
            {
                return id;
            }
        }
        return 0;
    }

    // The elements (the game's four damage kinds: physical, fire, magic, poison; lightning is magic in Sacred) the
    // open slots other than `except` hold, and their styles.
    void slotsTaken(const uint8_t* pack, int open, int except, bool styles[5], bool elements[5])
    {
        for (int slot = 0; slot < open; ++slot)
        {
            const uint32_t w = slot == except || slot == kFreeSlot ? 0 : slotWeapon(pack, slot);
            if (const int st = styleOf(w); st >= 0)
            {
                styles[st] = true;
            }
            for (int k = 0, m = elementMask(w); k < 4; ++k)
            {
                elements[k] = elements[k] || (m >> k & 1);
            }
        }
    }

    std::string takenText(const bool styles[5], const bool elements[5])
    {
        std::string out;
        for (int k = 0; k < 5; ++k)
        {
            out += styles[k] ? std::string(styleName(k)) + " " : "";
        }
        out += "/ ";
        for (int k = 0; k < 5; ++k)
        {
            out += elements[k] ? std::string(elementName(k)) + " " : "";
        }
        return out;
    }

    // Fighting from afar (the player, 2026-11-11: «las armas con mayor distancia de rango son para atacar desde lo más
    // lejos posible»): the best ranged weapon of the backpack into an empty weapon slot. First for the classes whose
    // skills are with them (Wood Elf, Dwarf); the others keep one too once they have three slots, for an enemy out of
    // the melee's reach. Either hand as the game takes it (a bow goes to the bow hand, equipment 12).
    bool fillRangedSlot(cCreature* hero, uint8_t* pack)
    {
        if (!g_slotsReady || g_rangedRefused)
        {
            return false;
        }
        const HeroProfile::Data profile = HeroProfile::current();
        const int open = slotsOpen(hero);
        if (!HeroProfile::prefersRanged(profile.cls) && open < 3)
        {
            return false;
        }
        const int active = *reinterpret_cast<const uint16_t*>(pack + kActiveSlot);
        int empty = -1;
        for (int slot = 0; slot < open; ++slot)
        {
            if (slotRanged(pack, slot))
            {
                // A gun put in the bow hand by an older build (shown and fought with as a crossbow): to the weapon
                // hand, where the game itself puts it, while the slot is not in use.
                const uint32_t gun = slotItem(pack, slot, 0);
                if (gun && !bowHand(HeroProfile::itemWeaponKind(gun)) && !slotItem(pack, slot, 1) && slot != active)
                {
                    fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), 0, 0, 1);
                    fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), 1, gun, 1);
                    const bool moved = slotItem(pack, slot, 1) == gun;
                    if (!moved && !slotItem(pack, slot, 0))
                    {
                        fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), 0, gun, 1);
                    }
                    LOG("Gear: ranged weapon {:x} (kind {}) in weapon slot {}: bow hand -> weapon hand {}", gun,
                        HeroProfile::itemWeaponKind(gun), slot + 1, moved ? "done" : "refused");
                    g_rangedRefused = !moved;   // not tried again this run
                    return moved;
                }
                return false;   // one there already
            }
            if (!slotItem(pack, slot, 0) && !slotItem(pack, slot, 1) && slot != active && empty < 0)
            {
                empty = slot;
            }
        }
        void* types = typeMgr();
        uint32_t best = 0;
        float bestScore = 0.0f;
        int seen = 0;
        // No element another slot has (the player, 2026-11-16: no slot repeats another's style or element).
        bool takenStyles[5] = {}, takenElements[5] = {};
        slotsTaken(pack, open, empty >= 0 ? empty : (active == 0 ? 1 : 0), takenStyles, takenElements);
        eachItem(pack, [&](uint32_t id, int, int, int) {
            const uint32_t type = typeOf(id);
            if ((flagsOf(id) & kQuestItem) || !type || !types || !HeroProfile::rangedKind(HeroProfile::itemWeaponKind(id)))
            {
                return;
            }
            if (!elementsFit(pack, open, empty >= 0 ? empty : (active == 0 ? 1 : 0), id))
            {
                return;
            }
            ++seen;
            if (!fn<CanUse>(g_canUse)(hero, nullptr, id, 0) || styleOf(id) != 0)
            {
                return;
            }
            // The hero's class's own first (option 2): above any common one.
            const float score = rarityScore(worth(id)) + (ownClassOnly(hero, id) ? 1e6f : 0.0f);
            if (!best || score > bestScore)
            {
                best = id;
                bestScore = score;
            }
        });
        static DWORD s_toldAt = 0;
        if (!s_toldAt || GetTickCount() - s_toldAt > 300000)
        {
            s_toldAt = GetTickCount();
            LOG("Gear: ranged weapons in the backpack: {} ({} usable), an empty weapon slot {}", seen, best ? "one" : "none",
                empty >= 0 ? std::to_string(empty + 1) : std::string("none"));
        }
        if (!best || !Act::allowed(Act::Kind::WeaponSlots, "put a ranged weapon in a weapon slot"))
        {
            return false;
        }
        if (empty < 0 && HeroProfile::prefersRanged(profile.cls))
        {
            // No empty slot: the one not in use gives its weapons back to the backpack for it.
            const int slot = active == 0 ? 1 : 0;
            if (slot >= open)
            {
                return false;
            }
            uint32_t old[2] = {slotItem(pack, slot, 0), slotItem(pack, slot, 1)};
            uint16_t cells[2] = {};
            int sizes[2][2] = {};
            for (int hand = 0; hand < 2; ++hand)
            {
                if (old[hand] && (!sizeOf(old[hand], sizes[hand][0], sizes[hand][1]) ||
                                  !fn<FindFree>(g_findFree)(pack, nullptr, sizes[hand][0], sizes[hand][1], &cells[hand], 0)))
                {
                    return false;   // no room for it
                }
            }
            for (uint32_t hand : {0u, 1u})
            {
                if (old[hand])
                {
                    fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), hand, 0, 1);
                }
            }
            if (slotItem(pack, slot, 0) || slotItem(pack, slot, 1))
            {
                LOG("Gear: weapon slot {} would not give its weapons back: no ranged weapon this run", slot + 1);
                g_rangedRefused = true;
                return false;
            }
            for (int hand = 0; hand < 2; ++hand)
            {
                if (old[hand])
                {
                    // The cell found before the other went in: looked for again.
                    uint16_t free = cells[hand];
                    fn<FindFree>(g_findFree)(pack, nullptr, sizes[hand][0], sizes[hand][1], &free, 0);
                    fn<PutItem>(g_putItem)(pack, nullptr, free, old[hand], sizes[hand][0], sizes[hand][1], 1);
                }
            }
            LOG("Gear: weapon slot {} emptied for a ranged weapon (the class fights from afar)", slot + 1);
            empty = slot;
        }
        if (empty < 0)
        {
            return false;
        }
        const bool bow = bowHand(HeroProfile::itemWeaponKind(best));
        // Asked of the game first: the hand it says (4: the other one), and only into a free one.
        uint32_t askedHand = bow ? 0u : 1u;
        int may = canDrop(static_cast<uint32_t>(empty), askedHand, best);
        if (may == 4)
        {
            askedHand ^= 1u;
            may = canDrop(static_cast<uint32_t>(empty), askedHand, best);
        }
        if (may != 1)
        {
            LOG("Gear: ranged weapon {:x} may not go into weapon slot {} (the game's test: {}): not tried again", best,
                empty + 1, may);
            g_rangedRefused = true;
            return false;
        }
        fn<RemoveItem>(g_removeItem)(pack, nullptr, best, 1);
        for (uint32_t hand : {askedHand})
        {
            fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(empty), hand, best, 1);
            if (slotItem(pack, empty, hand) == best)
            {
                LOG("Gear: ranged weapon {:x} (kind {}) put in weapon slot {} of {}, hand {}: {}", best,
                    HeroProfile::itemWeaponKind(best), empty + 1, open, hand, elementName(slotElement(best)));
                g_agentPut.insert(best);
                return true;
            }
        }
        int w = 0, h = 0;
        uint16_t free = 0;
        if (sizeOf(best, w, h) && fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
        {
            fn<PutItem>(g_putItem)(pack, nullptr, free, best, w, h, 1);
        }
        LOG("Gear: ranged weapon {:x} not taken by weapon slot {}: not tried again", best, empty + 1);
        g_rangedRefused = true;
        return false;
    }

    // Whether item `id` lies in the backpack's grid.
    bool inBackpack(uint8_t* pack, uint32_t id)
    {
        bool found = false;
        eachItem(pack, [&](uint32_t item, int, int, int) { found = found || item == id; });
        return found;
    }

    // SlotRetry: per weapon slot, no try before this tick after a «no room in the backpack», and the failures in a row.
    // Back to nothing when a slot's weapon went back, after a merchant trip and after the backpack was sorted.
    DWORD g_slotRetryAt[5] = {};
    int g_slotNoRoom[5] = {};
    void resetSlotRetries()
    {
        for (int i = 0; i < 5; ++i)
        {
            g_slotRetryAt[i] = 0;
            g_slotNoRoom[i] = 0;
        }
    }

    // A weapon slot's weapons back to the backpack, a hand at a time as the game's own drops (the reviewer, P1): each
    // only once a cell is found for it, and put back in its hand if the backpack does not take it. True once the slot
    // is empty; nothing is ever lost.
    bool giveBack(uint8_t* pack, int slot)
    {
        const uint32_t old[2] = {slotItem(pack, slot, 0), slotItem(pack, slot, 1)};
        for (uint32_t hand : {0u, 1u})
        {
            const uint32_t id = old[hand];
            if (!id || (hand == 1 && id == old[0] && !slotItem(pack, slot, 1)))
            {
                continue;
            }
            int w = 0, h = 0;
            uint16_t cell = 0;
            if (!sizeOf(id, w, h) || !fn<FindFree>(g_findFree)(pack, nullptr, w, h, &cell, 0))
            {
                int packCells = 0;
                const int freeCells = freeCellsOf(pack, &packCells);
                if (slot >= 0 && slot < 5)
                {
                    g_slotRetryAt[slot] = GetTickCount() + SlotRetry::delayMs(++g_slotNoRoom[slot]);
                }
                LOG("Gear: weapon slot {}: no room in the backpack for {:x} ({} cells free, a {}x{} piece): the slot left as it "
                    "is, again in {} s", slot + 1, id, freeCells, w, h,
                    slot >= 0 && slot < 5 ? SlotRetry::delayMs(g_slotNoRoom[slot]) / 1000 : 0u);
                return false;
            }
            fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), hand, 0, 1);
            if (slotItem(pack, slot, hand))
            {
                LOG("Gear: weapon slot {} would not give {:x} back: the slots left alone", slot + 1, id);
                g_slotsReady = false;
                return false;
            }
            fn<PutItem>(g_putItem)(pack, nullptr, cell, id, w, h, 1);
            if (!inBackpack(pack, id))
            {
                fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), hand, id, 1);
                LOG("Gear: the backpack did not take {:x} from weapon slot {}: back in its hand {} ({}); the slots left alone",
                    id, slot + 1, hand, slotItem(pack, slot, hand) == id ? "done" : "NOT DONE");
                g_slotsReady = false;
                return false;
            }
            g_noPutOn[id] = GetTickCount();     // not put back on at once (equipOne, the slots): no back and forth
            g_agentPut.erase(id);
            if (slot >= 0 && slot < 5)
            {
                g_slotNoRoom[slot] = 0;     // a weapon went back: the next failure waits 10 s again
                g_slotRetryAt[slot] = 0;
            }
        }
        return !slotItem(pack, slot, 0) && !slotItem(pack, slot, 1);
    }

    std::atomic<uint32_t> g_switchTo{0xFFFFFFFFu};

    void switchSlot(void*)
    {
        const uint32_t slot = g_switchTo.exchange(0xFFFFFFFFu);
        cUI_Manager* ui = cUI_Manager::instance();
        void* taskbar = ui ? static_cast<void*>(ui->taskbar()) : nullptr;
        if (slot < 5 && taskbar && g_selectSlot)
        {
            const GrannyAsync::ModelLock lock;   // the old weapon's model queued, the new one loaded (block AK)
            fn<SelectSlot>(g_selectSlot)(taskbar, nullptr, slot, 1);
        }
    }

    // A weapon in a hand the game does not hold it in, or a two-handed one beside something (the player, 2026-11-16:
    // A2's axe in slot 4's hand 1): put back as the game would have it, in a slot not in use; the slot in use first
    // left for another (the game copies the equipment's hands into it every frame). One a pass. True if acted.
    bool mendHands(cCreature* hero, uint8_t* pack)
    {
        const int open = slotsOpen(hero);
        const int active = *reinterpret_cast<const uint16_t*>(pack + kActiveSlot);
        for (int slot = 0; slot < open; ++slot)
        {
            const uint32_t h0 = slotItem(pack, slot, 0), h1 = slotItem(pack, slot, 1);
            // A hand-0 weapon alone in hand 1, or a one-handed one alone in hand 0 (never legal: the second weapon of
            // the skill for two needs a first one in hand 1).
            const bool wrongHand = (h1 && !h0 && handClass(h1) == 1) || (h0 && !h1 && handClass(h0) == 3);
            const uint32_t wrongId = h1 ? h1 : h0;
            const uint32_t from = h1 ? 1u : 0u, to = 1u - from;
            const uint32_t twoWith = h0 && h1 && h0 != h1 ? (twoHanded(h0) ? h1 : twoHanded(h1) ? h0 : 0) : 0;
            if (!wrongHand && !twoWith)
            {
                continue;
            }
            if (slot == active)
            {
                // Another slot with a weapon taken first (as the keys 1-5), this one mended at a later pass. Only in
                // the agents' copies: in the player's folder it would change his weapon while he plays (the reviewer, M2).
                static const bool s_agentCopy = [] {
                    wchar_t exe[MAX_PATH] = {};
                    GetModuleFileNameW(nullptr, exe, MAX_PATH);
                    std::wstring dir = exe;
                    dir = dir.substr(0, dir.find_last_of(L"\\/"));
                    return dir.substr(dir.find_last_of(L"\\/") + 1).rfind(L"SacredA", 0) == 0;
                }();
                for (int other = 0; s_agentCopy && other < open; ++other)
                {
                    if (other != slot && slotWeapon(pack, other) && GetTickCount() - g_slotSwitchAt > 20000 &&
                        !Tactics::busy(GetTickCount()) &&
                        Act::allowed(Act::Kind::WeaponSlots, "leave a weapon slot whose weapon is in the wrong hand, to mend it"))
                    {
                        LOG("Gear: weapon slot {} holds {:x} in the wrong hand: slot {} taken to mend it", slot + 1,
                            wrongHand ? wrongId : twoWith, other + 1);
                        g_slotSwitchAt = GetTickCount();
                        g_switchTo = static_cast<uint32_t>(other);
                        Inject::engineCall(&switchSlot, nullptr);
                        return true;
                    }
                }
                continue;
            }
            if (!Act::allowed(Act::Kind::WeaponSlots, "put a weapon back in the hand the game holds it in"))
            {
                return false;
            }
            if (wrongHand)
            {
                fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), from, 0, 1);
                fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), to, wrongId, 1);
                const bool done = slotItem(pack, slot, static_cast<int>(to)) == wrongId && !slotItem(pack, slot, static_cast<int>(from));
                if (!done && !slotItem(pack, slot, 0) && !slotItem(pack, slot, 1))
                {
                    fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), from, wrongId, 1);  // as it was
                }
                LOG("Gear: weapon slot {}: {:x} (subclass {}, the game holds it in hand {}) moved from hand {} to hand {}: {}",
                    slot + 1, wrongId, HeroProfile::itemWeaponKind(wrongId), to, from, to,
                    done ? "done" : "refused, left as it was");
                if (!done)
                {
                    g_slotsReady = false;
                }
                return true;
            }
            // Two-handed beside something: the other thing back to the backpack (only with room for it).
            int w = 0, h = 0;
            uint16_t cell = 0;
            const uint32_t hand = twoWith == h0 ? 0u : 1u;
            if (!sizeOf(twoWith, w, h) || !fn<FindFree>(g_findFree)(pack, nullptr, w, h, &cell, 0))
            {
                LOG("Gear: weapon slot {}: {:x} beside a two-handed weapon, no room in the backpack for it", slot + 1, twoWith);
                continue;
            }
            fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), hand, 0, 1);
            if (slotItem(pack, slot, hand))
            {
                g_slotsReady = false;
                return false;
            }
            fn<PutItem>(g_putItem)(pack, nullptr, cell, twoWith, w, h, 1);
            const char* result = "done";
            if (!inBackpack(pack, twoWith))
            {
                fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(slot), hand, twoWith, 1);
                g_slotsReady = false;
                result = slotItem(pack, slot, hand) == twoWith ? "the backpack refused it, put back" : "NOT DONE";
            }
            g_noPutOn[twoWith] = GetTickCount();
            LOG("Gear: weapon slot {}: {:x} was beside a two-handed weapon, back to the backpack: {}", slot + 1, twoWith,
                result);
            return true;
        }
        return false;
    }

    bool fillWeaponSlot(cCreature* hero, uint8_t* pack)
    {
        if (!g_slotsReady)
        {
            return false;
        }
        const int open = slotsOpen(hero);
        const int active = *reinterpret_cast<const uint16_t*>(pack + kActiveSlot);
        // The slots to fill, in order: the empty ones not in use; then, of two that repeat a style or an element, the
        // weaker one not in use, if the agent filled it (the reviewer, P5: never a slot the player made). The first
        // with a distinct weapon in the backpack is filled (P3: each one tried).
        struct Target
        {
            int slot;
            std::string repeats;
            bool ownOnly = false;   // filled again only for a weapon of the hero's class alone
            float minScore = 0.0f;  // an upgrade: only for a weapon worth more than this
        };
        // Never one element in two weapon slots (the player, 2026-11-16 23:00: «nunca armas del mismo elemento en
        // ranuras diferentes»): of two, the weaker one not in use back to the backpack, even with nothing for it.
        // Each slot an element of its own its weapon deals: when the slots' weapons cannot be so, of the slots not in
        // use the weakest one whose leaving lets the others be goes back to the backpack.
        if (!elementsFit(pack, open, -1, 0))
        {
            int weak = -1;
            for (int slot = 0; slot < open; ++slot)
            {
                const uint32_t w = slotWeapon(pack, slot);
                if (!w || slot == active || (!agentCopy() && !g_agentPut.count(w)) || !elementsFit(pack, open, slot, 0))
                {
                    continue;
                }
                weak = weak < 0 || rarityScore(worth(w)) < rarityScore(worth(slotWeapon(pack, weak))) ? slot : weak;
            }
            if (weak >= 0 && weak < 5 && SlotRetry::due(GetTickCount(), g_slotRetryAt[weak]))
            {
                if (!Act::allowed(Act::Kind::WeaponSlots, "give back a weapon with no element of its own beside the other slots"))
                {
                    return false;
                }
                if (giveBack(pack, weak))
                {
                    LOG("Gear: weapon slot {} has no element of its own beside the other slots (it deals {}): its weapons "
                        "back to the backpack", weak + 1, elementName(slotElement(slotWeapon(pack, weak))));
                    return true;
                }
            }
        }
        std::vector<Target> targets;
        for (int slot = 0; slot < open; ++slot)
        {
            if (!slotItem(pack, slot, 0) && !slotItem(pack, slot, 1) && slot != active)
            {
                targets.push_back({slot, ""});
            }
        }
        for (int a = 0; a < open; ++a)
        {
            for (int b = a + 1; b < open; ++b)
            {
                if (a == kFreeSlot || b == kFreeSlot)
                {
                    continue;
                }
                const uint32_t wa = slotWeapon(pack, a), wb = slotWeapon(pack, b);
                const bool sameStyle = wa && wb && styleOf(wa) == styleOf(wb);
                const int ma = elementMask(wa), mb = elementMask(wb);
                const bool sameElement = ma && mb && !assignElements(std::array<int, 2>{ma, mb}.data(), 2, 0);
                if (!sameStyle && !sameElement)
                {
                    continue;
                }
                int weak = rarityScore(worth(wa)) < rarityScore(worth(wb)) ? a : b;
                weak = weak == active ? (weak == a ? b : a) : weak;
                if (weak == active || (!agentCopy() && !g_agentPut.count(slotWeapon(pack, weak))) ||
                    std::any_of(targets.begin(), targets.end(), [&](const Target& t) { return t.slot == weak; }))
                {
                    continue;
                }
                targets.push_back({weak, std::format("repeats slot {}'s {} ({}{})", (weak == a ? b : a) + 1,
                                                     sameStyle ? "style" : "element",
                                                     sameStyle ? std::string(styleName(styleOf(wa))) + " " : "",
                                                     sameElement ? elementName(slotElement(wa)) : "")});
            }
        }
        // A weapon not of the hero's class alone, in a slot not in use: given back for one that is, when there is one
        // (the player, 2026-11-16, option 2: «exclusiva cuando la tenga y, si no, un arma normal de esa categoría»; in
        // the agents' copies any slot, the ones it filled before a restart too; in the player's folder only those).
        for (int slot = 0; slot < open; ++slot)
        {
            const uint32_t w = slotWeapon(pack, slot);
            if (!w || slot == active || slot == kFreeSlot || ownClassOnly(hero, w) || (!agentCopy() && !g_agentPut.count(w)) ||
                std::any_of(targets.begin(), targets.end(), [&](const Target& t) { return t.slot == slot; }))
            {
                continue;
            }
            targets.push_back({slot, "not a weapon of the hero's class alone", true});
        }
        // A better weapon for a slot not in use, of its element or of one no other slot has (the player, 2026-11-16
        // 23:10: «en caso de que encuentre otra del mismo elemento y mejor, pues hace cambio con la que tiene
        // equipada … solo quiero que escoja bien»): by the equipping's 5 % margin; one of the class alone gives way
        // only to another of it.
        for (int slot = 0; slot < open; ++slot)
        {
            const uint32_t w = slotWeapon(pack, slot);
            if (!w || slot == active || (!agentCopy() && !g_agentPut.count(w)) ||
                std::any_of(targets.begin(), targets.end(), [&](const Target& t) { return t.slot == slot; }))
            {
                continue;
            }
            if (slot == kFreeSlot)
            {
                targets.push_back({slot, "a better weapon for it (the free slot: by worth alone)", false, worth(w).score * 1.05f});
                continue;
            }
            targets.push_back({slot, "a better weapon for it", ownClassOnly(hero, w), rarityScore(worth(w)) + worth(w).score * 0.05f});
        }
        // A slot whose weapon found no room lately waits its turn (SlotRetry); the other slots are not held by it.
        {
            const DWORD slotNow = GetTickCount();
            std::erase_if(targets, [slotNow](const Target& t) {
                return t.slot >= 0 && t.slot < 5 && !SlotRetry::due(slotNow, g_slotRetryAt[t.slot]);
            });
        }
        if (targets.empty())
        {
            return false;
        }
        void* types = typeMgr();
        // Of the backpack's weapons with neither a style nor an element another slot has, the one worth most.
        // The hero's class's own first: one of them however it scores against a common one; a common one only with
        // none of its own and the slot not waiting for one (ownOnly).
        int fitExcept = -1;   // the slot `distinct` fills
        const auto distinct = [&](const bool styles[5], const bool elements[5], float& bestScore, bool ownOnly,
                                  int relax) {
            uint32_t best = 0, own = 0;
            float ownScore = 0.0f;
            eachItem(pack, [&](uint32_t id, int, int, int) {
                const uint32_t type = typeOf(id);
                if (const auto t = g_noPutOn.find(id); t != g_noPutOn.end() && GetTickCount() - t->second < 600000)
                {
                    return;
                }
                if ((flagsOf(id) & kQuestItem) || type == 0x1600 || type == 0x1601 || !types ||
                    !fn<SlotAccepts>(g_slotAccepts)(types, nullptr, 13, type) || !fn<CanUse>(g_canUse)(hero, nullptr, id, 0))
                {
                    return;
                }
                (void)elements;
                const int style = styleOf(id);
                // The free slot: by the agent's score alone, any rarity, class, style or element.
                if (fitExcept == kFreeSlot && style >= 0)
                {
                    const float score = worth(id).score;
                    if (!best || score > bestScore)
                    {
                        best = id;
                        bestScore = score;
                    }
                    return;
                }
                if (fitExcept == kFreeSlot || slotElement(id) < 0 || style < 0 || (relax < 1 && styles[style]) ||
                    !elementsFit(pack, open, fitExcept, id))
                {
                    return;
                }
                // The relaxed fill only with a weapon not of the hero's class alone (the player, 2026-11-16 23:00:
                // «el relleno solo sirve para armas que no son exclusivas del personaje»).
                if (relax > 0 && ownClassOnly(hero, id))
                {
                    return;
                }
                const float score = rarityScore(worth(id));
                if (ownClassOnly(hero, id))
                {
                    if (!own || score > ownScore)
                    {
                        own = id;
                        ownScore = score;
                    }
                }
                else if (!best || score > bestScore)
                {
                    best = id;
                    bestScore = score;
                }
            });
            if (own)
            {
                bestScore = ownScore;
                return own;
            }
            return ownOnly ? 0u : best;
        };
        uint32_t best = 0;
        float bestScore = 0.0f;
        int empty = -1;
        std::string repeats;
        bool takenStyles[5] = {}, takenElements[5] = {};
        // An empty slot never left so while the backpack holds a weapon the hero can use (the player, 2026-11-16 22:40:
        // «oblígales a que tengan las armas en las ranuras»): with nothing distinct, one whose style repeats another
        // slot's. Never an element twice (the player, 22:55-23:00: «obligación también los elementos»; «en caso de
        // tener 2 físicas y las ranuras están vacías, solo se equipa la mejor de las 2 en una ranura … en caso de
        // tener una de fuego y otra física, la ranura vacía sí podría completarse»): with no weapon of an element no
        // other slot has, the slot stays empty. A slot given back for a repeat only for a distinct one; a common
        // weapon for any of the class's own.
        for (int relax = 0; relax <= 1 && !best; ++relax)
        {
            for (const Target& t : targets)
            {
                if (relax > 0 && !t.repeats.empty())
                {
                    continue;
                }
                bool styles[5] = {}, elements[5] = {};
                slotsTaken(pack, open, t.slot, styles, elements);
                float score = 0.0f;
                fitExcept = t.slot;
                if (const uint32_t id = distinct(styles, elements, score, t.ownOnly, relax);
                    id && (t.minScore <= 0.0f || score > t.minScore))
                {
                    best = id;
                    bestScore = score;
                    empty = t.slot;
                    repeats = t.repeats;
                    std::copy(styles, styles + 5, takenStyles);
                    std::copy(elements, elements + 5, takenElements);
                    if (relax > 0)
                    {
                        LOG("Gear: weapon slot {} empty and nothing distinct: {:x} put in all the same ({} repeated, its element not)",
                            t.slot + 1, id, "its style");
                    }
                    break;
                }
            }
        }
        if (!best)
        {
            static DWORD s_toldAt = 0;
            if (!s_toldAt || GetTickCount() - s_toldAt > 600000)
            {
                s_toldAt = GetTickCount() | 1;
                std::string which;
                for (const Target& t : targets)
                {
                    which += std::format("{}{}{} ", t.slot + 1, t.repeats.empty() ? "" : " (", t.repeats.empty() ? "" : t.repeats + ")");
                }
                LOG("Gear: weapon slots {}: nothing distinct in the backpack, left as they are", which);
            }
            return false;
        }
        if (!Act::allowed(Act::Kind::WeaponSlots, repeats.empty()
                              ? "put a weapon of a style and an element no other slot has in an empty weapon slot"
                              : "give back a weapon that repeats another slot's style or element, for a distinct one"))
        {
            return false;
        }
        if (!repeats.empty())
        {
            if (!giveBack(pack, empty))
            {
                return false;
            }
            LOG("Gear: weapon slot {} {}: its weapons back to the backpack for {:x} ({}, {})", empty + 1, repeats,
                best, styleName(styleOf(best)), elementName(slotElement(best)));
        }
        // The hand the game holds it in (hand class 1: hand 0), then the game's test on it (4: the other one, a bow's;
        // A7, 2026-11-14), and only a free one. A weapon refused is left for 10 minutes, the slots not given up for it.
        uint32_t hand = handClass(best) == 1 ? 0u : 1u;
        int may = canDrop(static_cast<uint32_t>(empty), hand, best);
        if (may == 4 && handClass(best) != 1)
        {
            hand ^= 1u;
            may = canDrop(static_cast<uint32_t>(empty), hand, best);
        }
        if (may != 1)
        {
            LOG("Gear: weapon {:x} may not go into weapon slot {} (the game's test: {}): left for 10 min", best,
                empty + 1, may);
            g_noPutOn[best] = GetTickCount();
            return false;
        }
        fn<RemoveItem>(g_removeItem)(pack, nullptr, best, 1);
        fn<SetSlotHand>(g_setSlotHand)(pack, nullptr, static_cast<uint32_t>(empty), hand, best, 1);
        if (slotItem(pack, empty, hand) != best)
        {
            // Not taken: back into the backpack, and the slots left alone from now on.
            int w = 0, h = 0;
            uint16_t free = 0;
            if (sizeOf(best, w, h) && fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
            {
                fn<PutItem>(g_putItem)(pack, nullptr, free, best, w, h, 1);
            }
            LOG("Gear: weapon {:x} not taken by weapon slot {}: the slots left alone", best, empty + 1);
            g_slotsReady = false;
            return false;
        }
        LOG("Gear: weapon {:x} put in weapon slot {} of {}: {}, {}, worth {:.0f} (the most damage of those that repeat no "
            "other slot's style or element; taken: {})", best, empty + 1, open, styleName(styleOf(best)),
            elementName(slotElement(best)), bestScore, takenText(takenStyles, takenElements));
        g_agentPut.insert(best);
        return true;
    }

    // Runes of other classes in the backpack (the player, 2026-11-10: «las runas son importantes para
    // intercambiar/usar»): three of them and 500 gold make one of the hero's own at a combo master (AGENT_ADDRESSES
    // «Comerciante de runas»: 2 -> any class for 100, 3 -> own class for 500, 4 -> chosen for 2000).
    std::atomic<int> g_foreignRunes{0};

    int countForeignRunes(cCreature* hero, uint8_t* pack)
    {
        cObjectManager* objects = cObjectManager::instance();
        int n = 0;
        eachItem(pack, [&](uint32_t id, int, int, int) {
            const auto* o = objects ? reinterpret_cast<const uint8_t*>(objects->object(id)) : nullptr;
            if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable && !(flagsOf(id) & kQuestItem) &&
                fn<CanUse>(g_canUse)(hero, nullptr, id, 1) == 0)
            {
                ++n;
            }
        });
        return n;
    }

    // The swap at a combo master's window (Manolito, AGENT_ADDRESSES «Canje por código, sin ratón (bloque S)»): the
    // window cUI_Master is UI window 14 ([[0x17EEBBC] + 0xB8], open while +0x10 & 1); its tab sheet at +0x154 (pages
    // vector +0x78, entries 0x18 with the page at +0x14, the active page u16 +0x84; 1 = the runes' page,
    // cUI_MasterLotto vtable 0x896834), setActivePage 0x729260 thiscall(tab, u16). The page's 4 input slots at
    // +0x24C + i*0x114 start with a drag descriptor {u16 1, u16 0x1C, u32 item id, 0, 0}; refresh 0x6D3FD0 (the price
    // to +0x7B4); the button: pay 0x57FD80(-price) (the game's own gold change, its anti-cheat copies right), doSwap
    // 0x6D4520 (3 runes -> one of the hero's class), the new rune's id at +0x798 (+0x794..+0x7A7 its descriptor), into
    // the backpack with findFree/putItem. show(0) of the page (vtable +0x24) gives back whatever is still in the slots.
    constexpr uintptr_t kUiManager = 0x17EEBBC, kMasterVtable = 0x896798, kLottoVtable = 0x896834;
    constexpr uintptr_t kSetActivePage = 0x729260, kLottoRefresh = 0x6D3FD0, kDoSwap = 0x6D4520;
    constexpr size_t kSlot0 = 0x24C, kSlotSize = 0x114, kResult = 0x794, kPrice = 0x7B4;
    using SetActivePage = void(__fastcall*)(uint8_t* tab, void*, uint16_t page);
    using UiCall = void(__fastcall*)(uint8_t* ui, void*);
    using UiShow = void(__fastcall*)(uint8_t* ui, void*, int show);
    int g_swapsDone = 0;
    DWORD g_lastSwapOverAt = 0;    // when the last visit to a combo master ended (the trips for 3 runes were 7 min apart)
    // Visits in a row with no swap made (the coordinator, 2026-11-17: A7 to the combo master 19 times in 90 min, «0 done,
    // 42 left» at each, 16 min of its time): the next waits 30 min, 60 after two.
    int g_swapsAtLastOver = 0, g_swapVisitsFailed = 0;
    bool g_masterDone = false;     // the swaps over with the window still open (A2 2026-11-12: show(0) left it open)

    // A craftsman's window is worked in only with a craftsman of that trade beside the hero (the player, 2026-11-13:
    // «abre el menú del herrero sin herrero»): a creature near whose +0x200 has the trade's bit (Manolito, block AW:
    // 0x1000 smith, 0x2000 merchant, 0x4000 combo master, 0x4000000 stable). The hero's own trade fields of that block
    // (+0xFC, +0x154) did not read so with a shop open (live, A1, 2026-11-14), so they are not used.
    bool craftsmanBound(const char* window, uint32_t tradeBit)
    {
        const bool beside = (g_tradesNear.load() & tradeBit) != 0;
        if (!beside)
        {
            static DWORD s_toldAt = 0;
            if (const DWORD now = GetTickCount(); !s_toldAt || now - s_toldAt > 30000)
            {
                s_toldAt = now;
                LOG("Gear: the {} window is open with no such craftsman near the hero: not worked in", window);
            }
        }
        return beside;
    }

    // The shop's and the chest's windows closed the game's own way (Manolito, block AY, 2026-11-14, read live on the
    // eight copies): Escape without the focus left the merchant's window marked visible (+0x10 & 1) with the hero
    // thousands of units from the merchant, and the game's canSave (0x75ADB0) says no while any of them is: A3 and
    // A7 could not save for 40 minutes, six of eight copies had it so. onShow(0) is the window's vtable slot 9
    // (thiscall(window, u8 show); the merchant's 0x6DBB70): it unlinks the inventory and tells the rest. The
    // merchant's at the trip's end or with its merchant (window +0x1D8) not there or beyond 1500 units; the chest's
    // after a minute open.
    void closeLeftOpen(const cCreature* hero)
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        cObjectManager* objects = cObjectManager::instance();
        const bool tripOver = g_closeShop.exchange(false);
        if (!ui || !objects || !hero || !Act::may(Act::Kind::Windows))
        {
            return;
        }
        using OnShow = void(__fastcall*)(uint8_t* window, void*, uint32_t show);
        const auto visible = [](const uint8_t* w) {
            return w && !IsBadReadPtr(w, 0x1DC) && (*reinterpret_cast<const uint32_t*>(w + 0x10) & 1) != 0;
        };
        const auto close = [](uint8_t* w, const char* what, const char* why) {
            if (!Act::allowed(Act::Kind::Windows, why))
            {
                return;
            }
            const auto* vt = *reinterpret_cast<const uintptr_t* const*>(w);
            reinterpret_cast<OnShow>(vt[9])(w, nullptr, 0);
            // onShow(0) unlinks the window but may leave its «visible» bit (A6's chest, 2026-11-14: «still marked
            // open» every minute and the game's canSave still saying no): the windows' own close clears it (0x7325C0
            // thiscall(window, bits to clear from +0x10), as the inventory's and the stable's are closed).
            const bool left = (*reinterpret_cast<const uint32_t*>(w + 0x10) & 1) != 0;
            if (left)
            {
                using ClearFlags = void(__fastcall*)(uint8_t* window, void*, uint32_t bits);
                reinterpret_cast<ClearFlags>(0x7325C0)(w, nullptr, 1);
            }
            static DWORD s_closedToldAt = 0;
            if (const DWORD t = GetTickCount(); !s_closedToldAt || t - s_closedToldAt > 10000)
            {
                s_closedToldAt = t;
                LOG("Gear: the {} window closed ({}){}: {}", what, why, left ? ", its visible bit cleared too" : "",
                    *reinterpret_cast<const uint32_t*>(w + 0x10) & 1 ? "still marked open" : "done");
            }
        };
        if (uint8_t* merchant = *reinterpret_cast<uint8_t* const*>(ui + 0x90); visible(merchant))
        {
            const uint32_t npcId = *reinterpret_cast<const uint32_t*>(merchant + 0x1D8);
            const cCreature* npc = npcId ? objects->creature(npcId) : nullptr;
            const bool away = !npc || std::hypot(static_cast<double>(npc->x - hero->x), static_cast<double>(npc->y - hero->y)) > 1500.0;
            if (tripOver || away)
            {
                close(merchant, "merchant's", tripOver ? "the trip is over" : "its merchant is not near");
            }
        }
        static DWORD s_chestSince = 0;
        // Not the storage chest the agent is working in (its visit closes it, by the inventory; the reviewer, S3).
        if (uint8_t* chest = *reinterpret_cast<uint8_t* const*>(ui + 0xC0); visible(chest) && !g_storageId.load())
        {
            const DWORD now = GetTickCount();
            if (!s_chestSince)
            {
                s_chestSince = now ? now : 1;
            }
            else if (now - s_chestSince > 60000)
            {
                close(chest, "chest's", "open a minute");
                s_chestSince = 0;
            }
        }
        else
        {
            s_chestSince = 0;
        }
        // The smith's and the combo master's with no craftsman of that trade beside the hero (A3, 2026-11-16: the
        // smith's left open, «not worked in», and canSave «not now» for 15 min, as the stable's once): closed after 4 s.
        struct Craft
        {
            size_t at;
            uint32_t bit;
            const char* what;
        };
        static constexpr Craft kCraft[2] = {{0x8C, 0x1000, "smith's"}, {0xB8, 0x4000, "combo master's"}};
        static DWORD s_craftSince[2] = {};
        for (int i = 0; i < 2; ++i)
        {
            uint8_t* w = *reinterpret_cast<uint8_t* const*>(ui + kCraft[i].at);
            if (!visible(w) || (g_tradesNear.load() & kCraft[i].bit))
            {
                s_craftSince[i] = 0;
                continue;
            }
            const DWORD now = GetTickCount();
            if (!s_craftSince[i])
            {
                s_craftSince[i] = now ? now : 1;
            }
            else if (now - s_craftSince[i] > 4000)
            {
                close(w, kCraft[i].what, "no such craftsman near the hero");
                s_craftSince[i] = 0;
            }
        }
    }

    // What the open shop takes (block AW, static): the merchant window [uiMgr +0x90], its goods child at +0x154
    // (vtable 0x896968; one shop read live: {5, 100}, weapons only) with 16 pairs {category, ?} at +0x3F0; an item's category is the type's byte +0x2E; who takes
    // 8 takes 0x1C, 7 and 0xF too. The game's own sale drops nothing there that is not in the table («vende armadura
    // en la tienda de armas», the player, 2026-11-13). Not readable: nothing is sold.
    bool merchantTakes(uint32_t type)
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        const uint8_t* merchant = ui ? *reinterpret_cast<const uint8_t* const*>(ui + 0x90) : nullptr;
        // Read live in A1 (block AW-6): +0x154 is the tab sheet (vtable 0x897258), the goods hang from its +0xD8.
        const uint8_t* sheet = merchant ? *reinterpret_cast<const uint8_t* const*>(merchant + 0x154) : nullptr;
        // Not always at +0xD8 (A2, 2026-11-14: the merchant window itself there): the sheet's child with the goods'
        // vtable, wherever it hangs between +0x80 and +0x200.
        const uint8_t* goods = nullptr;
        for (size_t at = 0x80; sheet && at < 0x200 && !goods && !IsBadReadPtr(sheet, 0x200); at += 4)
        {
            const uint8_t* child = *reinterpret_cast<const uint8_t* const*>(sheet + at);
            if (child && !IsBadReadPtr(child, 0x3F0 + 16 * 8) && *reinterpret_cast<const uintptr_t*>(child) == 0x896968)
            {
                goods = child;
            }
        }
        const auto* types = static_cast<const uint8_t*>(typeMgr());
        static DWORD s_toldAt = 0;
        const DWORD now = GetTickCount();
        if (types && (!goods || IsBadReadPtr(goods, 0x3F0 + 16 * 8) || *reinterpret_cast<const uintptr_t*>(goods) != 0x896968))
        {
            // The list not found (some merchants' windows hang it elsewhere: A1's 64c, 2026-11-14, sold nothing for
            // hours, the backpack full): what the shop has on its own shelves tells what it deals in. An item of a
            // category the merchant sells is one he takes.
            const int category = types[type * 0x80 + 0x2E];
            bool onShelves = false;
            for (int page = 0; page < kStockPages && !onShelves; ++page)
            {
                if (uint8_t* stock = entryOf(kFirstStockPage + page))
                {
                    eachItem(stock, [&](uint32_t id, int, int, int) {
                        const uint32_t t = typeOf(id);
                        onShelves |= t && types[t * 0x80 + 0x2E] == category;
                    });
                }
            }
            if (!s_toldAt || now - s_toldAt > 60000)
            {
                s_toldAt = now;
                LOG("Gear: the shop's list of what it takes was not found (merchant {}): by its shelves instead "
                    "(category {:x}: {})",
                    static_cast<const void*>(merchant), category, onShelves ? "sold there" : "not sold there");
            }
            return onShelves;
        }
        if (!goods || !types || IsBadReadPtr(goods, 0x3F0 + 16 * 8) || *reinterpret_cast<const uintptr_t*>(goods) != 0x896968)
        {
            if (!s_toldAt || now - s_toldAt > 60000)
            {
                s_toldAt = now;
                LOG("Gear: the shop's list of what it takes is not readable (merchant {}, goods {}): nothing sold",
                    static_cast<const void*>(merchant), static_cast<const void*>(goods));
            }
            return false;
        }
        const int category = types[type * 0x80 + 0x2E];
        bool takes = false, takes8 = false;
        for (int i = 0; i < 16; ++i)
        {
            const int c = *reinterpret_cast<const int32_t*>(goods + 0x3F0 + i * 8);
            takes |= c == category && c != 0;
            takes8 |= c == 8;
        }
        return takes || (takes8 && (category == 0x1C || category == 7 || category == 0xF));
    }

    uint8_t* masterWindow()
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        uint8_t* master = ui ? *reinterpret_cast<uint8_t* const*>(ui + 0xB8) : nullptr;
        if (!master || *reinterpret_cast<const uintptr_t*>(master) != kMasterVtable ||
            !(*reinterpret_cast<const uint32_t*>(master + 0x10) & 1) || !craftsmanBound("combo master's", 0x4000))
        {
            return nullptr;
        }
        return master;
    }

    // The Dark Elf's swap result loads his rune's model (PAK upgrade_delf.grn), whose texture name crashed the game
    // (Manolito, block AK: Sacred.exe+4502AE, sprintf over it; A5 twice). The guard on that sprintf (GrannyAsync,
    // installModelGuard, 2026-11-12) now gives it a harmless name: his swaps back on (A5 carried 11 runes of other
    // classes, never swapped).
    bool swapCrashes()
    {
        return false;
    }

    // The 4:1 swap picks its rune (Manolito, block AL): the class's rune list 0x6D4160 (cdecl, a std vector of u32
    // types, rising), the arrows' index [0x17EA250] and its reset flag [0x9E14C8], doLottoSelect 0x6D4250 (thiscall ui,
    // heroType, short dir; 2 keeps the index). An art the hero has not learned yet is worth the fourth rune and the
    // 2000 gold (the player, 2026-11-12: «aprender todas las artes es bueno, de los mejores upgrades»); with all of
    // them learned, the 3:1's random rune of the class gives more levels for the runes spent.
    using RuneList = void(__stdcall*)(void* vec, int heroType);
    using ArtOfType = uint16_t(__fastcall*)(void* types, void*, uint32_t type);
    using FindArt = int(__fastcall*)(void* stats, void*, short art);
    using LottoSelect = void(__fastcall*)(uint8_t* ui, void*, int heroType, short dir);
    using GameDelete = void(__cdecl*)(void* p);
    constexpr uintptr_t kRuneList = 0x6D4160, kArtOfType = 0x43AF10, kFindArt = 0x581D40, kLottoSelect = 0x6D4250;
    constexpr uintptr_t kGameDelete = 0x849410, kLottoIndex = 0x17EA250, kLottoReset = 0x9E14C8;

    bool g_no41Run = false;   // a 4:1 pick that did not hold: 3:1 only for the rest of this run

    struct RunePick
    {
        uint32_t type = 0;
        int index = -1;
    };

    // The first rune type of the hero's class whose art he lacks, not one of `skip` (picked already this visit) nor
    // one he carries unread.
    RunePick unlearnedRune(cCreature* hero, uint8_t* pack, const std::vector<uint32_t>& skip)
    {
        RunePick pick;
        void* types = typeMgr();
        if (!types)
        {
            return pick;
        }
        const int heroType = *(reinterpret_cast<const uint8_t*>(hero) + 0x10);
        // STLport vector: start, finish, end of storage. Off the stack and wide (A6 2026-11-13 12:24: a stack
        // cookie failure at the runes' page, the game's list writing past the four dwords it was given here).
        static uint32_t vec[32];
        std::fill(std::begin(vec), std::end(vec), 0u);
        fn<RuneList>(kRuneList)(vec, heroType);
        const auto* first = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(vec[0]));
        const auto* last = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(vec[1]));
        std::vector<uint32_t> carried;
        cObjectManager* objects = cObjectManager::instance();
        eachItem(pack, [&](uint32_t id, int, int, int) {
            const auto* o = objects ? reinterpret_cast<const uint8_t*>(objects->object(id)) : nullptr;
            if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable && fn<CanUse>(g_canUse)(hero, nullptr, id, 1))
            {
                carried.push_back(typeOf(id));
            }
        });
        uint8_t* stats = reinterpret_cast<uint8_t*>(hero) + kStats;
        const auto recBegin = *reinterpret_cast<const uintptr_t*>(stats + 0x102);
        const auto recEnd = *reinterpret_cast<const uintptr_t*>(stats + 0x106);
        const int count = recEnd > recBegin ? static_cast<int>((recEnd - recBegin) / 0x16) : 0;
        if (first && last && last > first && last - first < 512)
        {
            for (const uint32_t* t = first; t < last; ++t)
            {
                const uint16_t art = fn<ArtOfType>(kArtOfType)(types, nullptr, *t);
                if (!art || std::find(skip.begin(), skip.end(), *t) != skip.end() ||
                    std::find(carried.begin(), carried.end(), *t) != carried.end())
                {
                    continue;
                }
                if (fn<FindArt>(kFindArt)(stats, nullptr, static_cast<short>(art)) >= count)
                {
                    pick.type = *t;
                    pick.index = static_cast<int>(t - first);
                    break;
                }
            }
        }
        // The list is left to the game's heap, not freed here (the code reviewer, 2026-11-13: 0x6D4160 grows it with
        // the game's allocator, blocks up to 0x80 bytes from its node pool; operator delete 0x849410 on one of those
        // hands HeapFree a pointer inside a pool page). At most 512 bytes a swap.
        return pick;
    }

    // One step of the swap a frame; true while the master's window holds the agent.
    bool swapRunes(cCreature* hero, uint8_t* pack)
    {
        static DWORD s_openAt = 0;
        static bool s_told = false;
        uint8_t* master = masterWindow();
        static RunePick s_pick;                 // the 4:1's rune for the swap being filled
        static std::vector<uint32_t> s_picked;  // the types picked this visit (learned only once read)
        static bool s_no41 = false;             // the pick did not hold: no 4:1 this visit
        if (!master)
        {
            s_no41 = false;
            s_openAt = 0;
            s_told = false;
            g_masterDone = false;
            s_pick = {};
            s_picked.clear();
            return false;
        }
        if (g_masterDone)
        {
            return false;   // the window's show(0) does not close it: AutoAttack's I closes it with the inventory
        }
        const DWORD now = GetTickCount();
        if (!s_openAt)
        {
            s_openAt = now;
        }
        // +0x154 holds a pointer to the tab sheet (vtable 0x897258), whose +0x78 points to the tab control (vtable
        // 0x897220) with the pages and the active one (Manolito, block AC, 2026-11-11: read as inline, no page found).
        uint8_t* sheet = *reinterpret_cast<uint8_t* const*>(master + 0x154);
        uint8_t* tab = sheet ? *reinterpret_cast<uint8_t* const*>(sheet + 0x78) : nullptr;
        if (!tab)
        {
            return false;
        }
        const auto* pages = *reinterpret_cast<uint8_t* const*>(tab + 0x78);
        const auto* pagesEnd = *reinterpret_cast<uint8_t* const*>(tab + 0x7C);
        uint8_t* lotto = pages && pagesEnd - pages >= 2 * 0x18 ? *reinterpret_cast<uint8_t* const*>(pages + 0x18 + 0x14) : nullptr;
        if (!lotto || *reinterpret_cast<const uintptr_t*>(lotto) != kLottoVtable)
        {
            if (!s_told)
            {
                s_told = true;
                LOG("Gear: combo master's window open, but no runes' page found (pages {})", (pagesEnd - pages) / 0x18);
            }
            return now - s_openAt < 10000;
        }
        if (*reinterpret_cast<const uint16_t*>(tab + 0x84) != 1)
        {
            LOG("Gear: combo master's window open: to the runes' page");
            fn<SetActivePage>(kSetActivePage)(tab, nullptr, 1);
            return true;
        }
        // The swap's rune: into the backpack.
        if (const uint32_t made = *reinterpret_cast<const uint32_t*>(lotto + kResult + 4))
        {
            int w = 0, h = 0;
            uint16_t free = 0;
            if (sizeOf(made, w, h) && fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
            {
                fn<PutItem>(g_putItem)(pack, nullptr, free, made, w, h, 1);
                std::memset(lotto + kResult, 0, 0x14);
                *reinterpret_cast<uint32_t*>(lotto + kPrice) = 0;
                fn<UiCall>(kLottoRefresh)(lotto, nullptr);
                ++g_swapsDone;
                LOG("Gear: rune swap done: new rune {:x} (type {:x}) in the backpack ({} swaps){}", made, typeOf(made),
                    g_swapsDone, s_pick.type ? (typeOf(made) == s_pick.type ? ", the art picked" : ", NOT the art picked")
                                             : "");
                s_pick = {};
                g_runesTried.erase(made);
            }
            else
            {
                LOG("Gear: the swap's rune {:x}: no room in the backpack; given back on closing", made);
                fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(lotto))[0x24 / 4])(lotto, nullptr, 0);
            }
            return true;
        }
        int filled = 0;
        for (int i = 0; i < 4; ++i)
        {
            filled += *reinterpret_cast<const uint32_t*>(lotto + kSlot0 + i * kSlotSize + 4) ? 1 : 0;
        }
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        const uint32_t price3 = *reinterpret_cast<const uint32_t*>(0xAD4B2C + 3 * 4);
        const uint32_t price4 = *reinterpret_cast<const uint32_t*>(0xAD4B2C + 4 * 4);
        const int foreign = countForeignRunes(hero, pack);
        // At the start of a swap: an art still to learn makes it a 4:1 for that art, with the runes and the gold.
        if (filled == 0)
        {
            s_pick = {};
            if (!s_no41 && !g_no41Run && foreign >= 4 && price4 && price4 < 100000 && gold >= price4 + 300)
            {
                s_pick = unlearnedRune(hero, pack, s_picked);
                if (s_pick.type)
                {
                    LOG("Gear: rune swap 4:1 for type {:x} (an art not learned yet, index {} of the class's list)",
                        s_pick.type, s_pick.index);
                }
            }
        }
        const int target = s_pick.type ? 4 : 3;
        if (filled < target && !swapCrashes() && foreign + filled >= target &&
            gold >= (target == 4 ? price4 : price3) + 300)
        {
            // Another rune of another class into the next free slot.
            cObjectManager* objects = cObjectManager::instance();
            uint32_t rune = 0;
            eachItem(pack, [&](uint32_t id, int, int, int) {
                const auto* o = rune || !objects ? nullptr : reinterpret_cast<const uint8_t*>(objects->object(id));
                if (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable && !(flagsOf(id) & kQuestItem) &&
                    fn<CanUse>(g_canUse)(hero, nullptr, id, 1) == 0)
                {
                    rune = id;
                }
            });
            for (int i = 0; rune && i < 4; ++i)
            {
                uint8_t* slot = lotto + kSlot0 + i * kSlotSize;
                if (*reinterpret_cast<const uint32_t*>(slot + 4))
                {
                    continue;
                }
                fn<RemoveItem>(g_removeItem)(pack, nullptr, rune, 1);
                std::memset(slot, 0, 0x14);
                *reinterpret_cast<uint16_t*>(slot) = 1;
                *reinterpret_cast<uint16_t*>(slot + 2) = 0x1C;
                *reinterpret_cast<uint32_t*>(slot + 4) = rune;
                // +8 the object's type, as the player's drop fills it (Manolito, block AK): left 0, doSwap made the
                // result's model from nothing (A5 crashed twice in sprintf over its texture name, same runes).
                *reinterpret_cast<uint32_t*>(slot + 8) = typeOf(rune);
                fn<UiCall>(kLottoRefresh)(lotto, nullptr);
                LOG("Gear: rune {:x} (type {:x}, another class) into the swap's slot {}", rune, typeOf(rune), i + 1);
                return true;
            }
        }
        if (filled == 4 && s_pick.type)
        {
            // The rune picked: the arrows' index set and kept by doLottoSelect, after the refreshes of the filling
            // (each draws a random one); paid and swapped in the same frame, no refresh between.
            const int heroType = *(reinterpret_cast<const uint8_t*>(hero) + 0x10);
            {
                const GrannyAsync::ModelLock lock;
                *reinterpret_cast<uint32_t*>(kLottoIndex) = static_cast<uint32_t>(s_pick.index);
                *reinterpret_cast<uint8_t*>(kLottoReset) = 0;
                fn<LottoSelect>(kLottoSelect)(lotto, nullptr, heroType, 2);
            }
            const uint32_t shown = *reinterpret_cast<const uint32_t*>(lotto + kPrice);
            if (shown != s_pick.type)
            {
                // The runes back and the window closed; the next visit swaps 3:1.
                LOG("Gear: rune swap 4:1: the page shows type {:x}, not {:x}: closing, the next visit 3:1", shown,
                    s_pick.type);
                s_no41 = true;
                s_pick = {};
                g_no41Run = true;
                fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(lotto))[0x24 / 4])(lotto, nullptr, 0);
                fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(master))[0x24 / 4])(master, nullptr, 0);
                g_masterDone = true;
                return true;
            }
            if (gold >= price4 && price4 && price4 < 100000)
            {
                fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price4));
                {
                    const GrannyAsync::ModelLock lock;
                    fn<UiCall>(kDoSwap)(lotto, nullptr);
                }
                s_picked.push_back(s_pick.type);
                LOG("Gear: 4 runes of other classes swapped for {} gold (type {:x}, an art not learned yet)", price4,
                    s_pick.type);
                noteTrade(true, 0, price4, "rune swaps");
                return true;
            }
        }
        if (filled == 3 && !s_pick.type)
        {
            const uint32_t price = *reinterpret_cast<const uint32_t*>(0xAD4B2C + filled * 4);
            if (gold >= price && price && price < 100000)
            {
                fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price));
                // doSwap reloads the page itself (0x6D4610(1)); a refresh right after it freed and loaded the new
                // rune's model a second time in the same pass (Manolito, block AK: the crash in sprintf over a
                // texture name, Sacred.exe+4502AE, came from that reload).
                {
                    const GrannyAsync::ModelLock lock;
                    fn<UiCall>(kDoSwap)(lotto, nullptr);
                }
                LOG("Gear: 3 runes of other classes swapped for {} gold (one of the hero's class)", price);
                noteTrade(true, 0, price, "rune swaps");
                return true;
            }
        }
        // Nothing more to swap: whatever is in the slots back to the backpack, the window closed.
        // What decided it (the stuck solver, 2026-11-16: A7 «0 done, 38 left» at every visit since 14-11 15:50 with ~912 000
        // gold, 3.7 s after the window opened, no «into the swap's slot» line, while A8 swapped at 09:18 the same build).
        LOG("Gear: rune swap not made: slots filled {}, target {}, runes of other classes {}, gold {}, price 3 {} 4 {}, "
            "4:1 pick {:x} (no41 {}/{}), active page {}, result {:x}, swapCrashes {}",
            filled, target, foreign, gold, price3, price4, s_pick.type, s_no41, g_no41Run,
            *reinterpret_cast<const uint16_t*>(tab + 0x84), *reinterpret_cast<const uint32_t*>(lotto + kResult + 4),
            swapCrashes());
        LOG("Gear: rune swaps over ({} done, {} runes of other classes left): closing the master's window", g_swapsDone,
            countForeignRunes(hero, pack));
        fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(lotto))[0x24 / 4])(lotto, nullptr, 0);
        fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(master))[0x24 / 4])(master, nullptr, 0);
        g_foreignRunes = countForeignRunes(hero, pack);
        g_lastSwapOverAt = GetTickCount();
        g_swapVisitsFailed = g_swapsDone == g_swapsAtLastOver ? g_swapVisitsFailed + 1 : 0;
        g_swapsAtLastOver = g_swapsDone;
        if (g_swapVisitsFailed)
        {
            LOG("Gear: no rune swapped at this visit ({} in a row): the combo master gone to again in {} min",
                g_swapVisitsFailed, g_swapVisitsFailed >= 2 ? 60 : 30);
        }
        g_masterDone = true;
        return true;
    }

    // Combos at a combo master (the tutorial's step 15; the player, 2026-11-10: «tienen que saber hacer todo el
    // tutorial perfectamente»). Manolito, block V1: the master's tab page 0 is cUI_MasterCombo (vtable 0x8967E4); its 4
    // art slots hold the art's id (dword) at +0x2CC + i*0x188 and its level (u16) at +0x2D0 + i*0x188, and each counts
    // only when it matches the template of the dropped descriptor (+0x778, u16 kind 4; +0x780 u16 ids[4], +0x788 u8
    // levels[4]); learn 0x6D22A0 thiscall(page, u32 the local player's id), ret 4: it checks the gold, finds the free
    // combo, stores it (stats +0x10E), pays with the game's own addGold and empties the slots. Of the hero's learned
    // arts (stats +0x102..+0x106, 22 bytes: u32 kind 1 spell / 2 weapon art, u16 id at +4, u16 level at +6) the 2-3 of
    // one kind with the highest levels, not mixed (mixing unconfirmed). One combo for now (the tutorial's lesson).
    constexpr uintptr_t kComboPageVtable = 0x8967E4, kLearnCombo = 0x6D22A0;
    using LearnCombo = void(__fastcall*)(uint8_t* page, void*, uint32_t player);
    std::atomic<bool> g_wantCombo{false};
    DWORD g_comboTriedAt = 0;
    // Paid at the master with no combo seen after (2026-11-12: 1500 gold a try, 4 tries a visit, comboCount still 0 on
    // 5 copies): no more tries this run until the combo list is read right (Manolito asked).
    bool g_comboPaid = false;

    // The hero's 4 combo records (Manolito, block AJ, 2026-11-12): the vector [stats+0x10E, stats+0x112), 0x26 bytes
    // each: +0 u16 the slot's key, +2 u32 ids[4], +0x12 u16 levels[4]. A combo is learned when any id is set.
    constexpr size_t kComboRecord = 0x26;

    const uint8_t* comboRecords(const uint8_t* st, int& count)
    {
        const uint8_t* begin = *reinterpret_cast<uint8_t* const*>(st + 0x10E);
        const uint8_t* end = *reinterpret_cast<uint8_t* const*>(st + 0x112);
        count = begin && end > begin ? static_cast<int>(std::min<ptrdiff_t>((end - begin) / static_cast<ptrdiff_t>(kComboRecord), 4)) : 0;
        return begin;
    }

    bool comboSet(const uint8_t* r)
    {
        for (int k = 0; k < 4; ++k)
        {
            if (*reinterpret_cast<const uint32_t*>(r + 2 + k * 4))
            {
                return true;
            }
        }
        return false;
    }

    int comboCount(const uint8_t* st)
    {
        int records = 0;
        const uint8_t* combos = comboRecords(st, records);
        int n = 0;
        for (int i = 0; i < records; ++i)
        {
            n += comboSet(combos + i * kComboRecord) ? 1 : 0;
        }
        return n;
    }

    // The arts for the next combo: up to 3 of the kind with the most, highest levels first; 0 when under 2.
    // The combos of each class's guide (docs/Planes/<Class>.ini [Roles] Combo*), by HeroProfile::Class: one art, x1
    // for a buff (cast without spending its recharge) or x4 for a boss killer (GGuirao13, G1/S1; M1/M2 back no combo,
    // the meadow x1 by the same rule). An empty row keeps the old pick. The vampiress: none (her forms are the
    // player's call, 2026-11-12; Planes-correcciones-parches.md).
    struct ComboWish
    {
        uint32_t art;
        int times;
    };
    constexpr ComboWish kComboPlan[10][3] = {
        {},                                         // unknown
        {{0x15, 1}, {0x42E, 4}, {0x11, 1}},         // seraphim: faith's strength, hard hit x4, blades of light
        {{0x3F7, 1}, {0x422, 4}, {0x421, 4}},       // gladiator: heroic courage, hard hit x4, multi-hit x4
        {{0x1F, 1}, {0x5, 1}},                      // battle mage: phantom meadow, fireball
        {{0x417, 1}, {0x412, 4}, {0x418, 1}},       // dark elf: testosterone, cobra x4, adrenaline (no guide combo: the rule)
        {{0x3F0, 4}},                               // wood elf: penetrating arrow x4 (E1, E2)
        {}, {},                                     // vampiress (both forms): the player's call
        {{0x3B, 1}, {0x437, 4}, {0x43A, 1}},        // dwarf: dwarven steel, heavy blow x4, battle rage (N1 none: the rule)
        {{0x3F, 1}, {0x40, 4}},                     // daemon: infernal power, hell sphere x4 (A1)
    };

    int comboArts(const uint8_t* st, uint32_t ids[4], uint16_t levels[4])
    {
        struct Art
        {
            uint32_t kind;
            uint16_t id, level;
        };
        std::vector<Art> arts;
        const uint8_t* begin = *reinterpret_cast<uint8_t* const*>(st + 0x102);
        const uint8_t* end = *reinterpret_cast<uint8_t* const*>(st + 0x106);
        for (const uint8_t* a = begin; begin && end > begin && end - begin < 22 * 64 && a + 22 <= end; a += 22)
        {
            const uint32_t kind = *reinterpret_cast<const uint32_t*>(a);
            const uint16_t id = *reinterpret_cast<const uint16_t*>(a + 4), level = *reinterpret_cast<const uint16_t*>(a + 6);
            if ((kind == 1 || kind == 2) && id && level)
            {
                arts.push_back({kind, id, level});
            }
        }
        const auto count = [&](uint32_t k) {
            return std::count_if(arts.begin(), arts.end(), [&](const Art& a) { return a.kind == k; });
        };
        // The guide's first combo whose art is learned and not yet in a combo; with a plan and none left, none (the
        // guides back no mix).
        const auto& plan = kComboPlan[std::min<uint32_t>(static_cast<uint32_t>(HeroProfile::current().cls), 9)];
        if (plan[0].art)
        {
            int records = 0;
            const uint8_t* combos = comboRecords(st, records);
            for (const ComboWish& w : plan)
            {
                const auto a = std::find_if(arts.begin(), arts.end(), [&](const Art& x) { return x.id == w.art; });
                bool known = false;
                for (int i = 0; combos && i < records && !known; ++i)
                {
                    known = comboSet(combos + i * kComboRecord) &&
                            *reinterpret_cast<const uint32_t*>(combos + i * kComboRecord + 2) == w.art;
                }
                if (w.art && a != arts.end() && !known)
                {
                    for (int i = 0; i < 4; ++i)
                    {
                        ids[i] = i < w.times ? a->id : 0;
                        levels[i] = i < w.times ? a->level : 0;
                    }
                    return w.times;
                }
            }
            return 0;
        }
        const uint32_t kind = count(2) >= count(1) ? 2 : 1;
        std::erase_if(arts, [&](const Art& a) { return a.kind != kind; });
        std::sort(arts.begin(), arts.end(), [](const Art& a, const Art& b) { return a.level > b.level; });
        const int n = static_cast<int>(std::min<size_t>(arts.size(), 3));
        for (int i = 0; i < 4; ++i)
        {
            ids[i] = i < n ? arts[i].id : 0;
            levels[i] = i < n ? arts[i].level : 0;
        }
        return n >= 2 ? n : 0;
    }

    // One step a frame at the master's window; true while it holds the agent.
    bool makeCombo(cCreature* hero)
    {
        static int s_steps = 0;
        uint8_t* master = masterWindow();
        if (!master || !g_wantCombo)
        {
            s_steps = 0;
            return false;
        }
        const uint8_t* st = reinterpret_cast<const uint8_t*>(hero) + kStats;
        // +0x154 holds a pointer to the tab sheet (vtable 0x897258), whose +0x78 points to the tab control (vtable
        // 0x897220) with the pages and the active one (Manolito, block AC, 2026-11-11: read as inline, no page found).
        uint8_t* sheet = *reinterpret_cast<uint8_t* const*>(master + 0x154);
        uint8_t* tab = sheet ? *reinterpret_cast<uint8_t* const*>(sheet + 0x78) : nullptr;
        if (!tab)
        {
            return false;
        }
        const auto* pages = *reinterpret_cast<uint8_t* const*>(tab + 0x78);
        const auto* pagesEnd = *reinterpret_cast<uint8_t* const*>(tab + 0x7C);
        uint8_t* page = pages && pagesEnd - pages >= 0x18 ? *reinterpret_cast<uint8_t* const*>(pages + 0x14) : nullptr;
        const auto giveUp = [&](const char* why) {
            LOG("Gear: combo: {}; left 30 min", why);
            g_wantCombo = false;
            g_comboTriedAt = GetTickCount();
            return true;
        };
        if (!page || *reinterpret_cast<const uintptr_t*>(page) != kComboPageVtable)
        {
            return giveUp("no combos' page in the master's window");
        }
        if (++s_steps > 4)
        {
            return giveUp("not learned after 4 steps");
        }
        if (*reinterpret_cast<const uint16_t*>(tab + 0x84) != 0)
        {
            LOG("Gear: combo master's window open: to the combos' page");
            fn<SetActivePage>(kSetActivePage)(tab, nullptr, 0);
            return true;
        }
        uint32_t ids[4];
        uint16_t levels[4];
        const int n = comboArts(st, ids, levels);
        if (!n)
        {
            return giveUp("fewer than 2 arts of one kind");
        }
        const int before = comboCount(st);
        // The free record's key into +0x77C: learn stores only into the record whose key matches it, else it charges
        // and stores nothing (Manolito, block AJ: the zeroed template left it 0, 1500 gold a try lost). The template's
        // ids and levels (+0x780..+0x78B) stay zero (block AC: filled, the price reads 0, a cheat).
        int records = 0;
        const uint8_t* combos = comboRecords(st, records);
        int freeRecord = -1;
        for (int i = 0; i < records && freeRecord < 0; ++i)
        {
            freeRecord = comboSet(combos + i * kComboRecord) ? -1 : i;
        }
        if (freeRecord < 0)
        {
            return giveUp("no free combo record");
        }
        *reinterpret_cast<uint16_t*>(page + 0x77C) = *reinterpret_cast<const uint16_t*>(combos + freeRecord * kComboRecord);
        std::memset(page + 0x780, 0, 0x0C);
        for (int i = 0; i < 4; ++i)
        {
            *reinterpret_cast<uint32_t*>(page + 0x2CC + i * 0x188) = ids[i];
            *reinterpret_cast<uint16_t*>(page + 0x2D0 + i * 0x188) = levels[i];
        }
        const uint8_t* local = *reinterpret_cast<const uint8_t* const*>(0x182EBE8);
        const uint32_t player = local ? *reinterpret_cast<const uint32_t*>(local + 0x14) : 0;
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        const auto dumpRecords = [&](const char* when) {
            std::string line;
            for (int i = 0; i < records; ++i)
            {
                const uint8_t* r = combos + i * kComboRecord;
                line += std::format(" [{}] key {:x} ids {:x} {:x} {:x} {:x}", i, *reinterpret_cast<const uint16_t*>(r),
                                    *reinterpret_cast<const uint32_t*>(r + 2), *reinterpret_cast<const uint32_t*>(r + 6),
                                    *reinterpret_cast<const uint32_t*>(r + 10), *reinterpret_cast<const uint32_t*>(r + 14));
            }
            LOG("Gear: combo records {} ({}, page +0x778 {:x} +0x77C {:x}, slots {:x} {:x} {:x}):{}", when, records,
                *reinterpret_cast<const uint16_t*>(page + 0x778), *reinterpret_cast<const uint16_t*>(page + 0x77C),
                *reinterpret_cast<const uint32_t*>(page + 0x2CC), *reinterpret_cast<const uint32_t*>(page + 0x2CC + 0x188),
                *reinterpret_cast<const uint32_t*>(page + 0x2CC + 2 * 0x188), line);
        };
        // The real price (Manolito, block AJ: 0x6D23E0 fastcall(page), the arts filled times the sum of their costs):
        // learn returns unless the gold is above it; with 3 arts too dear, 2 (twice their sum) tried.
        using ComboPrice = uint32_t(__fastcall*)(uint8_t* page);
        uint32_t price = fn<ComboPrice>(0x6D23E0)(page);
        int used = n;
        if (gold <= price && n >= 3)
        {
            for (int i = 2; i < 4; ++i)
            {
                *reinterpret_cast<uint32_t*>(page + 0x2CC + i * 0x188) = 0;
                *reinterpret_cast<uint16_t*>(page + 0x2D0 + i * 0x188) = 0;
                ids[i] = 0;
                levels[i] = 0;
            }
            used = 2;
            price = fn<ComboPrice>(0x6D23E0)(page);
        }
        if (gold <= price || price >= 1000000)
        {
            for (int i = 0; i < 4; ++i)
            {
                *reinterpret_cast<uint32_t*>(page + 0x2CC + i * 0x188) = 0;
                *reinterpret_cast<uint16_t*>(page + 0x2D0 + i * 0x188) = 0;
            }
            LOG("Gear: combo of {} arts costs {} gold, {} in hand: not yet", used, price, gold);
            return giveUp("too dear for now");
        }
        dumpRecords("before");
        fn<LearnCombo>(kLearnCombo)(page, nullptr, player);
        dumpRecords("after");
        const int after = comboCount(st);
        const uint32_t left = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        if (after > before)
        {
            LOG("Gear: combo learned at the master: arts {:x} {:x} {:x} (levels {} {} {}) for {} gold, {} combos now",
                ids[0], ids[1], ids[2], levels[0], levels[1], levels[2], gold - left, after);
            g_wantCombo = false;
            g_comboTriedAt = GetTickCount();
            return true;
        }
        if (left < gold)
        {
            LOG("Gear: combo paid ({} gold) but not seen among the hero's combos (+0x10E): no more tries this run",
                gold - left);
            g_comboPaid = true;
            g_wantCombo = false;
            g_comboTriedAt = GetTickCount();
            return true;
        }
        LOG("Gear: combo not learned (try {}, {} arts, {} gold)", s_steps, n, gold);
        for (int i = 0; i < 4; ++i)
        {
            *reinterpret_cast<uint32_t*>(page + 0x2CC + i * 0x188) = 0;
            *reinterpret_cast<uint16_t*>(page + 0x2D0 + i * 0x188) = 0;
        }
        std::memset(page + 0x780, 0, 0x0C);
        return true;
    }

    // Socketing at a smith (the tutorial's step 16; the player: «tienen que saber hacer todo el tutorial
    // perfectamente»). Manolito, block V2: the smith's window cUI_Blacksmith (vtable 0x896288) is UI window 3
    // ([[0x17EEBBC] + 0x8C], open while +0x10 & 1), opened by a use click on the smith as a merchant's. Its base item
    // goes into its own inventory [bs + 0x154] (putItem, then refresh 0x6A2470 thiscall(bs, id), ret 4); the free
    // sockets come to bs + 0x15C; what goes in, into 4 slots at bs + 0x4C4 + i*0x10C as a drag descriptor {u16 1,
    // u16 0x1C, u32 id, 0, 0} (out of the backpack first); forge 0x6A2660 thiscall(bs), no arguments: it prices,
    // pays with the game's addGold and sets each one. An item's sockets: 0x5BE9C0 thiscall(item) counts the
    // non-zero bytes at item + 0x124..+0x12B; those used are the vector item + 0x100..+0x104 (0x82 bytes each); the
    // item from the object table through __RTDynamicCast 0x84A961(obj, 0, 0x8EB648, 0x94EBC0, 0). What fits:
    // 0x428780 thiscall([0xAAB5E4], type), ret 4, al 1. Backpack items only (the worn ones would have to come off).
    constexpr uintptr_t kSmithVtable = 0x896288, kSmithRefresh = 0x6A2470, kForge = 0x6A2660;
    constexpr uintptr_t kSocketCount = 0x5BE9C0, kSocketable = 0x428780, kDynamicCast = 0x84A961;
    using SmithRefresh = void(__fastcall*)(uint8_t* bs, void*, uint32_t id);
    using SocketCount = int(__fastcall*)(const uint8_t* item, void*);
    using Socketable = uint8_t(__fastcall*)(void* types, void*, uint32_t type);
    using DynamicCast = void*(__cdecl*)(void* object, long delta, void* from, void* to, int reference);
    std::atomic<bool> g_wantSocket{false};
    DWORD g_socketTriedAt = 0;

    const uint8_t* itemBase(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* o = objects ? objects->object(id) : nullptr;
        return o ? static_cast<const uint8_t*>(fn<DynamicCast>(kDynamicCast)(o, 0, reinterpret_cast<void*>(0x8EB648),
                                                                             reinterpret_cast<void*>(0x94EBC0), 0))
                 : nullptr;
    }

    int freeSockets(uint32_t id)
    {
        const uint8_t* item = itemBase(id);
        if (!item)
        {
            return 0;
        }
        const int sockets = fn<SocketCount>(kSocketCount)(item, nullptr);
        const auto* begin = *reinterpret_cast<const uint8_t* const*>(item + 0x100);
        const auto* end = *reinterpret_cast<const uint8_t* const*>(item + 0x104);
        const int used = begin && end >= begin ? static_cast<int>((end - begin) / 0x82) : 0;
        return sockets > 0 && sockets <= 8 ? std::max(0, sockets - used) : 0;
    }

    bool socketable(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        const auto* o = objects ? reinterpret_cast<const uint8_t*>(objects->object(id)) : nullptr;
        const uint32_t type = typeOf(id);
        void* types = *reinterpret_cast<void* const*>(0xAAB5E4);
        return o && type && types && *reinterpret_cast<const uintptr_t*>(o) != kRuneVtable && !(flagsOf(id) & kQuestItem) &&
               fn<Socketable>(kSocketable)(types, nullptr, type) != 0;
    }

    // The base (a backpack item with free sockets, one the hero would wear first) and what goes in; 0 when none.
    uint32_t socketPlan(cCreature* hero, uint8_t* pack, std::vector<uint32_t>& gems)
    {
        uint32_t base = 0;
        bool baseWorn = false;
        gems.clear();
        eachItem(pack, [&](uint32_t id, int, int, int) {
            if (flagsOf(id) & kQuestItem)
            {
                return;
            }
            if (socketable(id))
            {
                gems.push_back(id);
                return;
            }
            // Only a base the hero would wear (the player, 2026-11-15: «mejora todo tipo de equipamiento, mismo aquella
            // que ni puede equiparse»): gems spent on something it cannot put on are wasted.
            // And only of the hero's class (the player, 2026-11-16: the Wood Elf socketed 4 gems into a Seraphim's
            // piece, 3487 gold): bestSlot reads the slots, not the class; canUse mode 1 is the class test alone, so a
            // piece of its own class for a later level still counts.
            if (freeSockets(id) > 0 && g_canUse && fn<CanUse>(g_canUse)(hero, nullptr, id, 1) != 0 &&
                bestSlot(hero, id, 0.0f) >= 0)
            {
                if (!base || !baseWorn)
                {
                    base = id;
                    baseWorn = true;
                }
            }
        });
        return gems.empty() ? 0 : base;
    }

    uint8_t* smithWindow()
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        uint8_t* bs = ui ? *reinterpret_cast<uint8_t* const*>(ui + 0x8C) : nullptr;
        if (!bs || *reinterpret_cast<const uintptr_t*>(bs) != kSmithVtable ||
            !(*reinterpret_cast<const uint32_t*>(bs + 0x10) & 1) || !craftsmanBound("smith's", 0x1000))
        {
            return nullptr;
        }
        return bs;
    }

    // One step a frame at the smith's window; true while it holds the agent.
    bool socketAtSmith(cCreature* hero, uint8_t* pack)
    {
        static uint32_t s_base = 0;
        static int s_steps = 0;
        uint8_t* bs = smithWindow();
        if (!bs || !g_wantSocket)
        {
            s_base = 0;
            s_steps = 0;
            return false;
        }
        const auto done = [&](const char* why) {
            LOG("Gear: socketing: {}", why);
            // The base left on the smith's table back into the backpack (the code reviewer: an early end left it).
            if (s_base)
            {
                int bw = 0, bh = 0;
                uint16_t cell = 0;
                uint8_t* table = *reinterpret_cast<uint8_t* const*>(bs + 0x154);
                if (table && sizeOf(s_base, bw, bh) && fn<FindFree>(g_findFree)(pack, nullptr, bw, bh, &cell, 0))
                {
                    fn<RemoveItem>(g_removeItem)(table, nullptr, s_base, 1);
                    fn<PutItem>(g_putItem)(pack, nullptr, cell, s_base, bw, bh, 1);
                }
                s_base = 0;
            }
            g_wantSocket = false;
            g_socketTriedAt = GetTickCount();
            return true;
        };
        uint8_t* inv = *reinterpret_cast<uint8_t* const*>(bs + 0x154);
        if (!inv)
        {
            return done("the smith's window has no item place");
        }
        if (++s_steps > 12)
        {
            return done("given up after 12 steps");
        }
        if (!s_base)
        {
            std::vector<uint32_t> gems;
            const uint32_t base = socketPlan(hero, pack, gems);
            int w = 0, h = 0;
            uint16_t cell = 0;
            if (!base || !sizeOf(base, w, h) || !fn<FindFree>(g_findFree)(inv, nullptr, w, h, &cell, 0))
            {
                return done("nothing to socket here");
            }
            fn<RemoveItem>(g_removeItem)(pack, nullptr, base, 1);
            fn<PutItem>(g_putItem)(inv, nullptr, cell, base, w, h, 1);
            fn<SmithRefresh>(kSmithRefresh)(bs, nullptr, base);
            s_base = base;
            LOG("Gear: socketing: {:x} (type {:x}, {} free sockets) onto the smith's table", base, typeOf(base),
                freeSockets(base));
            return true;
        }
        const int before = freeSockets(s_base);
        std::vector<uint32_t> gems;
        eachItem(pack, [&](uint32_t id, int, int, int) {
            if (socketable(id))
            {
                gems.push_back(id);
            }
        });
        int placed = 0;
        for (int i = 0; i < 4 && i < before; ++i)
        {
            uint8_t* slot = bs + 0x4C4 + i * 0x10C;
            if (*reinterpret_cast<const uint32_t*>(slot + 4))
            {
                ++placed;
                continue;
            }
            if (gems.empty())
            {
                break;
            }
            const uint32_t gem = gems.back();
            gems.pop_back();
            fn<RemoveItem>(g_removeItem)(pack, nullptr, gem, 1);
            std::memset(slot, 0, 0x14);
            *reinterpret_cast<uint16_t*>(slot) = 1;
            *reinterpret_cast<uint16_t*>(slot + 2) = 0x1C;
            *reinterpret_cast<uint32_t*>(slot + 4) = gem;
            ++placed;
            LOG("Gear: socketing: {:x} (type {:x}) into socket {}", gem, typeOf(gem), i + 1);
        }
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        if (placed)
        {
            fn<UiCall>(kForge)(bs, nullptr);
        }
        const int after = freeSockets(s_base);
        const uint32_t left = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        // The item back into the backpack, whatever came of it; what is still in the slots is given back on closing.
        int w = 0, h = 0;
        uint16_t free = 0;
        if (sizeOf(s_base, w, h) && fn<FindFree>(g_findFree)(pack, nullptr, w, h, &free, 0))
        {
            fn<RemoveItem>(g_removeItem)(inv, nullptr, s_base, 1);
            fn<PutItem>(g_putItem)(pack, nullptr, free, s_base, w, h, 1);
            fn<SmithRefresh>(kSmithRefresh)(bs, nullptr, 0);
        }
        LOG("Gear: socketing {:x}: {} placed, free sockets {} -> {}, {} gold paid", s_base, placed, before, after,
            gold - left);
        s_base = 0;
        fn<UiShow>((*reinterpret_cast<uintptr_t* const*>(bs))[0x24 / 4])(bs, nullptr, 0);
        return done(after < before ? "done" : "nothing set");
    }

    // A horse from a stable (the tutorial's step 10). Manolito, block V3b: cUI_Horse (vtable 0x896528) is UI window 17
    // ([[0x17EEBBC] + 0xC4], open while +0x10 & 1), opened by a use click on the stable man; it offers one horse, its
    // id at +0x154, the price at +0x15C (the riding skill's discount in it). Buying as its button does: bind 0x55C640
    // thiscall(hero, horse id, 1), ret 8 (hero +0x570 the horse, the horse's +0x570 the rider), then 0x5498F0
    // thiscall(horse, 0, 1), and the price paid with the game's own addGold.
    constexpr uintptr_t kHorseVtable = 0x896528, kBindHorse = 0x55C640, kHorseSettle = 0x5498F0;
    using BindHorse = void(__fastcall*)(void* creature, void*, uint32_t id, int flag);
    using HorseSettle = void(__fastcall*)(void* creature, void*, int n, int flag);
    std::atomic<bool> g_wantHorse{false};
    std::atomic<bool> g_horseUpgrade{false};    // a stable near has a clearly better horse than the hero's
    DWORD g_horseTriedAt = 0;

    bool buyHorse(cCreature* hero)
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        uint8_t* w = ui ? *reinterpret_cast<uint8_t* const*>(ui + 0xC4) : nullptr;
        if (!w || *reinterpret_cast<const uintptr_t*>(w) != kHorseVtable ||
            !(*reinterpret_cast<const uint32_t*>(w + 0x10) & 1) || !craftsmanBound("stable's", 0x4000000))
        {
            return false;
        }
        const auto close = [&](const char* why) {
            LOG("Gear: horse: {}", why);
            g_wantHorse = false;
            g_horseTriedAt = GetTickCount();
            // Its vtable +0x24 is an empty notice (Manolito): the windows' own close 0x7325C0 thiscall(window, bits
            // to clear from +0x10), ret 4, as the big map closes itself.
            using ClearFlags = void(__fastcall*)(uint8_t* window, void*, uint32_t bits);
            fn<ClearFlags>(0x7325C0)(w, nullptr, 1);
            // show(0) leaves this window open (the live verifier, 2026-11-10: flags 5 five minutes on): Escape, as a
            // player closes it, only while it is still open (Escape with none open would bring up the game menu).
            if (*reinterpret_cast<const uint32_t*>(w + 0x10) & 1)
            {
                Inject::key(VK_ESCAPE, true);
                Inject::key(VK_ESCAPE, false);
            }
            return true;
        };
        if (!g_wantHorse)
        {
            return false;
        }
        // The offer is filled a moment after the window opens (the live verifier, 2026-11-10: «no horse offered»
        // on the first frame): up to 3 s for it.
        static DWORD s_openAt = 0, s_lastSeen = 0;
        const DWORD tick = GetTickCount();
        if (!s_openAt || tick - s_lastSeen > 1000)
        {
            s_openAt = tick;
        }
        s_lastSeen = tick;
        // The window opens empty (the live verifier, 2026-11-10: +0x154 still 0 minutes on); the game fills it on a
        // click on the horse. Manolito, V3b live: the horse for sale is bound to the stable man both ways (man +0x570
        // the horse, the horse's +0x570 the man; the man's id at window +0x158): offered here with 0x6BEB90
        // thiscall(window, horse id), ret 4, which also sets the price.
        static DWORD s_offeredAt = 0;
        if (!*reinterpret_cast<const uint32_t*>(w + 0x154) && s_offeredAt < s_openAt)
        {
            s_offeredAt = tick;
            cObjectManager* om = cObjectManager::instance();
            const uint32_t manId = *reinterpret_cast<const uint32_t*>(w + 0x158);
            const auto* man = om && manId ? reinterpret_cast<const uint8_t*>(om->object(manId)) : nullptr;
            const uint32_t forSale = man ? *reinterpret_cast<const uint32_t*>(man + 0x570) : 0;
            const auto* offered = om && forSale ? reinterpret_cast<const uint8_t*>(om->creature(forSale)) : nullptr;
            if (offered && *reinterpret_cast<const uint32_t*>(offered + 0x570) == manId)
            {
                using Offer = void(__fastcall*)(uint8_t* window, void*, uint32_t id);
                fn<Offer>(0x6BEB90)(w, nullptr, forSale);
                LOG("Gear: horse: the stable man {:x}'s horse {:x} offered", manId, forSale);
                return true;
            }
        }
        const uint32_t horseId = *reinterpret_cast<const uint32_t*>(w + 0x154);
        const uint32_t price = *reinterpret_cast<const uint32_t*>(w + 0x15C);
        const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
        cObjectManager* objects = cObjectManager::instance();
        cCreature* horse = objects && horseId ? objects->creature(horseId) : nullptr;
        // The window showing the hero's own horse (A8, 2026-11-16: «horse a7 for sale against the hero's a7» at a
        // rune craftsman, after the horseshoe): not a stable's offer, so no try is spent on it; left to
        // closeStrayHorseWindow.
        if (horseId && horseId == *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570))
        {
            static DWORD s_ownToldAt = 0;
            if (tick - s_ownToldAt > 60000)
            {
                s_ownToldAt = tick;
                LOG("Gear: horse: the window shows the hero's own horse {:x}, not a stable's offer", horseId);
            }
            return false;
        }
        if (!horse)
        {
            if (tick - s_openAt < 3000)
            {
                return true;
            }
            const auto* d = reinterpret_cast<const uint32_t*>(w + 0x150);
            LOG("Gear: horse: window +0x150..+0x170: {:x} {:x} {:x} {:x} {:x} {:x} {:x} {:x} {:x}", d[0], d[1], d[2], d[3],
                d[4], d[5], d[6], d[7], d[8]);
            return close("no horse offered");
        }
        // Not one the hero cannot ride (the game's stable says «riding skill too low»; Manolito).
        if (!AutoAttack::canRide(hero, horse))
        {
            return close("riding skill too low for this horse");
        }
        // The hero's own horse kept unless this one is clearly better (the player, 2026-11-10: «cada caballo tiene
        // sus estadísticas… que el agente hiciera comparaciones antes de cambiar de caballo»): two levels or more.
        const uint32_t ownId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570);
        if (const cCreature* own = ownId && objects ? objects->creature(ownId) : nullptr)
        {
            const int ownWorth = Gear::horseWorth(own), newWorth = Gear::horseWorth(horse);
            LOG("Gear: horse {:x} for sale (worth {}) against the hero's {:x} (worth {})", horseId, newWorth, ownId, ownWorth);
            if (newWorth < ownWorth + 2000)
            {
                return close("not clearly better than the hero's own");
            }
        }
        // At most half the gold (potions come first).
        if (!price || price > 100000 || price * 2 > gold)
        {
            return close(price ? "the horse costs more than half the gold: not now" : "no price");
        }
        fn<BindHorse>(kBindHorse)(hero, nullptr, horseId, 1);
        fn<HorseSettle>(kHorseSettle)(horse, nullptr, 0, 1);
        fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, -static_cast<int>(price));
        const uint32_t own = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570);
        LOG("Gear: horse {:x} bought for {} gold (the hero's horse now {:x})", horseId, price, own);
        noteTrade(true, 0, price, "horse");
        return close("bought");
    }

    // The horse's armour (category 0x1D): the agent carried one and never put it on (the player, 2026-11-12: «con la
    // armadura de caballo en el inventario parece negarse a equiparla»). Manolito, the backpack's use on it
    // (0x6C0D92..0x6C0EA8, deduced): canUse on the horse, unequip its slot 0, the new one out of the backpack first,
    // the old one into the backpack, equip last, then the hero's stats recalculated. On the game's thread, under the
    // model lock (it changes the horse's model).
    constexpr uintptr_t kCategoryOf = 0x426220, kUnequip = 0x556A30, kRecalcStats = 0x5796A0;
    constexpr uint8_t kHorseArmour = 0x1D;
    using CategoryOf = uint8_t(__fastcall*)(void* typeMgr, void*, uint32_t type);
    using Unequip = uint32_t(__fastcall*)(cCreature* c, void*, int slot, int net);
    using RecalcStats = void(__fastcall*)(void* stats, void*, int a, int b);
    std::unordered_map<uint32_t, DWORD> g_horseArmourTried;

    // The armour of a horse armour: physical, fire, magic and poison (info +0x32, s16 x 4, what the tooltip reads).
    int horseArmourWorth(uint32_t id)
    {
        cObjectManager* objects = cObjectManager::instance();
        cObject* item = objects && id ? objects->object(id) : nullptr;
        const uint8_t* info = item && g_getInfo ? fn<GetInfo>(g_getInfo)(item, nullptr, -1) : nullptr;
        if (!info)
        {
            return 0;
        }
        int sum = 0;
        for (int i = 0; i < 4; ++i)
        {
            sum += std::max<int>(0, *reinterpret_cast<const int16_t*>(info + 0x32 + 2 * i));
        }
        return sum;
    }

    bool equipHorseArmour(cCreature* hero, uint8_t* pack)
    {
        void* types = typeMgr();
        cObjectManager* objects = cObjectManager::instance();
        const uint32_t horseId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570);
        cCreature* horse = objects && horseId ? objects->creature(horseId) : nullptr;
        if (!types || !horse || horse->health <= 0 || !g_canUse || !g_getEquipped || !g_equip)
        {
            return false;
        }
        const uint32_t current = fn<GetEquipped>(g_getEquipped)(horse, nullptr, 0);
        const int currentWorth = current ? horseArmourWorth(current) : -1;
        const DWORD now = GetTickCount();
        uint32_t best = 0;
        int bestWorth = currentWorth, bestCell = -1;
        eachItem(pack, [&](uint32_t id, int cell, int, int) {
            const uint32_t type = typeOf(id);
            if (!type || fn<CategoryOf>(kCategoryOf)(types, nullptr, type) != kHorseArmour)
            {
                return;
            }
            if (const auto it = g_horseArmourTried.find(id); it != g_horseArmourTried.end() && now - it->second < 600000)
            {
                return;     // refused lately (a requirement): again in 10 min
            }
            const int w = horseArmourWorth(id);
            if (w > bestWorth)
            {
                best = id, bestWorth = w, bestCell = cell;
            }
        });
        if (!best)
        {
            return false;
        }
        if (!fn<CanUse>(g_canUse)(horse, nullptr, best, 0))
        {
            g_horseArmourTried[best] = now;
            LOG("Gear: horse armour {:x} refused by the horse (a requirement)", best);
            return false;
        }
        int ow = 0, oh = 0, nw = 0, nh = 0;
        if ((current && !sizeOf(current, ow, oh)) || !sizeOf(best, nw, nh))
        {
            return false;
        }
        const GrannyAsync::ModelLock lock;
        fn<RemoveItem>(g_removeItem)(pack, nullptr, best, 1);
        if (current)
        {
            uint16_t free = 0;
            if (!fn<FindFree>(g_findFree)(pack, nullptr, ow, oh, &free, 0))
            {
                fn<PutItem>(g_putItem)(pack, nullptr, bestCell, best, nw, nh, 1);    // no room for the old one: as it was
                g_horseArmourTried[best] = now;
                LOG("Gear: horse armour {:x}: no room in the backpack for the old one", best);
                return false;
            }
            const uint32_t old = fn<Unequip>(kUnequip)(horse, nullptr, 0, 1);
            if (old)
            {
                fn<PutItem>(g_putItem)(pack, nullptr, free, old, ow, oh, 1);
            }
        }
        fn<Equip>(g_equip)(horse, nullptr, 0, best, 1);
        if (fn<GetEquipped>(g_getEquipped)(horse, nullptr, 0) != best)
        {
            // Not taken (the code reviewer): back into the backpack, never lost.
            uint16_t back = 0;
            if (fn<FindFree>(g_findFree)(pack, nullptr, nw, nh, &back, 0))
            {
                fn<PutItem>(g_putItem)(pack, nullptr, back, best, nw, nh, 1);
            }
            g_horseArmourTried[best] = now;
            LOG("Gear: horse armour {:x} not taken by the horse: back to the backpack", best);
            return false;
        }
        fn<RecalcStats>(kRecalcStats)(reinterpret_cast<uint8_t*>(hero) + 0x3A8, nullptr, 0, 1);
        LOG("Gear: horse armour {:x} (armour {}) put on the horse{}", best, bestWorth,
            current ? std::format(", the old one ({}) to the backpack", currentWorth) : std::string());
        return true;
    }

    std::atomic<bool> g_slotsDue{false};    // work() found nothing else to do: the slots, on the game's thread

    // ---- The storage chest by zone (the player, 2026-11-16, docs/AGENT_ADDRESSES.md block BH) ----
    constexpr int kStoreEntry = 0x11;   // the hero's storage, inventory entry 0x11 (every storage chest opens it)
    constexpr size_t kChestWindow = 0xC0, kChestOpenedBy = 0x154;
    using MoveItem = uint8_t(__fastcall*)(void* inv, void*, uint32_t from, uint32_t to, uint32_t id, uint32_t x);
    constexpr uintptr_t kMoveItem = 0x5DECC0;

    std::atomic<bool> g_wantStore{false}, g_wantTake{false};
    // The town stop before a change of region (the player, 2026-11-16: «la intención es que, antes de cambiar de zona,
    // se prepare antes de ir»): once for each region the next goal is in, the merchant first (what is of no use sold,
    // the healing potions bought up to the stock), then the storage chest (the pieces worth keeping in, the ones for
    // that region out), then off. One stop while the hero stays in the region he is in; given up after 15 min. No
    // repairing: none the mod knows of in the game (not checked against the exe).
    std::atomic<int> g_prepRegion{-1};
    std::atomic<bool> g_prepShop{false}, g_prepStore{false};
    std::atomic<DWORD> g_prepShopQuiet{0};    // no merchant in reach: looked for again after a minute
    DWORD g_prepAt = 0, g_prepOffAt = 0, g_tripDoneAt = 0;
    int g_prepHere = -1, g_prepDoneHere = -1;
    // The storage full at the last put (no piece kept from the merchant meanwhile; the reviewer, S2): 0 not.
    DWORD g_storageFullAt = 0;
    // This visit's moves: what went in does not come out, nor the other way (the reviewer, S1).
    std::unordered_set<uint32_t> g_visitIn, g_visitOut;
    std::atomic<DWORD> g_storageAt{0};          // when it was used, then when the work in it was done
    std::atomic<bool> g_storageOutWaiting{false};   // beaten or useless pieces in the storage, marked to be sold
    std::atomic<bool> g_storageCrowded{false};      // the storage at 70 % of its squares or more
    std::atomic<bool> g_sellTaken{false};           // pieces taken out of a crowded storage: the nearest merchant
    std::unordered_map<uint32_t, const char*> g_storageWhy;   // why each kept piece is (zone, future, set, surplus)
    // No resistance margin over the rarity: the owner, 2026-11-17 17:55, shown set 62 against yellow 98: «quiero que
    // continúe la rareza», «la prioridad es de la más rara». The rarer always wins; resistance and score only between
    // the same rarity (a margin, if ever asked again, goes here).
    constexpr float kResistOverRarity = 1e30f;
    std::atomic<bool> g_storageDone{false};     // the work done: closing
    std::atomic<bool> g_storageShown{false};    // the chest's window seen open this visit
    DWORD g_storageVisitAt = 0;                 // the last visit (none wanted again for 10 min but for a new piece)
    size_t g_storageKeptBefore = 0;
    int g_storageCloseTries = 0;

    // The first body slot a piece fits (its kind: two of each kind and element kept), -1 none.
    int bodySlotOf(uint32_t id)
    {
        void* types = typeMgr();
        const uint32_t type = typeOf(id);
        for (int slot = 0; types && type && slot < kSlots; ++slot)
        {
            if (slot != 13 && fn<SlotAccepts>(g_slotAccepts)(types, nullptr, slot, type))
            {
                return slot;
            }
        }
        return -1;
    }

    // The pieces in the storage beaten by a better one of the same body slot and purpose (the owner, 2026-11-17 17:10:
    // «saber hacer upgrade en lo que tiene en el almacén: comparar con el objeto del mismo estilo y escoger el
    // mejor»): taken out at the next visit and sold at the next merchant, never dropped.
    struct Beaten
    {
        uint32_t by = 0;
        int slot = 0, element = 0;
        float from = 0.0f, to = 0.0f;
        const char* why = "beaten";
    };
    std::unordered_map<uint32_t, Beaten> g_storageOut;
    constexpr const char* kElementName[4] = {"physical", "fire", "magic", "poison"};

    // The pieces worth keeping for other zones: no weapon (the slots keep those), for this class, not better than what
    // the hero wears for everywhere (that one is put on instead), with a resistance to fire, magic or poison of 5 or
    // more and above what the hero wears in that slot; the best of each body slot and element (one: 2026-11-17, was
    // two), in the backpack and the storage together, then the better score.
    std::unordered_set<uint32_t> storageKeep(cCreature* hero, uint8_t* pack, uint8_t* store)
    {
        struct Piece
        {
            uint32_t id;
            int key;
            float resist;
            float score;
            bool stored;
            int grade;
            bool exclusive;
        };
        std::vector<Piece> all;
        // Judged everywhere (the owner, 2026-11-17 17:51; A3: «storage holds 34: kept 0, to take out 0, else 34»: it was
        // judged only within 40 tiles of a chest, and the visit found the keep worked out away from it, empty). The
        // backpack's pieces are kept for it only with a chest near or a quarter of the backpack free, and the storage
        // under 70 % of its squares (the reviewer, S2: else sold as before).
        const bool chestNear = AutoAttack::storageNear();
        int packCells = 0, boxCells = 0;
        const int packFree = freeCellsOf(pack, &packCells);
        const int boxFree = freeCellsOf(store, &boxCells);
        const bool roomy = !boxCells || (boxCells - boxFree) * 10 < boxCells * 7;
        // Full lately: the storage's own pieces still judged (the beaten and useless ones out, the owner, 2026-11-17:
        // «veo que el almacén lo tienen lleno»), none of the backpack's kept for it.
        const bool full = g_storageFullAt && GetTickCount() - g_storageFullAt < 1800000;
        const auto consider = [&](uint32_t id, bool stored) {
            if ((flagsOf(id) & kQuestItem) || worth(id).weapon || !fn<CanUse>(g_canUse)(hero, nullptr, id, 1))
            {
                return;
            }
            // Not one the hero will never wear (the player, 2026-11-16): wearable now, or its level near his.
            if (!fn<CanUse>(g_canUse)(hero, nullptr, id, 0) &&
                (levelOf(id) < 0 || levelOf(id) > heroLevelOf(hero) + kFutureLevels))
            {
                return;
            }
            const int slot = bodySlotOf(id);
            if (slot < 0)
            {
                return;
            }
            // Better than what is worn, for where the hero is going too: put on (or taken out), not kept (the same
            // judgement as the taking out: nothing in and out again; the reviewer, S1).
            if (bestSlot(hero, id, 0.05f) >= 0)
            {
                return;
            }
            float r[4];
            resistOf(hero, id, r);
            int e = 1;
            for (int k = 2; k < 4; ++k)
            {
                e = r[k] > r[e] ? k : e;
            }
            // What the hero wears there already resists as much: nothing to keep it for
            if (const uint32_t worn = fn<GetEquipped>(g_getEquipped)(hero, nullptr, slot); worn && worn != id)
            {
                float wr[4];
                resistOf(hero, worn, wr);
                if (wr[e] >= r[e])
                {
                    if (stored)
                    {
                        g_storageOut[id] = {worn, slot, e, r[e], wr[e]};
                    }
                    return;
                }
            }
            if (r[e] >= 5.0f)
            {
                all.push_back({id, slot * 4 + e, r[e], worth(id).score, stored, worth(id).grade, worth(id).exclusive});
            }
        };
        g_storageOut.clear();
        g_storageWhy.clear();
        eachItem(pack, [&](uint32_t id, int, int, int) { consider(id, false); });
        if (store)
        {
            eachItem(store, [&](uint32_t id, int, int, int) { consider(id, true); });
        }
        // The one kept for each slot and purpose (the owner, 2026-11-17 17:51: A3 «1840 (slot 1, magic 54) taken out:
        // f41 is better (36)»): for the same purpose the resistance rules, the rarity only between near ones: one
        // resisting kResistOverRarity times the other's (50 % more) wins whatever its rarity; else the rarer, then the
        // higher resistance, then the score. Whatever the grid's order: the candidates are the ones the top resistance
        // does not beat by more than that, and the rarer of them is kept.
        std::stable_sort(all.begin(), all.end(), [](const Piece& a, const Piece& b) { return a.key < b.key; });
        std::vector<size_t> winOf(all.size());
        for (size_t first = 0; first < all.size();)
        {
            size_t end = first;
            float top = 0.0f;
            for (; end < all.size() && all[end].key == all[first].key; ++end)
            {
                top = std::max(top, all[end].resist);
            }
            size_t win = end;
            for (size_t i = first; i < end; ++i)
            {
                if (top > all[i].resist * kResistOverRarity)
                {
                    continue;   // beaten by over 50 % of resistance: whatever its rarity
                }
                const Piece& c = all[i];
                if (win == end || (c.exclusive != all[win].exclusive ? c.exclusive
                                   : c.grade != all[win].grade         ? c.grade > all[win].grade
                                   : c.resist != all[win].resist       ? c.resist > all[win].resist
                                                                       : c.score > all[win].score))
                {
                    win = i;
                }
            }
            for (size_t i = first; i < end; ++i)
            {
                winOf[i] = win;
            }
            first = end;
        }
        std::unordered_set<uint32_t> keep;
        static std::unordered_set<uint64_t> s_told;
        for (size_t i = 0; i < all.size(); ++i)
        {
            if (winOf[i] == i)
            {
                keep.insert(all[i].id);
                g_storageWhy[all[i].id] = "zone";
                continue;
            }
            // Beaten by the one kept of its slot and purpose: out of the storage if there, sold if in the backpack
            const Piece& win = all[winOf[i]];
            if (all[i].stored)
            {
                g_storageOut[all[i].id] = {win.id, all[i].key / 4, all[i].key % 4, all[i].resist, win.resist};
            }
            const uint64_t pair = (static_cast<uint64_t>(win.id) << 32) | all[i].id;
            if (all[i].stored && s_told.insert(pair).second)
            {
                LOG("Gear: storage: {:x} (slot {}, {} {:.0f}, {}) replaces {:x} (resistance {:.0f} -> {:.0f}, {} -> {}, "
                    "score {:.0f} -> {:.0f}): the old one out and sold",
                    win.id, win.key / 4, kElementName[win.key % 4], win.resist, gradeName(win.grade), all[i].id,
                    all[i].resist, win.resist, gradeName(all[i].grade), gradeName(win.grade), all[i].score, win.score);
            }
        }
        // And what else is worth keeping, in the storage and not the backpack (the player, 2026-11-16: «si guarda
        // armaduras, pues que lo haga en el almacén [...] apenas lo que vale la pena guardar»): the future upgrade
        // of each body slot (near the hero's level), and the pieces of a set he wears not put on. Never a weapon.
        for (const uint32_t id : futureKeep(hero, pack, store))
        {
            keep.insert(id);
        }
        const std::unordered_map<int, int> worn = setsWorn(hero);
        (void)worn;
        for (const uint32_t id : futureKeep(hero, pack, store))
        {
            g_storageWhy.try_emplace(id, "future");
        }
        // One of each set piece not worn (setKeep: copies out), whatever its level: the sale keeps the same ones.
        for (const uint32_t id : setKeep(hero, pack, store))
        {
            if (bestSlot(hero, id, 0.05f) < 0)
            {
                keep.insert(id);
                g_storageWhy.try_emplace(id, "set");
            }
        }
        // And what the backpack holds over its use (the owner, 2026-11-17 17:51: «que guarde también lo bueno que no va
        // puesto [...] pociones y gemas sobrantes»): the healing potions past twice the stock (or the count wanted),
        // the other potions past twice the guide's, the gems past the smith's 4 (none while gems go to a smith); the
        // stored ones stay in (storageStep takes them out again when the backpack runs short).
        {
            int gems = 0, healing = 0, extra[std::size(kExtraPotions)] = {};
            const int healingKept = std::max(2 * Mind::now().potionStock, wantHealing());
            const bool gemsFree = !g_socketBase.load();
            eachItem(pack, [&](uint32_t id, int, int, int) {
                if (flagsOf(id) & kQuestItem)
                {
                    return;
                }
                const uint32_t type = typeOf(id);
                if (healingType(type))
                {
                    if (++healing > healingKept)
                    {
                        keep.insert(id);
                    }
                }
                else if (const int k = extraKind(type); k >= 0)
                {
                    if (++extra[k] > 2 * kExtraPotions[k].want)
                    {
                        keep.insert(id);
                    }
                }
                else if (gemsFree && bodySlotOf(id) < 0 && socketable(id) && ++gems > kGemsKept)
                {
                    keep.insert(id);
                }
            });
            if (store)
            {
                eachItem(store, [&](uint32_t id, int, int, int) {
                    const uint32_t type = typeOf(id);
                    if (!(flagsOf(id) & kQuestItem) &&
                        (healingType(type) || extraKind(type) >= 0 || (bodySlotOf(id) < 0 && socketable(id))))
                    {
                        keep.insert(id);
                        g_storageWhy.try_emplace(id, "surplus");
                    }
                });
            }
        }
        // Every other piece in the storage is of no use now: another class's, worse than worn everywhere, too low a
        // resistance or level, no zone's piece nor a future upgrade nor a set's: out and sold. Never a weapon (none is
        // put in), a rune or a quest item.
        std::unordered_set<uint32_t> stored;
        if (store)
        {
            cObjectManager* objects = cObjectManager::instance();
            eachItem(store, [&](uint32_t id, int, int, int) {
                stored.insert(id);
                const auto* o = reinterpret_cast<const uint8_t*>(objects ? objects->object(id) : nullptr);
                if (keep.count(id) || g_storageOut.count(id) || (flagsOf(id) & kQuestItem) || worth(id).weapon ||
                    (o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable))
                {
                    return;
                }
                Beaten b;
                b.slot = bodySlotOf(id);
                b.why = !fn<CanUse>(g_canUse)(hero, nullptr, id, 1) ? "another class's"
                        : b.slot < 0                                 ? "no body slot"
                                                                     : "of no use for any zone now";
                g_storageOut[id] = b;
            });
        }
        std::erase_if(g_storageOut, [&](const auto& e) { return keep.count(e.first) != 0; });
        if (full || !roomy || (!chestNear && packFree * 4 < packCells))
        {
            std::erase_if(keep, [&](uint32_t id) { return !stored.count(id); });
        }
        return keep;
    }

    // Where the hero is going, its region's elements as the equipping's weight, once the same a minute.
    void zoneLook()
    {
        static int s_region = -1;
        static DWORD s_since = 0;
        const int region = AutoAttack::destinationRegion();
        const DWORD now = GetTickCount();
        if (region != s_region)
        {
            s_region = region;
            s_since = now;
            return;
        }
        if (region == g_zoneRegion.load() || now - s_since < 60000)
        {
            return;
        }
        const bool known = region >= 0 && region < static_cast<int>(std::size(kRegionDamage));
        for (int k = 0; k < 4; ++k)
        {
            g_zoneShare[k] = known ? kRegionDamage[region][k] : 0;
        }
        g_zoneRegion = known ? region : -1;
        if (known)
        {
            LOG("Gear: going to region {}: its creatures' damage {}% physical, {}% fire, {}% magic, {}% poison (the "
                "script's table, BH 5; CombatLearn by region not yet): the equipping weighs those resistances",
                region, kRegionDamage[region][0], kRegionDamage[region][1], kRegionDamage[region][2],
                kRegionDamage[region][3]);
        }
    }

    // The storage's window open on the chest the agent used, the chest itself a storage chest beside the hero (the
    // game checks no distance: the agent does). Null otherwise: a window the player opened is never touched.
    uint8_t* storageWindow(const cCreature* hero)
    {
        const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
        uint8_t* w = ui ? *reinterpret_cast<uint8_t* const*>(ui + kChestWindow) : nullptr;
        if (!w || IsBadReadPtr(w, 0x15C) || !(*reinterpret_cast<const uint32_t*>(w + 0x10) & 1))
        {
            return nullptr;
        }
        const uint32_t chest = *reinterpret_cast<const uint32_t*>(w + kChestOpenedBy);
        cObjectManager* objects = cObjectManager::instance();
        cObject* o = objects && chest ? objects->object(chest) : nullptr;
        if (!o || chest != g_storageId.load() ||
            *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(o) + 0x10) != 0x1450 ||
            std::hypot(static_cast<double>(o->x - hero->x), static_cast<double>(o->y - hero->y)) > 5.0 * 53.66563)
        {
            return nullptr;
        }
        return w;
    }

    // The storage visit, a piece a pass (on the game's thread, as Gear's work): the kept pieces in, then the one
    // better for where the hero goes out (the equipping puts it on), then the window closed as a player does, by
    // closing the inventory (never the chest window's own onShow(0): by the code it opens again, BH 9).
    bool storageStep(cCreature* hero, uint8_t* pack)
    {
        const DWORD now = GetTickCount();
        static DWORD s_lookAt = 0;
        uint8_t* store = entryOf(kStoreEntry);
        // Worked out anew as a visit begins (not the one of 10 s before, away from the chest)
        static DWORD s_visitLook = 0;
        if (g_storageId.load() && g_storageAt.load() != s_visitLook)
        {
            s_visitLook = g_storageAt.load();
            s_lookAt = 0;
        }
        if (!s_lookAt || now - s_lookAt > 10000)
        {
            s_lookAt = now | 1;
            zoneLook();
            g_storageKeep = storageKeep(hero, pack, store);
            bool put = false, take = false;
            eachItem(pack, [&](uint32_t id, int, int, int) { put = put || g_storageKeep.count(id); });
            if (store && g_zoneRegion.load() >= 0)
            {
                eachItem(store, [&](uint32_t id, int, int, int) {
                    take = take || (!worth(id).weapon && fn<CanUse>(g_canUse)(hero, nullptr, id, 0) &&
                                    bestSlot(hero, id, 0.05f) >= 0);
                });
            }
            // The potions and gems kept there, back when the backpack runs short
            if (store)
            {
                int gems = 0;
                eachItem(pack, [&](uint32_t id, int, int, int) { gems += bodySlotOf(id) < 0 && socketable(id) ? 1 : 0; });
                const bool fewHealing = countHealing(pack) < wantHealing(), fewGems = gems < kGemsKept && !g_socketBase.load();
                int extra[std::size(kExtraPotions)] = {};
                eachItem(pack, [&](uint32_t id, int, int, int) {
                    if (const int k = extraKind(typeOf(id)); k >= 0)
                    {
                        ++extra[k];
                    }
                });
                eachItem(store, [&](uint32_t id, int, int, int) {
                    const int k = extraKind(typeOf(id));
                    take = take || (fewHealing && healingType(typeOf(id))) ||
                           (fewGems && bodySlotOf(id) < 0 && socketable(id)) || (k >= 0 && extra[k] < kExtraPotions[k].want);
                });
            }
            // The beaten ones in the storage: a visit to take them out only with the merchant next (the town stop's,
            // not a full backpack's: that one first), else they wait there marked (the owner, 2026-11-17 17:51)
            bool waiting = false;
            if (store)
            {
                eachItem(store, [&](uint32_t id, int, int, int) { waiting = waiting || g_storageOut.count(id); });
            }
            g_storageOutWaiting = waiting;
            {
                int cells = 0;
                const int freeBox = freeCellsOf(store, &cells);
                g_storageCrowded = cells && (cells - freeBox) * 10 >= cells * 7;
            }
            // With the storage crowded (70 % or more) they go without a town stop: the nearest merchant after (the
            // owner, 2026-11-17 19:03, A1: «storage holds 39 (185 squares of 200) ... to take out 10»).
            put = put || (waiting && (Gear::prepShopOnly() || (g_storageCrowded.load() && !g_full && !g_nearFull)));
            const bool fresh = g_storageKeep.size() > g_storageKeptBefore;
            const bool prep = g_prepStore.load();    // the town stop: the chest now, whatever the last visit
            g_wantStore = put && (prep || !g_storageVisitAt || now - g_storageVisitAt > 600000 || fresh);
            g_wantTake = take && (prep || !g_storageVisitAt || now - g_storageVisitAt > 600000);
            // Nothing for the chest (once the equipping knows the region: zoneLook waits a minute on it).
            if (prep && !put && !take && !g_storageId.load() &&
                (g_zoneRegion.load() == g_prepRegion.load() || now - g_prepAt > 90000))
            {
                g_prepStore = false;
                LOG("Gear: town stop for region {}: nothing to put in the storage chest or take out", g_prepRegion.load());
            }
        }
        const uint32_t used = g_storageId.load();
        if (!used)
        {
            return false;
        }
        uint8_t* w = storageWindow(hero);
        if (!w)
        {
            // Not open (yet): given up after 20 s; once closed, the visit is over.
            if (g_storageDone.load() || now - g_storageAt.load() > 20000)
            {
                cObjectManager* objects = cObjectManager::instance();
                cObject* chest = objects ? objects->object(used) : nullptr;
                const bool marked = chest && (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(chest) + 0x14) & 0x4000);
                LOG("Gear: storage visit over ({}){}", g_storageDone.load() ? "closed"
                                                       : g_storageShown.load() ? "its window closed before the work was done"
                                                                               : "its window never opened",
                    marked ? "; the chest still marked in use (0x4000)" : "");
                g_storageId = 0;
                g_storageDone = false;
                g_storageShown = false;
                g_storageVisitAt = now;
                g_wantStore = false;
                g_wantTake = false;
                g_storageKeptBefore = g_storageKeep.size();
                AgentSave::visitDone("the storage chest's visit");
                if (g_prepStore.exchange(false))
                {
                    LOG("Gear: town stop for region {}: the storage chest done", g_prepRegion.load());
                }
            }
            return false;
        }
        g_storageShown = true;
        cObjectManager* objects = cObjectManager::instance();
        void* inv = inventory();
        const uint32_t heroIdx = hero->id & 0xFFFF;
        if (!g_storageDone.load())
        {
            if (!Act::allowed(Act::Kind::Storage, "keep or take pieces for a zone in the storage chest"))
            {
                g_storageDone = true;
                g_storageAt = now;
                return false;
            }
            // One beaten piece out (a better one of its slot and purpose kept, or worn): to the backpack, sold at the
            // next merchant (not kept any more). Not a weapon (none is stored), a rune nor a quest item.
            // Only what fits leaving a quarter of the backpack free, and only with the merchant the next stop (the owner,
            // 2026-11-17 17:51: all of it out at once filled the backpack until a shop); else left there marked to sell.
            if (uint8_t* box = entryOf(kStoreEntry))
            {
                uint32_t beaten = 0;
                int marked = 0, packCells = 0;
                const int packFree = freeCellsOf(pack, &packCells);
                const bool crowded = g_storageCrowded.load();
                const bool shopNext = Gear::prepShopOnly() || crowded;
                eachItem(box, [&](uint32_t id, int, int bw, int bh) {
                    const auto o = reinterpret_cast<const uint8_t*>(objects ? objects->object(id) : nullptr);
                    if (g_storageOut.count(id) && !g_visitIn.count(id) && !g_visitOut.count(id) &&
                        !(flagsOf(id) & kQuestItem) && !worth(id).weapon &&
                        !(o && *reinterpret_cast<const uintptr_t*>(o) == kRuneVtable))
                    {
                        if (!beaten && shopNext && packCells && (packFree - bw * bh) * 4 >= packCells)
                        {
                            beaten = id;
                        }
                        else
                        {
                            ++marked;
                        }
                    }
                });
                static DWORD s_markedVisit = 0;
                if (!beaten && marked && s_markedVisit != g_storageVisitAt)
                {
                    s_markedVisit = g_storageVisitAt;
                    LOG("Gear: storage: {} pieces marked to sell, left in the storage ({}; backpack {} of {} squares free)",
                        marked, shopNext ? "no room for them keeping a quarter of the backpack free" : "no merchant next",
                        packFree, packCells);
                }
                if (beaten)
                {
                    const Beaten b = g_storageOut[beaten];
                    const bool moved =
                        reinterpret_cast<MoveItem>(kMoveItem)(inv, nullptr, kStoreEntry, heroIdx, beaten, heroIdx) != 0;
                    g_visitOut.insert(beaten);
                    if (b.by)
                    {
                        LOG("Gear: storage: {:x} (type {:x}, slot {}, {} {:.0f}) {}: {:x} is better ({:.0f})", beaten,
                            typeOf(beaten), b.slot, kElementName[b.element], b.from,
                            moved ? "taken out, to be sold" : "not taken out: no room in the backpack", b.by, b.to);
                    }
                    else
                    {
                        LOG("Gear: storage: {:x} (type {:x}, slot {}) {}: {}", beaten, typeOf(beaten), b.slot,
                            moved ? "taken out, to be sold" : "not taken out: no room in the backpack", b.why);
                    }
                    if (moved)
                    {
                        g_storageOut.erase(beaten);
                        g_storageFullAt = 0;
                        if (crowded && !Gear::prepShopOnly() && !g_sellTaken.exchange(true))
                        {
                            LOG("Gear: storage crowded: pieces taken out to be sold at the nearest merchant");
                        }
                        return true;
                    }
                }
            }
            // One kept piece in, with the storage under 70 % of its squares (room left for what comes: the owner,
            // 2026-11-17).
            uint32_t in = 0;
            int boxCells = 0, boxUsed = 0;
            if (uint8_t* box = entryOf(kStoreEntry))
            {
                boxCells = *reinterpret_cast<uint16_t*>(box + 0x115C) * *reinterpret_cast<uint16_t*>(box + 0x115E);
                eachItem(box, [&](uint32_t, int, int iw, int ih) { boxUsed += iw * ih; });
            }
            const bool roomy = !boxCells || boxUsed * 10 < boxCells * 7;
            eachItem(pack, [&](uint32_t id, int, int, int) {
                in = roomy && !in && g_storageKeep.count(id) && !g_visitOut.count(id) && !g_visitIn.count(id) ? id : in;
            });
            static DWORD s_capTold = 0;
            if (!roomy && (!s_capTold || now - s_capTold > 1800000))
            {
                s_capTold = now | 1;
                LOG("Gear: storage: {} of {} squares used (70 % or more): nothing more put in until room is made", boxUsed,
                    boxCells);
            }
            if (in)
            {
                float r[4];
                resistOf(hero, in, r);
                const bool moved = reinterpret_cast<MoveItem>(kMoveItem)(inv, nullptr, heroIdx, kStoreEntry, in, heroIdx) != 0;
                g_visitIn.insert(in);
                if (!moved)
                {
                    g_storageFullAt = now | 1;      // no room: nothing kept from the merchant for half an hour
                }
                LOG("Gear: storage: {:x} (type {:x}, resistances {:.0f}/{:.0f}/{:.0f}/{:.0f}) {}", in, typeOf(in), r[0],
                    r[1], r[2], r[3], moved ? "put in, kept for a zone" : "not put in: no room in the storage");
                if (moved)
                {
                    return true;
                }
            }
            // A healing potion back when the backpack holds fewer than wanted, another potion under the guide's stock, a
            // gem when fewer than the smith's 4.
            if (uint8_t* box = entryOf(kStoreEntry))
            {
                int gems = 0;
                eachItem(pack, [&](uint32_t id, int, int, int) { gems += bodySlotOf(id) < 0 && socketable(id) ? 1 : 0; });
                const bool fewHealing = countHealing(pack) < wantHealing(), fewGems = gems < kGemsKept && !g_socketBase.load();
                int extra[std::size(kExtraPotions)] = {};
                eachItem(pack, [&](uint32_t id, int, int, int) {
                    if (const int k = extraKind(typeOf(id)); k >= 0)
                    {
                        ++extra[k];
                    }
                });
                uint32_t back = 0;
                eachItem(box, [&](uint32_t id, int, int, int) {
                    const int k = extraKind(typeOf(id));
                    if (!back && !g_visitIn.count(id) && !g_visitOut.count(id) &&
                        ((fewHealing && healingType(typeOf(id))) || (fewGems && bodySlotOf(id) < 0 && socketable(id)) ||
                         (k >= 0 && extra[k] < kExtraPotions[k].want)))
                    {
                        back = id;
                    }
                });
                if (back)
                {
                    const bool moved = reinterpret_cast<MoveItem>(kMoveItem)(inv, nullptr, kStoreEntry, heroIdx, back, heroIdx) != 0;
                    g_visitOut.insert(back);
                    LOG("Gear: storage: {:x} (type {:x}) {}", back, typeOf(back),
                        moved ? "taken out: the backpack short of it" : "not taken out: no room in the backpack");
                    if (moved)
                    {
                        g_storageFullAt = 0;
                        return true;
                    }
                }
            }
            // One piece out, better for where the hero is going (the equipping puts it on after).
            uint8_t* store = entryOf(kStoreEntry);
            uint32_t out = 0;
            if (store && g_zoneRegion.load() >= 0)
            {
                eachItem(store, [&](uint32_t id, int, int, int) {
                    out = !out && !g_visitIn.count(id) && !g_visitOut.count(id) &&
                                  !worth(id).weapon && fn<CanUse>(g_canUse)(hero, nullptr, id, 0) &&
                                  bestSlot(hero, id, 0.05f) >= 0
                              ? id : out;
                });
            }
            if (out)
            {
                // The fourth argument is not read by moveItem (BH 9): the hero's index both ways (the reviewer, S4).
                const bool moved = reinterpret_cast<MoveItem>(kMoveItem)(inv, nullptr, kStoreEntry, heroIdx, out, heroIdx) != 0;
                g_visitOut.insert(out);
                LOG("Gear: storage: {:x} (type {:x}) {} for region {}", out, typeOf(out),
                    moved ? "taken out, to wear" : "not taken out: no room in the backpack", g_zoneRegion.load());
                if (moved)
                {
                    g_noPutOn.erase(out);
                    g_storageFullAt = 0;    // a place freed
                    return true;
                }
            }
            // Put in order as a player does it (the owner, 2026-11-17: «tienen que saber organizar el almacén»; the chest
            // has no sort button, Manolito block BJ: autoSortItems 0x5DB6B0 is the backpack's and the shop's only):
            // pick a piece up and drop it at the first free place by columns from the top left, when that is before
            // its own, until a 2x4 piece fits; 12 moves a visit at most, one a pass.
            static DWORD s_movesVisit = 0;
            static int s_moves = 0;
            if (s_movesVisit != g_storageVisitAt)
            {
                s_movesVisit = g_storageVisitAt;
                s_moves = 0;
            }
            uint16_t room = 0;
            if (store && s_moves < 12 && !fn<FindFree>(g_findFree)(store, nullptr, 2, 4, &room, 0) &&
                Act::allowed(Act::Kind::Storage, "put the storage in order (pick up and drop)"))
            {
                const int gw = *reinterpret_cast<uint16_t*>(store + 0x115C), gh = *reinterpret_cast<uint16_t*>(store + 0x115E);
                const auto order = [&](int cell) { return gw > 0 ? (cell % gw) * gh + cell / gw : cell; };   // by columns
                // The last pieces by columns first: the gaps go to the end
                struct Piece
                {
                    uint32_t id;
                    int cell, w, h;
                };
                std::vector<Piece> pieces;
                eachItem(store, [&](uint32_t id, int cell, int w, int h) { pieces.push_back({id, cell, w, h}); });
                std::sort(pieces.begin(), pieces.end(),
                          [&](const Piece& a, const Piece& b) { return order(a.cell) > order(b.cell); });
                bool moved = false;
                for (size_t tries = 0; !moved && tries < pieces.size() && tries < 8; ++tries)
                {
                    const uint32_t pick = pieces[tries].id;
                    const int pickCell = pieces[tries].cell, pw = pieces[tries].w, ph = pieces[tries].h;
                    fn<RemoveItem>(g_removeItem)(store, nullptr, pick, 1);
                    uint16_t to = 0;
                    if (fn<FindFree>(g_findFree)(store, nullptr, pw, ph, &to, 0) && order(to) < order(pickCell))
                    {
                        moved = fn<PutItem>(g_putItem)(store, nullptr, to, pick, pw, ph, 1) != 0;
                    }
                    if (!moved)
                    {
                        fn<PutItem>(g_putItem)(store, nullptr, pickCell, pick, pw, ph, 1);   // back where it was
                        continue;
                    }
                    else
                    {
                        LOG("Gear: storage in order: {:x} ({}x{}) moved from square {} to {}", pick, pw, ph, pickCell, to);
                    }
                }
                ++s_moves;
                if (!moved)
                {
                    s_moves = 12;   // none of the last 8 has an earlier place: no more by this way this visit
                }
                if (moved)
                {
                    return true;
                }
            }
            // What is in it and why (the owner, 2026-11-17: «mide qué hay guardado»): by body slot and purpose.
            size_t inStore = 0;
            if (store)
            {
                std::unordered_map<std::string, int> byKind;
                int zone = 0, other = 0, outN = 0;
                eachItem(store, [&](uint32_t id, int, int, int) {
                    ++inStore;
                    float r[4];
                    resistOf(hero, id, r);
                    int e = 1;
                    for (int k = 2; k < 4; ++k)
                    {
                        e = r[k] > r[e] ? k : e;
                    }
                    const auto why = g_storageWhy.find(id);
                    const char* purpose = g_storageOut.count(id)       ? "out"
                                          : why != g_storageWhy.end() ? why->second
                                                                      : "else";
                    ++byKind[std::string(purpose) + " slot " + std::to_string(bodySlotOf(id)) +
                             (std::string(purpose) == "zone" ? std::string(" ") + kElementName[e] : "")];
                    ++(g_storageOut.count(id) ? outN : g_storageKeep.count(id) ? zone : other);
                });
                std::string list;
                for (const auto& [k, v] : byKind)
                {
                    list += (list.empty() ? "" : ", ") + k + " " + std::to_string(v);
                }
                LOG("Gear: storage holds {} ({} squares of {}): kept {}, to take out {}, else {}; by slot and purpose: {}",
                    inStore, boxUsed, boxCells, zone, outN, other, list);
            }
            LOG("Gear: storage: nothing more to put in or take out ({} pieces kept for zones, {} in the storage)",
                g_storageKeep.size(), inStore);
            g_storageDone = true;
            g_storageAt = now;
            g_storageCloseTries = 0;
            (void)objects;
            return true;
        }
        // Closing, as the player: the inventory closed (its onShow(0) tells the chest window to hide, BH 3).
        if (now - g_storageAt.load() < 700)
        {
            return false;
        }
        g_storageAt = now;
        cUI_Manager* ui = cUI_Manager::instance();
        cUI_Window2* inventoryWindow = ui ? ui->window(cUI_Manager::Window::inventory) : nullptr;
        if (!inventoryWindow || !Act::allowed(Act::Kind::Windows, "close the storage chest after the visit"))
        {
            return false;
        }
        using OnShow = void(__fastcall*)(void* window, void*, uint32_t show);
        if (++g_storageCloseTries <= 3)
        {
            const auto* vt = *reinterpret_cast<const uintptr_t* const*>(inventoryWindow);
            reinterpret_cast<OnShow>(vt[9])(inventoryWindow, nullptr, 0);
            LOG("Gear: storage: the inventory closed to close it (try {})", g_storageCloseTries);
        }
        else if (g_storageCloseTries == 4)
        {
            LOG("Gear: storage: still open after 3 closes of the inventory: left to the windows' watch");
        }
        return false;
    }

    // Sorting the backpack as the player does (the owner, 2026-11-16: «¿consigues hacer que el agente organice el
    // inventario?»): the inventory window's sort arrow, cInventoryEntry::autoSortItems 0x5DB6B0 thiscall(the hero's
    // entry, u16 mode) ret 4 (Manolito, block BJ: what cUI_Inventory3::receiveEvent calls on the arrow's click with
    // the window shown; it puts everything back as it was if something does not fit). Only with the inventory window
    // open: opened with the game's key (its own onShow(1) if the key does nothing, a copy without the focus), and
    // closed again if the agent opened it. After a merchant trip, or with the backpack in pieces (no room for a 2x4
    // piece with room enough for two); once in 10 minutes at most. Never the storage chest (no arrow there).
    std::atomic<bool> g_sortWanted{false};
    std::atomic<int> g_sortState{0};    // 0 idle, 1 opening, 2 sort, 3 closing
    std::atomic<DWORD> g_sortStateAt{0};
    DWORD g_sortLast = 0;
    bool g_sortOpened = false;
    int g_sortTries = 0;

    struct PackRoom
    {
        int freeCells = 0;
        bool fits2x4 = false;
    };

    PackRoom packRoom(uint8_t* pack)
    {
        PackRoom room;
        const int w = *reinterpret_cast<uint16_t*>(pack + 0x115C), h = *reinterpret_cast<uint16_t*>(pack + 0x115E);
        int used = 0;
        eachItem(pack, [&](uint32_t, int, int iw, int ih) { used += iw * ih; });
        room.freeCells = w * h - used;
        uint16_t cell = 0;
        room.fits2x4 = fn<FindFree>(g_findFree)(pack, nullptr, 2, 4, &cell, 0) != 0;
        return room;
    }

    bool sortStep(cCreature* hero, uint8_t* pack)
    {
        const DWORD now = GetTickCount();
        cUI_Manager* ui = cUI_Manager::instance();
        cUI_Window2* window = ui ? ui->window(cUI_Manager::Window::inventory) : nullptr;
        using OnShow = void(__fastcall*)(void* window, void*, uint32_t show);
        const int state = g_sortState.load();
        // A sort left half way (the chain on another branch, Act at No, the stop file) is dropped, never finished
        // later on a window the player opened (the reviewer, O1).
        if (!window || (state && now - g_sortStateAt.load() > 8000))
        {
            if (state)
            {
                LOG("Gear: sorting left half way (step {}): dropped", state);
            }
            g_sortState = 0;
            return false;
        }
        if (state == 0)
        {
            if (g_sortLast && now - g_sortLast < 600000)
            {
                return false;
            }
            const PackRoom room = packRoom(pack);
            const bool broken = !room.fits2x4 && room.freeCells >= 16;
            if (!g_sortWanted.load() && !broken)
            {
                return false;
            }
            if (!Act::allowed(Act::Kind::SortInventory, broken ? "sort the backpack: room enough but in pieces"
                                                                 : "sort the backpack after the merchant"))
            {
                return false;
            }
            g_sortWanted = false;
            g_sortLast = now;
            g_sortTries = 0;
            g_sortOpened = !window->visible();
            if (g_sortOpened)
            {
                LOG("Gear: sorting the backpack ({}): the inventory opened with its key",
                    broken ? "in pieces" : "after the merchant");
                Inject::key('I', true);
                Inject::key('I', false);
                g_sortState = 1;
                g_sortStateAt = now;
                return true;
            }
            g_sortState = 2;
            g_sortStateAt = now;
        }
        if (g_sortState.load() == 1)
        {
            if (!window->visible())
            {
                if (now - g_sortStateAt.load() > 1500 && ++g_sortTries == 1)
                {
                    // The key does nothing in a copy without the focus: the window's own show, as its close (vt 9).
                    const auto* vt = *reinterpret_cast<const uintptr_t* const*>(window);
                    reinterpret_cast<OnShow>(vt[9])(window, nullptr, 1);
                    LOG("Gear: sorting: the key did not open the inventory: its own show");
                }
                else if (now - g_sortStateAt.load() > 4000)
                {
                    LOG("Gear: sorting: the inventory would not open: left for 10 min");
                    g_sortState = 0;
                }
                return true;
            }
            g_sortState = 2;
        }
        if (g_sortState.load() == 2)
        {
            const PackRoom before = packRoom(pack);
            const uint16_t mode =
                static_cast<uint16_t>((*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(window) + 0x168) >> 4) & 1);
            using AutoSort = void(__fastcall*)(uint8_t* entry, void*, uint16_t mode);
            reinterpret_cast<AutoSort>(0x5DB6B0)(pack, nullptr, mode);
            const PackRoom after = packRoom(pack);
            LOG("Gear: backpack sorted with the inventory's arrow (mode {}: {}): free cells {} -> {}, a 2x4 piece fits {} -> {}",
                mode, mode ? "by rows" : "by columns", before.freeCells, after.freeCells, before.fits2x4 ? "yes" : "no",
                after.fits2x4 ? "yes" : "no");
            (void)hero;
            resetSlotRetries();     // the pack was ordered: a hole may be there now
            g_sortState = g_sortOpened ? 3 : 0;
            g_sortStateAt = now;
            g_sortTries = 0;
            return true;
        }
        // Closing what the agent opened, as the player: its key first (A4, 2026-11-16: three onShow(0) left it open),
        // then its onShow(0), checked each time; the windows' own close (0x7325C0) after three.
        if (!window->visible())
        {
            LOG("Gear: sorting: the inventory closed again (try {}: {})", g_sortTries,
                g_sortTries <= 1 ? "its key" : g_sortTries <= 3 ? "its onShow(0)" : "-");
            g_sortState = 0;
            return false;
        }
        if (now - g_sortStateAt.load() < 800)
        {
            return true;
        }
        g_sortStateAt = now;
        if (++g_sortTries == 1)
        {
            Inject::key('I', true);
            Inject::key('I', false);
        }
        else if (g_sortTries <= 3)
        {
            const auto* vt = *reinterpret_cast<const uintptr_t* const*>(window);
            reinterpret_cast<OnShow>(vt[9])(window, nullptr, 0);
        }
        else
        {
            using ClearFlags = void(__fastcall*)(void* window, void*, uint32_t bits);
            reinterpret_cast<ClearFlags>(0x7325C0)(window, nullptr, 1);
            LOG("Gear: sorting: the inventory still open after 3 closes: the windows' own close");
            g_sortState = 0;
        }
        return true;
    }

    void work(void*)
    {
        // Whatever way work() leaves (a return, an exception from a call into the game), the next one may start.
        struct Done
        {
            ~Done() { g_working = false; }
        } done;
        cObjectManager* objects = cObjectManager::instance();
        cCreature* hero = objects ? objects->hero() : nullptr;
        void* inv = inventory();
        uint8_t* pack = hero ? entryOf(static_cast<int>(hero->id)) : nullptr;
        if (hero && inv && pack && hero->health > 0)
        {
            closeLeftOpen(hero);
            noteHeld(hero, pack);
            notePackAges(hero, pack);
            // A laboratory copy's gold never runs out (Cheats: its own switch), by the game's own addGold.
            if (Cheats::on(Cheats::Id::GoldNoEnd))
            {
                const uint32_t have = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
                if (have < 500000)
                {
                    fn<AddGold>(g_addGold)(reinterpret_cast<uint8_t*>(hero) + kStats, nullptr, static_cast<int>(1000000 - have));
                    LOG("Gear: the laboratory's gold topped up ({} -> 1000000)", have);
                }
            }
            if (Act::may(Act::Kind::PickUp))
            {
                stashHeld(pack);
            }
            {
                // A combo wanted: none yet, 2 arts of one kind for it, gold for it and for potions, half an hour
                // since the last try.
                const uint8_t* st = reinterpret_cast<const uint8_t*>(hero) + kStats;
                uint32_t ids[4];
                uint16_t levels[4];
                const uint32_t gold = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold);
                const bool want = !g_comboPaid && comboCount(st) == 0 && comboArts(st, ids, levels) &&
                                  gold >= (g_wantCombo ? 2000u : 3000u) &&
                                  (!g_comboTriedAt || GetTickCount() - g_comboTriedAt > 1800000) &&
                                  Act::allowed(Act::Kind::Combos, "learn a combo at a combo master");
                if (want != g_wantCombo.exchange(want) && want)
                {
                    LOG("Gear: a combo to learn (none known, {} gold): off to a combo master", gold);
                }
                // A horse wanted: none yet, gold enough to spare half on it.
                // Never for the Dwarf: he does not ride (Builds.md; the player, 2026-11-10: no riding animation).
                // Builds.md §1.4: from level 4, with the potion stock full and two potions' gold left over the horse
                // (≈ 1318): before that the potions are worth more.
                const int heroLevel = *reinterpret_cast<const uint16_t*>(st + 0x56);
                const bool horse = HeroProfile::current().cls != HeroProfile::Class::Dwarf &&
                                   (heroLevel >= 4 || g_horseUpgrade) &&
                                   countHealing(pack) >= std::min(wantHealing(), Mind::now().potionStock) &&
                                   gold >= std::max(2000u, 1400u + 2 * g_potionPrice) &&
                                   (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570) == 0 ||
                                    g_horseUpgrade) &&
                                   (!g_horseTriedAt || GetTickCount() - g_horseTriedAt > 1800000) &&
                                   Act::allowed(Act::Kind::BuyHorse, "buy a horse at a stable");
                if (horse != g_wantHorse.exchange(horse) && horse)
                {
                    LOG("Gear: {} and {} gold: off to a stable", g_horseUpgrade ? "a better horse there" : "no horse", gold);
                }
                // Something to socket: a backpack item with a free socket and a gem for it, gold for the smith.
                static DWORD s_socketLookAt = 0;
                if (!smithWindow() && GetTickCount() - s_socketLookAt > 10000)
                {
                    s_socketLookAt = GetTickCount();
                    std::vector<uint32_t> gems;
                    const uint32_t base = socketPlan(hero, pack, gems);
                    const bool socket = base && gold >= 1500 &&
                                        (!g_socketTriedAt || GetTickCount() - g_socketTriedAt > 1800000) &&
                                        Act::allowed(Act::Kind::Smith, "socket an item at a smith");
                    g_socketBase = socket ? base : 0u;
                    if (socket != g_wantSocket.exchange(socket) && socket)
                    {
                        LOG("Gear: {:x} has {} free sockets and {} things fit them: off to a smith", base,
                            freeSockets(base), gems.size());
                    }
                }
            }
            dumpGear(hero, pack);
            if (g_canUse && !vampireShape(hero))
            {
                const int foreign = countForeignRunes(hero, pack);
                if (g_foreignRunes.exchange(foreign) != foreign && foreign)
                {
                    LOG("Gear: {} runes of other classes in the backpack (3 and 500 gold make one of the hero's own "
                        "at a combo master)", foreign);
                }
            }
            // The shop is the hero's while the game's inventory names its merchant and he stands within the 1500
            // units at which the game ends a trade (the hero's own trade fields of block AW did not read so live).
            const uint32_t merchantId = *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(inv) + kTrade);
            const cCreature* merchant = merchantId ? objects->creature(merchantId) : nullptr;
            const bool shop = merchant && std::hypot(static_cast<double>(merchant->x - hero->x),
                                                     static_cast<double>(merchant->y - hero->y)) <= 1500.0;
            const bool trip = shop && g_tripShop;
            bool acted = true;
            // Not in a fight (the analyst, 2026-11-12: A1 swapped runes at 09:45:09-12 while fighting 8 enemies and
            // crashed 1.7 s on, at an address in no module): the master's and the smith's work waits 15 s past the
            // last attack.
            const bool calm = !AutoAttack::foughtWithin(15000);
            forgetPickedQuestDrops(pack);
            // No master's or smith's window while a storage visit is on (A4, 2026-11-16: the master's window opened
            // 8 s after a piece came out of the chest, the chest's window half done).
            if (Act::may(Act::Kind::Storage) && storageStep(hero, pack))
            {
            }
            else if (!g_storageId.load() && buyHorse(hero))
            {
            }
            else if (calm && !g_storageId.load() && g_wantCombo && makeCombo(hero))
            {
            }
            else if (calm && !g_storageId.load() && g_wantSocket && socketAtSmith(hero, pack))
            {
            }
            else if (calm && !g_storageId.load() && g_settings.runes && g_canUse && Act::may(Act::Kind::Combos) && swapRunes(hero, pack))
            {
            }
            else if (shop && (g_settings.sell || trip) && sellOne(hero, pack))
            {
            }
            else if (shop && (g_settings.buy || trip) && buyPotion(hero, pack))
            {
            }
            else if (shop && (g_settings.buy || trip) && buyOne(hero, pack))
            {
            }
            else if (shop && (g_settings.buy || trip) && buyExtraPotion(hero, pack))
            {
            }
            else if (g_calm && !shop && !g_storageId.load() && g_roomFor.load() && dropForRoom(hero, pack))
            {
            }
            else if ((g_calm || shop) && (g_settings.equip || trip) && equipOne(hero, pack))
            {
            }
            else if (g_calm && !shop && g_settings.runes && g_useItem && readRune(hero, pack))
            {
            }
            else if (g_calm && !shop && g_settings.scrolls && g_useItem && readScroll(hero, pack))
            {
            }
            else if (!Act::may(Act::Kind::SortInventory) && (g_sortState = 0, false))
            {
            }
            else if ((g_sortState.load() || (g_calm && !shop && !g_storageId.load())) &&
                     Act::may(Act::Kind::SortInventory) && sortStep(hero, pack))
            {
            }
            else
            {
                acted = false;
                // The weapon slots are filled on the game's own thread instead (Gear::onFrame): setSlotHand loads the
                // weapon's model and textures where it is called (Manolito, block Z), and from this window thread it
                // raced the drawing thread over the model cache (A2, 2026-11-11: four crashes in sprintf("%s.TGA")).
                g_slotsDue = g_calm && !shop && g_settings.weaponSlots;
            }
            g_full = packFull(pack);
            {
                int packCells = 0;
                g_packFreeCells = freeCellsOf(pack, &packCells);
            }
            g_nearFull = packNearlyFull(pack);
            g_healing = countHealing(pack);
            g_idleWorks = acted ? 0 : g_idleWorks + 1;
            if (trip && g_idleWorks >= 2)
            {
                LOG("Gear: merchant trip done (backpack {}); kept {}: {} upgrades now, {} future (best per slot), {} "
                    "sets, {} storage", g_full ? "still full: nothing more to sell" : "has room",
                    g_keptNow + g_keptFuture + g_sellWhy[7] + g_sellWhy[12], g_keptNow, g_keptFuture, g_sellWhy[7],
                    g_sellWhy[12]);
                if (g_full)
                {
                    LOG("Gear: not sold, of {} things: quest {}, taken off {}, for the smith {}, runes {}, upgrades {}, healing "
                        "potions {}, usable not worn {}, set pieces {}, no tab {}, bought lately {}, not allowed {}, the "
                        "merchant's tab full {}",
                        g_sellSeen, g_sellWhy[0], g_sellWhy[1], g_sellWhy[2], g_sellWhy[3], g_sellWhy[4], g_sellWhy[5],
                        g_sellWhy[6], g_sellWhy[7], g_sellWhy[8], g_sellWhy[9], g_sellWhy[10], g_sellWhy[11]);
                }
                g_tripDone = true;
                resetSlotRetries();     // sold: the pack has room, the slots try again
                g_sortWanted = true;
                g_tripDoneAt = GetTickCount();
                g_sellTaken = false;
                AgentSave::visitDone("a merchant's visit");
                if (g_prepShop.exchange(false))
                {
                    LOG("Gear: town stop for region {}: the merchant done", g_prepRegion.load());
                }
                // Still full: this merchant does not deal in what the hero carries (a weapon shop and a backpack of
                // armour; the player, 2026-11-14: «tienen acúmulo de mierda»). Told to the agent, who leaves this
                // merchant for half an hour and goes to another at once; before, no trip at all for 10 minutes.
                if (g_full)
                {
                    g_tripLeftFull = true;
                    g_noTripUntil = GetTickCount() + 30000;
                }
                else if (g_nearFull)
                {
                    // Not full but nearly, after a trip that sold what it could: what is left is kept (runes, gems, the
                    // potions): not again for 20 min.
                    g_noTripUntil = GetTickCount() + 1200000;
                }
                else if (g_healing <= std::max(2, wantHealing() / 2 - 1))   // no potion sold there (or gold short): not straight back
                {
                    g_noTripUntil = GetTickCount() + 600000;
                }
            }
            if (!shop)
            {
                g_tripShop = false;
            }
        }
        g_working = false;
    }

    std::wstring iniPath()
    {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring path = exe;
        return path.substr(0, path.find_last_of(L"\\/") + 1) + L"SacredBild.ini";
    }

    void drawMenu()
    {
        if (!g_ready)
        {
            ImGui::TextDisabled("No disponible en esta versión del juego.");
            return;
        }
        ImGui::Checkbox("Equipar mejoras de la mochila (fuera de combate)", &g_settings.equip);
        ImGui::Checkbox("Vender lo que no usará (con un mercader abierto)", &g_settings.sell);
        ImGui::SetItemTooltip("Lo peor que lo equipado en todo hueco donde cabe, o de otra clase. Nunca objetos de misión ni "
                              "los que no son equipo (pociones, runas, gemas).");
        ImGui::Checkbox("Comprar mejoras (con un mercader abierto)", &g_settings.buy);
        ImGui::SliderInt("Oro que guarda (%)", &g_settings.keepGoldPercent, 0, 95);
        ImGui::Checkbox("Leer las runas de la mochila", &g_settings.runes);
        ImGui::Checkbox("Leer los pergaminos y libros (enciclopedia)", &g_settings.scrolls);
        ImGui::SetItemTooltip("Fuera de combate, como el clic derecho: aprende el arte o le sube un nivel. Las de otra "
                              "clase se quedan en la mochila.");
        ImGui::Checkbox("Usar las ranuras de armas", &g_settings.weaponSlots);
        ImGui::SetItemTooltip("Llena las ranuras abiertas con armas de la mochila (elementos distintos primero) y, al "
                              "elegir enemigo, cambia a la ranura que más daño le hace según sus resistencias.");
        ImGui::Checkbox("Ir al mercader con la mochila llena", &g_settings.trips);
        ImGui::SetItemTooltip("Con el agente activo: va al mercader más cercano que conoce, vende lo que no usará, se "
                              "equipa lo mejor y cierra la tienda; luego sigue jugando.");
    }

    void saveMenu(const std::wstring& ini)
    {
        ModkitMenu::write(ini, L"Gear", L"Equip", g_settings.equip);
        ModkitMenu::write(ini, L"Gear", L"Sell", g_settings.sell);
        ModkitMenu::write(ini, L"Gear", L"Buy", g_settings.buy);
        ModkitMenu::write(ini, L"Gear", L"KeepGoldPercent", g_settings.keepGoldPercent);
        ModkitMenu::write(ini, L"Gear", L"Trips", g_settings.trips);
        ModkitMenu::write(ini, L"Gear", L"Runes", g_settings.runes);
        ModkitMenu::write(ini, L"Gear", L"Scrolls", g_settings.scrolls);
        ModkitMenu::write(ini, L"Gear", L"WeaponSlots", g_settings.weaponSlots);
    }

    void install()
    {
        const std::wstring ini = iniPath();
        g_settings.equip = GetPrivateProfileIntW(L"Gear", L"Equip", 1, ini.c_str()) != 0;
        g_settings.sell = GetPrivateProfileIntW(L"Gear", L"Sell", 0, ini.c_str()) != 0;
        g_settings.buy = GetPrivateProfileIntW(L"Gear", L"Buy", 0, ini.c_str()) != 0;
        g_settings.trips = GetPrivateProfileIntW(L"Gear", L"Trips", 1, ini.c_str()) != 0;
        g_settings.runes = GetPrivateProfileIntW(L"Gear", L"Runes", 1, ini.c_str()) != 0;
        g_settings.scrolls = GetPrivateProfileIntW(L"Gear", L"Scrolls", 1, ini.c_str()) != 0;
        g_settings.weaponSlots = GetPrivateProfileIntW(L"Gear", L"WeaponSlots", 1, ini.c_str()) != 0;
        g_settings.keepGoldPercent =
            std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Gear", L"KeepGoldPercent", 50, ini.c_str())), 0, 95);
        const size_t missing = Sig::resolve(kSigs);
        // cMouse::clear (ENG 006556F0, Manolito): empties the cursor's hand without destroying what it held. Apart:
        // without it only the held item's stashing is off.
        const Sig::Entry kMouseSig[] = {
            {"cMouse::clear", "83 EC 14 53 57 8B F9 33 DB 8B 47 68", 0, Sig::Take::Match, &g_mouseClear}};
        Sig::resolve(kMouseSig);
        // The weapon slots apart: without them only the slots are left alone.
        const Sig::Entry kSlotSigs[] = {
            {"selectWeaponSlot", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 50 53 55 56 8B F1", 0,
                Sig::Take::Match, &g_selectSlot},
            {"setSlotHand", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 74 8A", 0,
                Sig::Take::Match, &g_setSlotHand},
        };
        g_slotsReady = Sig::resolve(kSlotSigs) == 0;
        LOG("Gear: weapon slots {} (select {:x}, setSlotHand {:x})", g_slotsReady ? "ready" : "not available",
            g_selectSlot, g_setSlotHand);
        if (g_addGoldCall && *reinterpret_cast<const uint8_t*>(g_addGoldCall) == 0xE8)
        {
            g_addGold = g_addGoldCall + 5 + *reinterpret_cast<const int32_t*>(g_addGoldCall + 1);
        }
        g_ready = missing == 0 && g_addGold;
        LOG("Gear: {} (equip {}, sell {}, buy {})", g_ready ? "ready" : "not available (signatures)", g_settings.equip,
            g_settings.sell, g_settings.buy);
        ModkitMenu::add({"Equipo y comercio", &drawMenu, &saveMenu});
    }
}

void Gear::onFrame(DWORD now, bool calm)
{
    static std::once_flag once;
    std::call_once(once, install);
    // A test of the weapon slots (the presets session): SacredBild-weapon-slot beside the exe, holding 1-5, takes
    // that weapon slot as the key 1-5 does (the game's selectWeaponSlot, a player's action), once; the file removed.
    // Only in the agents' copies (SacredA1..A8), never the player's folder; not while an art is under way (the 4502AE
    // crashes came a few ms after a switch), and the file only opened once it is there (the reviewer, N1).
    static DWORD askedAt = 0;
    static const std::wstring s_askPath = [] {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring dir = exe;
        dir = dir.substr(0, dir.find_last_of(L"\\/"));
        const std::wstring folder = dir.substr(dir.find_last_of(L"\\/") + 1);
        return folder.rfind(L"SacredA", 0) == 0 ? dir + L"\\SacredBild-weapon-slot" : std::wstring();
    }();
    if (g_ready && g_selectSlot && !s_askPath.empty() && (!askedAt || now - askedAt > 1000))
    {
        askedAt = now | 1;
        const std::wstring& path = s_askPath;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES || Tactics::busy(now) ||
            !Act::may(Act::Kind::WeaponSlots))
        {
            // nothing asked, or later (the file kept)
        }
        else if (FILE* f = _wfopen(path.c_str(), L"rb"))
        {
            int slot = 0;
            const int read = fscanf(f, "%d", &slot);
            fclose(f);
            DeleteFileW(path.c_str());
            if (read == 1 && slot >= 1 && slot <= 5)
            {
                LOG("Gear: weapon slot {} asked by SacredBild-weapon-slot (a test)", slot);
                g_switchTo = static_cast<uint32_t>(slot - 1);
                g_slotSwitchAt = GetTickCount();
                Inject::engineCall(&switchSlot, nullptr);
            }
        }
    }
    // A shop opened: the merchant goes on the agent's map, where the hero stands (beside him).
    static uint32_t lastMerchant = 0;
    if (void* inv = g_ready ? inventory() : nullptr)
    {
        const uint32_t merchant = *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(inv) + kTrade);
        cObjectManager* objects = cObjectManager::instance();
        cCreature* hero = objects ? objects->hero() : nullptr;
        if (merchant && merchant != lastMerchant && hero)
        {
            MapMemory::mark(MapMemory::Mark::Merchant, *(reinterpret_cast<const uint8_t*>(hero) + 0x24), hero->x, hero->y);
        }
        lastMerchant = merchant;
    }
    {
        static DWORD s_tradesAt = 0;
        if (now - s_tradesAt > 500)
        {
            s_tradesAt = now;
            uint32_t trades = 0;
            AimAssist::Target none;
            AimAssist::findObject(1500.0f, [](uint32_t id, void* context) {
                cObjectManager* om = cObjectManager::instance();
                const cCreature* c = om && !(id & 0x80000000u) ? om->creature(id) : nullptr;
                if (c)
                {
                    *static_cast<uint32_t*>(context) |= *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(c) + 0x200);
                }
                return false;
            }, &trades, none);
            g_tradesNear.store(trades & (0x1000u | 0x2000u | 0x4000u | 0x4000000u));
        }
    }
    // The weapon slots on this, the game's thread, never while work() runs on the window's.
    if (g_ready && !g_working && g_slotsDue.exchange(false) && calm && Act::may(Act::Kind::WeaponSlots))
    {
        cObjectManager* objects = cObjectManager::instance();
        cCreature* hero = objects ? objects->hero() : nullptr;
        uint8_t* pack = hero && hero->health > 0 ? entryOf(static_cast<int>(hero->id)) : nullptr;
        if (pack && !equipHorseArmour(hero, pack) && !mendHands(hero, pack) && !fillRangedSlot(hero, pack))
        {
            fillWeaponSlot(hero, pack);
        }
    }
    static DWORD nextAt = 0;
    if (!g_ready || !(g_settings.equip || g_settings.sell || g_settings.buy || g_settings.trips || g_settings.runes ||
                      g_settings.scrolls) ||
        (nextAt && static_cast<int>(now - nextAt) < 0) || g_working)
    {
        return;
    }
    nextAt = now + 1500;
    g_calm = calm;
    g_working = true;
    Inject::engineCall(&work, nullptr);
}

int Gear::grade(uint32_t id, bool equipment)
{
    return g_ready ? gradeOf(id, equipment) : -1;
}

void Gear::wantRoomFor(uint32_t groundId)
{
    // A quest item that already had its 2 pieces dropped is not asked for again every pass (review R5: only noise).
    {
        const std::lock_guard lock(g_droppedLock);
        const auto done = g_questDrops.find(groundId);
        if (done != g_questDrops.end() && done->second >= kMaxQuestDrops)
        {
            return;
        }
    }
    g_roomFor = groundId;
    g_roomAskedAt = GetTickCount();
}

void Gear::questRoomReset()
{
    const std::lock_guard lock(g_droppedLock);
    if (!g_questDrops.empty())
    {
        LOG("Gear: the goal changed: the counts of pieces dropped for a quest item start over");
        g_questDrops.clear();
    }
}

bool Gear::wasDropped(uint32_t id)
{
    const std::lock_guard lock(g_droppedLock);
    return g_dropped.count(id) != 0;
}

void Gear::noTripFor(unsigned long ms)
{
    g_noTripUntil = GetTickCount() + static_cast<DWORD>(ms);
}

bool Gear::packFull()
{
    return g_ready && g_full;
}

bool Gear::packFullNow()
{
    return g_ready && g_packFreeCells.load() == 0;
}

int Gear::foreignRunes()
{
    return g_ready && !swapCrashes() ? g_foreignRunes.load() : 0;
}

void Gear::setHorseUpgrade(bool better)
{
    g_horseUpgrade = better;
}

bool Gear::wantsHorse()
{
    return g_ready && g_wantHorse;
}

bool Gear::wantsSocket()
{
    return g_ready && g_wantSocket;
}

bool Gear::wantsCombo()
{
    return g_ready && g_wantCombo;
}

bool Gear::wantsRuneSwap()
{
    const cCreature* hero = cObjectManager::instance() ? cObjectManager::instance()->hero() : nullptr;
    const uint32_t gold = hero ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold) : 0;
    // 500 for the swap and as much kept for potions.
    // 5 runes, or 3 once 10 min have passed since the last visit (A7 2026-11-14: two trips of 29 and 38 tiles in 7 min,
    // each fight dropping runes).
    if (g_swapVisitsFailed && GetTickCount() - g_lastSwapOverAt < (g_swapVisitsFailed >= 2 ? 3600000u : 1800000u))
    {
        return false;
    }
    return g_ready && g_settings.runes && gold >= 1000 &&
           (g_foreignRunes >= 5 || (g_foreignRunes >= 3 && (!g_lastSwapOverAt || GetTickCount() - g_lastSwapOverAt > 600000)));
}

namespace
{
    bool prepShopWanted()
    {
        const DWORD quiet = g_prepShopQuiet.load();
        return g_ready && g_prepShop.load() && g_settings.trips && (!quiet || static_cast<int>(GetTickCount() - quiet) >= 0) &&
               (Act::may(Act::Kind::Sell) || Act::may(Act::Kind::Buy));
    }
}

bool Gear::prepShopOnly()
{
    return prepShopWanted() && !Gear::wantsShopOwn();
}

void Gear::prepShopSkip(const char* why)
{
    // Not dropped: the hero goes on towards the goal and the merchant is looked for again in a minute (the stop is
    // given up only at its 15 min, or once the hero is in the goal's region).
    if (g_prepShop.load())
    {
        // Three misses for the same region: 30 min before looking again (the stuck solver, 2026-11-24: «town stop
        // … no merchant, looked for again in a minute» 226-417 times a copy, 8-14% of the time in shops, 35% in A6).
        static int s_region = -1;
        static int s_misses = 0;
        static DWORD s_lastAt = 0;
        const int region = g_prepRegion.load();
        const DWORD now = GetTickCount();
        if (region != s_region || now - s_lastAt > 1800000)
        {
            s_region = region;
            s_misses = 0;
        }
        s_lastAt = now;
        if (++s_misses >= 3)
        {
            s_misses = 0;
            g_prepShopQuiet = now + 1800000;
            LOG("Gear: town stop for region {}: no merchant ({}) three times: looked for again in 30 min", region, why);
            return;
        }
        g_prepShopQuiet = now + 60000;
        LOG("Gear: town stop for region {}: no merchant ({}): looked for again in a minute", region, why);
    }
}

bool Gear::needsLongTrip()
{
    return g_ready && (g_full || g_sellTaken || (g_healing >= 0 && g_healing <= 2));
}

void Gear::worldLoaded()
{
    // A load: the town stop and the quiet times are of the game before (A3, 2026-11-23: «town stop for region 15 given
    // up after 15 min» 7 s after the load, the minutes before the death counted). The need itself (the backpack, the
    // potions) is read again from the game loaded, so the trip goes on from there if it is still wanted.
    if (g_prepRegion.load() >= 0)
    {
        LOG("Gear: a load: the town stop for region {} begun again from now", g_prepRegion.load());
        g_prepAt = GetTickCount();
    }
    g_prepShopQuiet = 0;
    g_prepOffAt = 0;
    g_prepDoneHere = -1;
    g_noTripUntil = 0;
    g_tripShop = false;
    g_tripDone = false;
}

bool Gear::prepStorage()
{
    return g_prepStore.load() && Act::may(Act::Kind::Storage);
}

void Gear::prepareFor(int region, int here)
{
    const DWORD now = GetTickCount();
    const int at = g_prepRegion.load();
    if (at >= 0)
    {
        if (!g_prepShop.load() && !g_prepStore.load())
        {
            LOG("Gear: town stop for region {} done: off", at);
        }
        else if (now - g_prepAt > 900000)
        {
            LOG("Gear: town stop for region {} given up after 15 min (merchant {}, storage {}): off", at,
                g_prepShop.load() ? "not done" : "done", g_prepStore.load() ? "not done" : "done");
        }
        else if (region < 0 && g_prepOffAt && now - g_prepOffAt > 30000)
        {
            LOG("Gear: town stop for region {} dropped: the next goal is no longer in another region", at);
        }
        else
        {
            g_prepOffAt = region < 0 ? (g_prepOffAt ? g_prepOffAt : now) : 0;
            return;
        }
        g_prepShop = false;
        g_prepStore = false;
        g_prepDoneHere = g_prepHere;
        g_prepRegion = -1;
        g_prepOffAt = 0;
        return;
    }
    // One stop while the hero stays in this region (a goal going back and forth between two others: no second one).
    if (!g_ready || region < 0 || here == g_prepDoneHere)
    {
        return;
    }
    g_prepAt = now;
    g_prepHere = here;
    g_prepShopQuiet = 0;
    g_prepOffAt = 0;
    // A merchant visited in the last 5 min counts as this stop's.
    g_prepShop = g_settings.trips && (Act::may(Act::Kind::Sell) || Act::may(Act::Kind::Buy)) &&
                 !(g_tripDoneAt && now - g_tripDoneAt < 300000);
    g_prepStore = Act::may(Act::Kind::Storage);
    g_prepRegion = region;
    LOG("Gear: the next goal is in region {} (the hero in {}): a town stop first (merchant {}, storage chest {}), then off",
        region, here,
        g_prepShop.load() ? "to visit" : "not (just visited, or Sell and Buy off)",
        g_prepStore.load() ? "to visit" : "not (Storage off)");
}

bool Gear::wantsShop()
{
    return Gear::wantsShopOwn() || prepShopWanted();
}

// No healing potion worth the name left (or asked for) with gold to buy some, buying on: one of the three triggers of
// wantsShopOwn, apart so shopWhy can name it.
static bool shopPotions()
{
    const cCreature* hero = cObjectManager::instance() ? cObjectManager::instance()->hero() : nullptr;
    const uint32_t gold = hero ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + kGold) : 0;
    // Before they run out (the analyst, 2026-11-10 18:17: 9 of 137 fights below 20 % of health once the last
    // potion was gone, 11-15 enemies at level 4): at 2 left.
    const DWORD asked = g_askPotionsUntil;
    const bool askedNow = asked && static_cast<int>(GetTickCount() - asked) < 0 && g_healing < wantHealing();
    // At 3 left of a stock of 8 (2 for a stock of 5; the stuck solver, 2026-11-16: a merchant sells about five a visit,
    // «no healing potion on sale», and the trip at 2 left the hero with 5-7 of 8, gone again in minutes). The same test
    // holds back the seek and the craftsmen's trips (wantsShop), as it did at 2.
    // At 2 left, whatever the stock (the owner, 2026-11-17: the quests first; it was 3 of 8). A backpack near full
    // still sells before it is full (the owner's rule).
    return g_settings.buy && g_healing >= 0 && (g_healing <= 2 || askedNow) && gold >= 200;
}

bool Gear::wantsShopOwn()
{
    const DWORD quiet = g_noTripUntil;
    // A full backpack, or no healing potion left with gold to buy some (and buying on).
    const bool potions = shopPotions();
    return g_ready && g_settings.trips && (g_full || g_nearFull || potions || g_sellTaken) && (!quiet || static_cast<int>(GetTickCount() - quiet) >= 0) &&
           (Act::may(Act::Kind::Sell) || Act::may(Act::Kind::Buy));
}

const char* Gear::shopWhy()
{
    // The first of wantsShopOwn's triggers that holds, for the log of the trip (the analyst, 21-12: «paradas en ciudad»).
    return g_full ? "full" : g_nearFull ? "nearFull" : shopPotions() ? "potions" : g_sellTaken ? "sellTaken" : "none";
}

void Gear::askPotions(unsigned long until)
{
    g_askPotionsUntil = static_cast<DWORD>(until);
    LOG("Gear: healing potions wanted before more fights ({} of {}): a merchant trip", g_healing, wantHealing());
}

void Gear::tripOpened()
{
    g_tripShop = true;
    g_tripDone = false;
    g_idleWorks = 0;
}

bool Gear::tripLeftFull()
{
    return g_tripLeftFull.exchange(false);
}

bool Gear::tripDone()
{
    if (!g_tripDone)
    {
        return false;
    }
    g_tripDone = false;
    g_tripShop = false;
    g_closeShop = true;
    return true;
}

bool Gear::closeStrayHorseWindow(bool now)
{
    // The stable's window left open with no horse wanted (A4 and A8, 2026-11-15: open behind an NPC dialog for hours;
    // the dialog's Enter went nowhere, 3 300 answers). Closed after 4 s, or at once when asked.
    static DWORD s_since = 0;
    const uint8_t* ui = *reinterpret_cast<const uint8_t* const*>(kUiManager);
    uint8_t* w = ui ? *reinterpret_cast<uint8_t* const*>(ui + 0xC4) : nullptr;
    // Asked at once (a dialog over it the Enter does not close), even with a horse wanted: the agent opened it itself
    // and the purchase cannot go on under the dialog; the want is dropped as after a failed try.
    // The window showing the hero's own horse (the horseshoe opens it) is closed even with a horse wanted: no stable's
    // offer is in it.
    cObjectManager* om = cObjectManager::instance();
    const cCreature* hero = om ? om->hero() : nullptr;
    const bool ownHorse = w && hero && *reinterpret_cast<const uint32_t*>(w + 0x154) &&
                          *reinterpret_cast<const uint32_t*>(w + 0x154) ==
                              *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x570);
    if (!w || *reinterpret_cast<const uintptr_t*>(w) != kHorseVtable || !(*reinterpret_cast<const uint32_t*>(w + 0x10) & 1) ||
        (g_wantHorse && !now && !ownHorse))
    {
        s_since = 0;
        return false;
    }
    const DWORD tick = GetTickCount();
    if (now)
    {
        g_wantHorse = false;
        g_horseTriedAt = tick;
    }
    if (!s_since)
    {
        s_since = tick;
    }
    if (!now && tick - s_since < 4000)
    {
        return false;
    }
    // Through the gate like any other window the agent closes (the code reviewer, E2: Suggest must propose).
    if (!Act::allowed(Act::Kind::Windows, "close the stable's window left open"))
    {
        return false;
    }
    using ClearFlags = void(__fastcall*)(uint8_t* window, void*, uint32_t bits);
    fn<ClearFlags>(0x7325C0)(w, nullptr, 1);
    s_since = 0;
    LOG("Gear: the stable's window was left open with no horse wanted: closed");
    return true;
}

bool Gear::shopOpen()
{
    void* inv = g_ready ? inventory() : nullptr;
    return inv && *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(inv) + kTrade) != 0;
}

bool Gear::craftsmanOpen()
{
    return g_ready && !g_masterDone && masterWindow() != nullptr;
}

float Gear::expectedHit(uint32_t targetId)
{
    if (!g_ready)
    {
        return -1.0f;
    }
    cObjectManager* objects = cObjectManager::instance();
    cCreature* hero = objects ? objects->hero() : nullptr;
    cCreature* target = objects ? objects->creature(targetId) : nullptr;
    const uint8_t* pack = hero ? entryOf(static_cast<int>(hero->id)) : nullptr;
    if (!hero || !target || !pack)
    {
        return -1.0f;
    }
    const int active = *reinterpret_cast<const uint16_t*>(pack + kActiveSlot);
    if (active < 0 || active >= 5)
    {
        return -1.0f;
    }
    const float d = slotDamage(hero, pack, active, target);
    if (!(d > 0.0f))
    {
        return -1.0f;
    }
    // The chance to hit: attack / (attack + defence) (SacredWiki «Chance to Hit», archived, via the web researcher;
    // 842 against 158 hits 84.2 %), the attack st+0x5A and the defence st+0x5E (f32, the panel's).
    const float attack = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(hero) + kStats + 0x5A);
    const float defence = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(target) + kStats + 0x5E);
    const float chance = attack > 0.0f && attack < 1e7f && defence >= 0.0f && defence < 1e7f
                             ? attack / (attack + defence) : 1.0f;
    return d * chance;
}

bool Gear::chooseWeaponFor(uint32_t targetId)
{
    if (!g_ready || !g_slotsReady || !g_settings.weaponSlots || !Act::may(Act::Kind::WeaponSlots))
    {
        return false;
    }
    cObjectManager* objects = cObjectManager::instance();
    cCreature* hero = objects ? objects->hero() : nullptr;
    cCreature* target = objects ? objects->creature(targetId) : nullptr;
    uint8_t* pack = hero ? entryOf(static_cast<int>(hero->id)) : nullptr;
    if (!hero || !target || !pack)
    {
        return false;
    }
    const int open = slotsOpen(hero);
    const int active = *reinterpret_cast<const uint16_t*>(pack + kActiveSlot);
    if (active < 0 || active >= 5)
    {
        return false;
    }
    // The weapon's distance (the player, 2026-11-11): a ranged slot is worth more for the classes made for it, and for
    // the others against an enemy out of the melee's reach; less for them against one at hand.
    const bool prefers = HeroProfile::prefersRanged(HeroProfile::current().cls);
    const float tiles = std::hypot(static_cast<float>(target->x - hero->x), static_cast<float>(target->y - hero->y)) / 53.66563f;
    // The player, 2026-11-11: «las armas a distancia no son eficientes a corta distancia, y viceversa».
    const auto weigh = [&](int slot, float damage) {
        if (!slotRanged(pack, slot))
        {
            return tiles <= 2.0f ? damage * 1.2f : tiles > 5.0f ? damage * 0.8f : damage * (prefers ? 0.8f : 1.0f);
        }
        if (tiles <= 2.0f)
        {
            return damage * (prefers ? 0.9f : 0.6f);
        }
        return tiles > 5.0f ? damage * (prefers ? 1.8f : 1.25f) : damage * (prefers ? 1.5f : 0.9f);
    };
    // The slot's art preset (ArtPresets, the player 2026-11-16: «diversificar el combate»): the arts it brings
    // against the fight as Tactics weighs it. Area arts with a group, single blows at a strong enemy, a heal hard
    // pressed; mounted, only the arts the game allows there. Up to 45 % more; exactly 1 with the presets off, a slot
    // without one, or no fresh look at the fight.
    float fit[5] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    std::string fits;
    const DWORD seenAt = CombatState::situationAt.load();
    if (HeroBuild::presetsOn() && seenAt && GetTickCount() - seenAt < 2000)
    {
        const int cluster = CombatState::clusterSize.load();
        const bool strong = CombatState::strongTarget.load(), danger = CombatState::danger.load();
        const bool group = cluster >= 3 || (danger && cluster >= 2);
        const bool riding = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x1EC) != 0;
        std::vector<Tactics::ArtFact> facts;
        if (Tactics::artFacts(facts))
        {
            for (int slot = 0; slot < open && slot < 5; ++slot)
            {
                uint32_t arts[5] = {};
                if (!HeroBuild::presetArts(slot, arts))
                {
                    continue;
                }
                float bonus = 0.0f;
                const int weapons = Gear::slotWeapons(slot);
                for (uint32_t art : arts)
                {
                    const auto f = std::find_if(facts.begin(), facts.end(), [&](const Tactics::ArtFact& a) { return art && a.art == art; });
                    if (f == facts.end() || (riding && !f->mounted) || !Gear::artFitsWeapons(art, weapons))
                    {
                        continue;
                    }
                    bonus += f->use == 2 && group ? 0.15f : f->use == 3 && strong ? 0.15f : f->use == 1 && danger ? 0.2f : 0.0f;
                }
                fit[slot] = 1.0f + std::min(bonus, 0.45f);
            }
            fits = std::format(" presets {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} (group {}, strong {}, danger {}{})", fit[0],
                               fit[1], fit[2], fit[3], fit[4], cluster, strong, danger, riding ? ", riding" : "");
        }
    }
    const float current = weigh(active, slotDamage(hero, pack, active, target)) * fit[active];
    int best = active;
    float bestDamage = current;
    std::string each;
    for (int slot = 0; slot < open; ++slot)
    {
        const float d = slot == active ? 0.0f : weigh(slot, slotDamage(hero, pack, slot, target)) * fit[slot];
        each += std::to_string(slot + 1) + "=" + std::to_string(static_cast<int>(slot == active ? current : d)) + " ";
        if (d > bestDamage)
        {
            best = slot;
            bestDamage = d;
        }
    }
    // Now and then what each slot was worth (the analyst's measure of the choice).
    static DWORD s_toldAt = 0;
    if (open > 1 && (!s_toldAt || GetTickCount() - s_toldAt > 120000))
    {
        s_toldAt = GetTickCount();
        LOG("Gear: weapon slots against {:x}: {}(active {}){}", targetId, each, active + 1, fits);
    }
    // Only for a clear gain (30 %), and not within 20 s of the last switch: no switching back and forth (the analyst,
    // 2026-11-12, docs/Criterios.md: the 4502AE crashes came a few ms after a slot switch; 15 % and 10 s let it flip).
    // A weapon never held yet is judged by an estimate (the mean ratio of those learned) and is never learned unless
    // held: close to the active one (90 % or more) it is tried once, then judged by its own panel (A6, A8, 2026-11-17
    // 17:45-17:53: a slot at 1.05-1.25 times the active one by the estimate, never tried in 30 min).
    static std::unordered_set<uint32_t> s_learnTried;
    const uint32_t bestWeapon = best != active ? slotWeapon(pack, best) : 0;
    const bool learn = bestWeapon && !g_panelPlain.count(bestWeapon) && !s_learnTried.count(bestWeapon) &&
                       bestDamage >= current * 0.9f;
    if (best == active || (bestDamage < current * 1.3f + 0.5f && !learn) || GetTickCount() - g_slotSwitchAt < 20000)
    {
        return false;
    }
    if (learn)
    {
        s_learnTried.insert(bestWeapon);
        LOG("Gear: weapon slot {}'s weapon {:x} not held yet (estimated {:.0f} against {:.0f}): tried once to learn its "
            "damage", best + 1, bestWeapon, bestDamage, current);
    }
    if (!Act::allowed(Act::Kind::WeaponSlots, "switch to the weapon slot that does more against this enemy"))
    {
        return false;
    }
    g_slotSwitchAt = GetTickCount();
    LOG("Gear: weapon slot {} -> {} against {:x} (expected damage {:.0f} -> {:.0f}; its resistances {:.0f}/{:.0f}/{:.0f}/{:.0f}){}",
        active + 1, best + 1, targetId, current, bestDamage, resistanceOf(target, 0), resistanceOf(target, 1),
        resistanceOf(target, 2), resistanceOf(target, 3), fits);
    g_switchTo = static_cast<uint32_t>(best);
    Inject::engineCall(&switchSlot, nullptr);
    return true;
}

bool Gear::wantsStorage()
{
    return Act::may(Act::Kind::Storage) && (g_wantStore.load() || g_wantTake.load());
}

bool Gear::storageFirst()
{
    // the town stop's merchant next, or the storage crowded and the backpack with room (a full one: the merchant first)
    return g_storageOutWaiting.load() &&
           (Gear::prepShopOnly() || (g_storageCrowded.load() && !g_full && !g_nearFull && !g_sellTaken)) &&
           Act::may(Act::Kind::Storage);
}

void Gear::storageUsed(uint32_t id)
{
    if (g_storageId.load() != id)
    {
        g_storageDone = false;
        g_storageShown = false;
        g_visitIn.clear();
        g_visitOut.clear();
    }
    g_storageId = id;
    g_storageAt = GetTickCount();
}

bool Gear::storageOpen()
{
    // A hard end of its own (the reviewer, Q2): a visit whose work stopped (Act at No, the stop file, work() not
    // running) never holds the hero longer than 2 minutes.
    if (g_storageId.load() && GetTickCount() - g_storageAt.load() > 120000)
    {
        LOG("Gear: storage visit given up after 2 minutes with no end of its own");
        g_storageId = 0;
        g_storageDone = false;
        g_storageShown = false;
        return false;
    }
    return g_storageId.load() != 0;
}

bool Gear::sorting()
{
    return g_sortState.load() != 0 && GetTickCount() - g_sortStateAt.load() < 5000;
}

bool Gear::storagePending()
{
    return g_storageId.load() != 0 && !g_storageShown.load() && !g_storageDone.load();
}

bool Gear::heroWeapon(uint32_t id)
{
    if (!id)
    {
        return false;
    }
    std::lock_guard lock(g_heldLock);
    const auto at = g_heldAt.find(id);
    // The slots' weapons are in g_heldAt too (g_agentPut is the game thread's, not read here).
    return at != g_heldAt.end() && GetTickCount() - at->second < 1800000;
}

int Gear::slotWeapons(int slot)
{
    if (!g_ready || !g_slotsReady || slot < 0 || slot >= 5)
    {
        return 0;
    }
    cObjectManager* objects = cObjectManager::instance();
    cCreature* hero = objects ? objects->hero() : nullptr;
    const uint8_t* pack = hero ? entryOf(static_cast<int>(hero->id)) : nullptr;
    if (!pack)
    {
        return 0;
    }
    const uint32_t a = slotItem(pack, slot, 0), b = slotItem(pack, slot, 1);
    return 1 | (slotRanged(pack, slot) ? 2 : 0) | ((a && twoHanded(a)) || (b && twoHanded(b)) ? 4 : 0) |
           (slotWeapon(pack, slot) ? 8 : 0) |
           (HeroProfile::itemWeaponKind(a) == 6 || HeroProfile::itemWeaponKind(b) == 6 ? 16 : 0);
}

int Gear::weaponSlotsOpen()
{
    cObjectManager* objects = cObjectManager::instance();
    cCreature* hero = objects ? objects->hero() : nullptr;
    return g_ready && g_slotsReady && hero ? slotsOpen(hero) : 0;
}

int Gear::healingLeft()
{
    return g_healing;
}

int Gear::healingWanted()
{
    return wantHealing();
}

void Gear::setHirelings(int count)
{
    g_hirelingsNow = count;
}
