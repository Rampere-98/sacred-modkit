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
    CHECK(!inCampaign(0, 10254));    // region 55, added to the list on 21-12
    CHECK(std::size(kUnderworldQuests) == 13u);
    // DQ_15025 (Alkazaba, region 52) is Sacred's; so are the neighbours of the list and ordinary quests.
    CHECK(inCampaign(0, 15025));
    CHECK(inCampaign(0, 15077));
    CHECK(inCampaign(0, 15085));
    CHECK(inCampaign(0, 901));
    CHECK(inCampaign(0, 0));
    // A giver's region of 53 or over is the Underworld's whatever the number; 51 and 52 are shared.
    CHECK(!inCampaign(0, 7614, 55));
    CHECK(!inCampaign(0, 11110, 54));
    CHECK(!inCampaign(0, 9999, 53));
    CHECK(inCampaign(0, 9999, 52));
    CHECK(inCampaign(0, 15025, 52));    // Sacred's, region 52
    CHECK(inCampaign(0, 901, -1));
    CHECK(inCampaign(1, 7614, 55));     // the Underworld hero keeps them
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
