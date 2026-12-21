#pragma once
// Which quests a campaign has (pure, std only: tests/campaign_scope_test.cpp, CI job "unit-tests"). The DQ_ quests of the
// Underworld add-on do not exist in the Sacred campaign, so a hero of it must not look for them (A4 17 h and A5 11 h of the
// run went to such goals, docs/propuestas/portales-componente-33.md).
//
// By quest number, not by the giver's region: regions 51 and 52 are shared between the two worlds, and DQ_15025
// (Alkazaba's "Unintentional Visit", docs/Sacred/Misiones/Sec-07) is a Sacred quest whose giver stands in region 52
// (reviewer, docs/Revision-2026-12-16.md section bec26918). The twelve numbers below are the Underworld's own
// (docs/Sacred/Misiones/Sec-10-Underworld.md).
#include <cstddef>

namespace CampaignScope
{
    // The quests that exist only in the Underworld add-on.
    inline constexpr int kUnderworldQuests[] = {10250, 10251, 10252, 10253, 10255, 15078,
                                                15079, 15080, 15081, 15082, 15083, 15084};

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
    inline constexpr bool inCampaign(int campaign, int number)
    {
        if (campaign != 0 && campaign != 1)
        {
            return true;
        }
        return campaign == 1 || !underworldQuest(number);
    }
} // namespace CampaignScope
