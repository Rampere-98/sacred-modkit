// Tests for CampaignScope (src/game/campaign_scope.h): which quest givers a campaign has.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/campaign_scope_test.cpp -o campaign_scope_test && ./campaign_scope_test
#include "campaign_scope.h"

#include <cstdio>
#include <cstdlib>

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
    CHECK(!underworldRegion(50));
    CHECK(underworldRegion(51));
    CHECK(underworldRegion(60));
    // Sacred campaign: only the surface's regions.
    CHECK(inCampaign(0, 1));
    CHECK(inCampaign(0, 50));
    CHECK(!inCampaign(0, 51));   // 10255, 10250: the first Underworld region
    CHECK(!inCampaign(0, 56));   // 10252, 15082
    CHECK(!inCampaign(0, 58));   // 15079
    // Underworld campaign keeps its own.
    CHECK(inCampaign(1, 51));
    CHECK(inCampaign(1, 58));
    // An unknown campaign value (the read failed): keep everything.
    CHECK(inCampaign(0xFFFF, 56));
    CHECK(inCampaign(-1, 3));
    CHECK(inCampaign(2, 56));

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("campaign_scope_test: all passed\n");
    return EXIT_SUCCESS;
}
