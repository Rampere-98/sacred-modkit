#pragma once
// VillaCellar: names of the DefPos interiors that Teleports::load skips because they do not start with «tp» (pure,
// unit-tested in CI: tests/villa_cellar_test.cpp).
// Why (the stuck solver, 2026-12-21, DefPos.bin of bin/NetScript): quest 15058 «Exterminador» (the giant insect in Lady Sibylle's
// cellar) has its journal goal on 3014,2248 = `rg16_villakeller1_raus_ziel`, the landing OUTSIDE the cellar; the step-on tile is
// `rg16_villakeller1_rein_pos` 3012,2248 (layer 1 of the house) and the cellar lies at `rein_ziel` 340,6032 (the quest's own
// target `POS_ZIEL_15058` 352,6055). Teleports reads only tpstart_/tptarget_/tpreinz/tprausz, so the agent had no interior
// here: 120 visits in A4+A5, «no way to the goal 3014,2248 three times in 10 min: left 20 min».
// Six such cellars: rg2, rg5, rg6, rgHS, rg16, rg17 `_villakeller1`; also R14_MH_1 and R10_MH_2 (`_rein_ziel`/`_raus_ziel`).
#include <string>
#include <string_view>

namespace VillaCellar
{
    enum class Part { None, StepOn, InLanding, OutLanding };

    struct Parsed
    {
        Part part = Part::None;
        std::string key;     // the name without its suffix: "rg16_villakeller1"
    };

    inline bool endsWith(std::string_view s, std::string_view tail)
    {
        return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail;
    }

    // `rein_pos`: the tile to step on from outside; `rein_ziel`: where it lands inside; `raus_ziel`: where leaving lands outside.
    // Names that start with «tp» belong to the old reader and are left to it. Only houses and cellars count: a name must
    // start with «rg» or «R1» (review 21-12, T-1: Goodie_*, pos_Goodie*, PD_* and R24_SP_* also end in _rein_ziel/_raus_ziel
    // and are bonus caves, passes and start points, not interiors: 8 interiors, not 20).
    inline Parsed parse(std::string_view name)
    {
        Parsed p;
        if (name.size() < 2 || name.substr(0, 2) == "tp")
        {
            return p;
        }
        if (name.substr(0, 2) != "rg" && name.substr(0, 2) != "R1")
        {
            return p;
        }
        struct Rule { std::string_view tail; Part part; };
        static constexpr Rule kRules[] = {{"_rein_pos", Part::StepOn}, {"_rein_ziel", Part::InLanding}, {"_raus_ziel", Part::OutLanding}};
        for (const Rule& r : kRules)
        {
            if (endsWith(name, r.tail))
            {
                p.part = r.part;
                p.key = std::string(name.substr(0, name.size() - r.tail.size()));
                return p;
            }
        }
        return p;
    }
} // namespace VillaCellar
