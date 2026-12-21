// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/quest_kind_test.cpp -o t && ./t
#include "quest_kind.h"

#include <cstdio>
#include <cstdlib>

using namespace QuestKindRules;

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
    // 15054, the journal text as logged (lower-cased).
    CHECK(classify(L"galadius el cachas no parece ser muy listo. quiero decir, ¿cómo pudo olvidarse de traer su hacha al "
                   L"trabajo? de todas formas, iré por su arma. sé lo que significa preparar un combate.") == Kind::Fetch);
    CHECK(classify(L"mata a los bandidos del campamento") == Kind::Kill);
    CHECK(classify(L"prepárate para la lucha") == Kind::Kill);               // a noun alone still reads as a fight
    CHECK(classify(L"mata al jefe y trae su cabeza") == Kind::Kill);         // a strong kill word wins
    CHECK(classify(L"busca al jefe y lucha contra él") == Kind::Kill);       // a conjugated fight verb wins over «busca»
    CHECK(classify(L"busca el hacha y trae su empuñadura") == Kind::Fetch);  // no fight verb: still a fetch
    CHECK(classify(L"find the chief and fight against him") == Kind::Kill);
    CHECK(classify(L"kill the ogre and bring his head") == Kind::Kill);      // a strong word wins, English
    CHECK(classify(L"bring me his axe and prepare for battle") == Kind::Fetch);
    CHECK(classify(L"no me convence el trato") == Kind::Unknown);            // «vence» inside «convence»: no kill
    CHECK(classify(L"se distrae con el ruido") == Kind::Unknown);            // «trae» inside «distrae»: no fetch
    CHECK(classify(L"destroy the target") == Kind::Kill);
    CHECK(classify(L"escolta a la mujer hasta su marido") == Kind::Escort);
    CHECK(classify(L"habla con el herrero") == Kind::Talk);
    CHECK(classify(L"nada que ver") == Kind::Unknown);
    CHECK(classify(L"¡mata a los bandidos!") == Kind::Kill);                 // an opening mark is not a letter
    CHECK(classify(L"«trae su hacha»") == Kind::Fetch);
    CHECK(classify(L"—busca al jefe") == Kind::Fetch);
    CHECK(classify(L"átrae el ruido") == Kind::Unknown);                    // an accented letter still blocks a match
    if (g_failed)
    {
        std::printf("quest_kind_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("quest_kind_test: all passed\n");
    return EXIT_SUCCESS;
}
