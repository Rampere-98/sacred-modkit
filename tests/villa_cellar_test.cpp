// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/villa_cellar_test.cpp -o t && ./t
#include "villa_cellar.h"

#include <cstdio>
#include <cstdlib>

using namespace VillaCellar;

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
    CHECK(parse("rg16_villakeller1_rein_pos").part == Part::StepOn);
    CHECK(parse("rg16_villakeller1_rein_pos").key == "rg16_villakeller1");
    CHECK(parse("rg16_villakeller1_rein_ziel").part == Part::InLanding);
    CHECK(parse("rg16_villakeller1_raus_ziel").part == Part::OutLanding);
    CHECK(parse("rgHS_villakeller1_raus_ziel").key == "rgHS_villakeller1");
    CHECK(parse("R14_MH_1_rein_ziel").key == "R14_MH_1");
    CHECK(parse("R10_MH_2_raus_ziel").part == Part::OutLanding);
    CHECK(parse("R10_MH_2_raus_ziel").key == "R10_MH_2");
    // T-1: bonus caves, passes and start points share the suffixes but are not interiors.
    CHECK(parse("Goodie_01_rein_ziel").part == Part::None);
    CHECK(parse("Goodie_03a_raus_ziel").part == Part::None);
    CHECK(parse("pos_Goodie_07a_rein_ziel").part == Part::None);
    CHECK(parse("PD_R9_R10a_rein_ziel").part == Part::None);
    CHECK(parse("R24_SP_1_raus_ziel").part == Part::None);
    CHECK(parse("tpreinz14.5a").part == Part::None);          // the old reader's
    CHECK(parse("pos_ziel1113").part == Part::None);
    CHECK(parse("x").part == Part::None);
    if (g_failed)
    {
        std::printf("villa_cellar_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("villa_cellar_test: all passed\n");
    return EXIT_SUCCESS;
}
