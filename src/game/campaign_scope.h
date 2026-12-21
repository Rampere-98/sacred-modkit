#pragma once
// Which quests a campaign has (pure, std only: tests/campaign_scope_test.cpp, CI job "unit-tests"). The DQ_ quests of the
// Underworld add-on do not exist in the Sacred campaign, so a hero of it must not look for them (A4 17 h and A5 11 h of the
// run went to such goals, docs/propuestas/portales-componente-33.md).
//
// By quest number first, not by the giver's region alone: regions 51 and 52 are shared between the two worlds, and
// DQ_15025 (Alkazaba's "Unintentional Visit", docs/Sacred/Misiones/Sec-07) is a Sacred quest whose giver stands in region
// 52 (reviewer, docs/Revision-2026-12-16.md section bec26918). The numbers below are the Underworld's own
// (docs/Sacred/Misiones/Sec-10-Underworld.md; 10254 «Secuestrada», region 55, added 21-12, docs/propuestas/islas-sin-entrada.md).
// On top of the list, a giver in region 53 or over is the Underworld's (the givers table: 52 is the highest region of a
// Sacred quest, 15025's): left out too, so a number missing from the list does not send a Sacred hero there.
#include <cstddef>

namespace CampaignScope
{
    // The quests that exist only in the Underworld add-on.
    inline constexpr int kUnderworldQuests[] = {10250, 10251, 10252, 10253, 10254, 10255, 15078,
                                                15079, 15080, 15081, 15082, 15083, 15084};

    // The first region only the Underworld has (regions 51 and 52 hold quests of both worlds).
    inline constexpr int kUnderworldRegion = 53;

    inline constexpr bool underworldQuest(int number)
    {
        for (const int quest : kUnderworldQuests)
        {
            if (quest == number)
            {
                return true;
            }
        }
        return false;
    }

    // campaign: 0 Sacred, 1 Underworld ([0x182EE48], HeroProfile::campaign()); any other value (not read): keep everything.
    // region: the quest giver's region when known, -1 when not.
    inline constexpr bool inCampaign(int campaign, int number, int region = -1)
    {
        if (campaign != 0 && campaign != 1)
        {
            return true;
        }
        return campaign == 1 || !(underworldQuest(number) || region >= kUnderworldRegion);
    }
} // namespace CampaignScope
