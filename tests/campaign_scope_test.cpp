// Tests for CampaignScope (src/game/campaign_scope.h): which quest givers a campaign has.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/campaign_scope_test.cpp -o campaign_scope_test && ./campaign_scope_test
#include "campaign_scope.h"

#include <cstdio>
#include <cstdlib>
#include <iterator>

using namespace CampaignScope;

static int g_failed = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

int main()
{
    // Sacred campaign: the twelve Underworld quests are out, whatever region their giver stands in.
    CHECK(!inCampaign(0, 10250));
    CHECK(!inCampaign(0, 10251));
    CHECK(!inCampaign(0, 10252));
    CHECK(!inCampaign(0, 10253));
    CHECK(!inCampaign(0, 10255));
    CHECK(!inCampaign(0, 15078));
    CHECK(!inCampaign(0, 15079));
    CHECK(!inCampaign(0, 15080));
    CHECK(!inCampaign(0, 15081));
    CHECK(!inCampaign(0, 15082));
    CHECK(!inCampaign(0, 15083));
    CHECK(!inCampaign(0, 15084));
    CHECK(std::size(kUnderworldQuests) == 12u);
    // DQ_15025 (Alkazaba, region 52) is Sacred's; so are the neighbours of the list and ordinary quests.
    CHECK(inCampaign(0, 15025));
    CHECK(inCampaign(0, 10254));
    CHECK(inCampaign(0, 15077));
    CHECK(inCampaign(0, 15085));
    CHECK(inCampaign(0, 901));
    CHECK(inCampaign(0, 0));
    // Underworld campaign keeps its own and the shared ones.
    CHECK(inCampaign(1, 10252));
    CHECK(inCampaign(1, 15082));
    CHECK(inCampaign(1, 15025));
    CHECK(inCampaign(1, 901));
    // An unknown campaign value (the read failed): keep everything.
    CHECK(inCampaign(0xFFFF, 10252));
    CHECK(inCampaign(-1, 15082));
    CHECK(inCampaign(2, 10250));

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("campaign_scope_test: all passed\n");
    return EXIT_SUCCESS;
}
