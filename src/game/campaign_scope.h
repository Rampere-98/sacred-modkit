#pragma once
// Which quests a campaign has (pure, std only: tests/campaign_scope_test.cpp, CI job "unit-tests"). Regions 51 and up are
// the Underworld add-on's (docs/Sacred/Pueblos.tsv: UW01..UW11 are regions 51..60); the DQ_ quests whose giver stands
// there (10250-10255, 15079, 15082...) do not exist in the Sacred campaign, so a hero of it must not look for them
// (A4 17 h and A5 11 h of the run went to such goals, docs/propuestas/portales-componente-33.md).
namespace CampaignScope
{
    inline constexpr int kFirstUnderworldRegion = 51;

    inline constexpr bool underworldRegion(int region)
    {
        return region >= kFirstUnderworldRegion;
    }

    // campaign: 0 Sacred, 1 Underworld ([0x182EE48], HeroProfile::campaign()); any other value (not read): keep everything.
    inline constexpr bool inCampaign(int campaign, int giverRegion)
    {
        if (campaign != 0 && campaign != 1)
        {
            return true;
        }
        return campaign == 1 || !underworldRegion(giverRegion);
    }
} // namespace CampaignScope
