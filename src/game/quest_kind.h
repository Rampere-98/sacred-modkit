#pragma once
// QuestKind: classification of a journal objective by its text (pure, unit-tested in CI: tests/quest_kind_test.cpp).
// Replaces Lore::classify (lore.cpp ~108). The old order tested every kill word before any fetch word, and its list held
// the nouns «combate/lucha/pelea/fight/battle»: «Sé lo que significa preparar un combate» (15054, the axe of Galadius:
// «iré por su arma… traer su hacha») was a «kill». The nouns are weak now: they count only when no fetch word is there.
#include <initializer_list>
#include <string>

namespace QuestKindRules
{
    enum class Kind { Unknown, Talk, Kill, Fetch, Escort, Go };

    // A letter (ASCII or accented Latin-1 / Latin Extended-A/B: the journal's accents), for the start of a word.
    // The opening marks «, », ¿, ¡ and the typographic quotes and dashes are not letters (review 21-12, N1).
    inline bool isLetter(wchar_t c)
    {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
               (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7);
    }

    // A word of the list starts a word of the text (not inside one: «vence» in «convence», «trae» in «distrae»,
    // «get » in «target »; review 21-12). A conjugation or a plural still matches («traer», «mata» in «matan»).
    inline bool hasAny(const std::wstring& s, std::initializer_list<const wchar_t*> words)
    {
        for (const wchar_t* w : words)
        {
            for (size_t at = s.find(w); at != std::wstring::npos; at = s.find(w, at + 1))
            {
                if (at == 0 || !isLetter(s[at - 1]))
                {
                    return true;
                }
            }
        }
        return false;
    }

    // `s` already lower-cased by the caller (as lore.cpp's lower()).
    inline Kind classify(const std::wstring& s)
    {
        if (hasAny(s, {L"escolt", L"condúce", L"conduce", L"acompaña", L"llévanos", L"escort", L"lead "}))
        {
            return Kind::Escort;
        }
        if (hasAny(s, {L"mata", L"acaba con", L"destruye", L"elimina", L"derrota", L"vence", L"kill", L"destroy",
                       L"defeat", L"slay"}))
        {
            return Kind::Kill;
        }
        const bool fetch = hasAny(s, {L"trae", L"consígue", L"consigue", L"recupera", L"busca", L"encuentra", L"recoge",
                                      L"ve por", L"iré por", L"bring", L"find", L"fetch", L"retrieve", L"collect", L"get "});
        // A fight verb with its target («Busca al jefe y lucha contra él») decides over «busca»: the boss is to be fought,
        // not carried (review 21-12, R4). The bare nouns stay weak (15054: «preparar un combate»).
        if (fetch && hasAny(s, {L"lucha contra", L"lucha con ", L"combate contra", L"pelea contra", L"luchar ", L"combatir ",
                                L"pelear ", L"fight against", L"fight the ", L"fight him"}))
        {
            return Kind::Kill;
        }
        if (fetch)
        {
            return Kind::Fetch;
        }
        if (hasAny(s, {L"lucha", L"combate", L"pelea", L"fight", L"battle"}))
        {
            return Kind::Kill;  // only a fight noun: weak, after the fetch words
        }
        if (hasAny(s, {L"habla", L"informa", L"díselo", L"speak", L"talk", L"report", L"tell "}))
        {
            return Kind::Talk;
        }
        if (hasAny(s, {L"ve a", L"dirígete", L"viaja", L"go to", L"travel"}))
        {
            return Kind::Go;
        }
        return Kind::Unknown;
    }
} // namespace QuestKindRules
