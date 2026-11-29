#include <string>
#include <vector>

#include "check.h"
#include "core/i18n.h"

namespace {

using namespace bruma::core::i18n;

const Entry kSpanishEntries[] = {
    {L"Open", L"Abrir"},
    {L"{0} item|{0} items", L"{0} elemento|{0} elementos"},
    {L"Copied {0}", L"Se copió {0}"},
};
const Language kSpanish{L"es", L"Español", Plural::English, kSpanishEntries, 3};

const Entry kRussianEntries[] = {{L"{0} item|{0} items", L"{0} файл|{0} файла|{0} файлов"}};
const Language kRussian{L"ru", L"Русский", Plural::Russian, kRussianEntries, 1};

const Entry kJapaneseEntries[] = {{L"{0} item|{0} items", L"{0} 個の項目"}};
const Language kJapanese{L"ja", L"日本語", Plural::None, kJapaneseEntries, 1};

} // namespace

void RunI18nTests() {
    // English is the language the keys are written in: a text is its own translation.
    SetLanguage(L"en");
    CHECK(std::wstring(Tr(L"Open")) == L"Open");
    CHECK(std::wstring(TrMark(L"Go back")) == L"Go back");
    CHECK(CurrentCode() == L"en");
    CHECK(Languages().front().code == std::wstring(L"en")); // English stays first

    // A language that is not installed is English, and so is a key it has no text for.
    SetLanguage(L"xx");
    CHECK(CurrentCode() == L"en");
    Use(kSpanish);
    CHECK(CurrentCode() == L"es");
    CHECK(std::wstring(Tr(L"Open")) == L"Abrir");
    CHECK(std::wstring(Tr(L"Something new")) == L"Something new");

    // Placeholders: filled, left alone when there is no such argument, braces that are not one stay.
    CHECK(Format(Tr(L"Copied {0}"), {L"a.txt"}) == L"Se copió a.txt");
    CHECK(Format(L"{0} and {1}", {L"x", L"y"}) == L"x and y");
    CHECK(Format(L"{1} then {0}", {L"x", L"y"}) == L"y then x");
    CHECK(Format(L"{2} {x} { {0", {L"x", L"y"}) == L"{2} {x} { {0");
    CHECK(Format(L"", {}) == L"");

    // Plurals take the language's own rule.
    CHECK(TrN(1, L"{0} item|{0} items") == L"1 elemento");
    CHECK(TrN(0, L"{0} item|{0} items") == L"0 elementos");
    CHECK(TrN(5, L"{0} item|{0} items") == L"5 elementos");
    Use(kRussian);
    CHECK(TrN(1, L"{0} item|{0} items") == L"1 файл");
    CHECK(TrN(3, L"{0} item|{0} items") == L"3 файла");
    CHECK(TrN(5, L"{0} item|{0} items") == L"5 файлов");
    CHECK(TrN(11, L"{0} item|{0} items") == L"11 файлов");
    CHECK(TrN(21, L"{0} item|{0} items") == L"21 файл");
    CHECK(TrN(112, L"{0} item|{0} items") == L"112 файлов");
    Use(kJapanese);
    CHECK(TrN(1, L"{0} item|{0} items") == L"1 個の項目");
    CHECK(TrN(7, L"{0} item|{0} items") == L"7 個の項目");
    CHECK(PluralForm(Plural::French, 0) == 0 && PluralForm(Plural::French, 1) == 0 && PluralForm(Plural::French, 2) == 1);
    CHECK(PluralForms(Plural::Russian) == 3 && PluralForms(Plural::None) == 1 && PluralForms(Plural::English) == 2);

    // In English a plural key is its own two forms, and a missing translation falls back to them.
    SetLanguage(L"en");
    CHECK(TrN(1, L"{0} item|{0} items") == L"1 item");
    CHECK(TrN(2, L"{0} item|{0} items") == L"2 items");
    Use(kSpanish);
    CHECK(TrN(1, L"{0} file|{0} files") == L"1 file"); // no Spanish text: English, by the English rule
    SetLanguage(L"en");

    // Which language "system" gives, against a list that has the shapes that matter.
    const auto lang = [](const wchar_t* code) { return Language{code, code, Plural::English, nullptr, 0}; };
    const std::vector<Language> have = {lang(L"en"), lang(L"es"), lang(L"pt-BR"), lang(L"zh-Hans"), lang(L"zh-Hant"), lang(L"fr")};
    const auto pick = [&](const char* setting, std::vector<std::wstring> system) { return Resolve(setting, system, have); };
    CHECK(pick("system", {}) == L"en");
    CHECK(pick("", {L"es-CO"}) == L"es");                     // a region we have no text for: the language
    CHECK(pick("system", {L"es-ES", L"fr"}) == L"es");        // the first of the system's list that we have
    CHECK(pick("system", {L"de-DE", L"fr-CA"}) == L"fr");     // skips what we lack
    CHECK(pick("system", {L"de-DE", L"it"}) == L"en");        // nothing we have: English
    CHECK(pick("system", {L"pt-BR"}) == L"pt-BR");            // exact tag
    CHECK(pick("system", {L"pt-PT"}) == L"pt-BR");            // the only Portuguese we have
    CHECK(pick("system", {L"zh-CN"}) == L"zh-Hans");
    CHECK(pick("system", {L"zh-SG"}) == L"zh-Hans");
    CHECK(pick("system", {L"zh-Hans-CN"}) == L"zh-Hans");
    CHECK(pick("system", {L"zh-TW"}) == L"zh-Hant");
    CHECK(pick("system", {L"zh-HK"}) == L"zh-Hant");
    CHECK(pick("system", {L"zh-Hant-TW"}) == L"zh-Hant");
    CHECK(pick("system", {L"ES_ar"}) == L"es");               // case and an underscore do not matter
    CHECK(pick("system", {L"", L"fr"}) == L"fr");             // an empty tag is skipped
    CHECK(pick("fr", {L"es"}) == L"fr");                      // a chosen language wins over the system's
    CHECK(pick("FR", {L"es"}) == L"fr");
    CHECK(pick("tlh", {L"es"}) == L"es");                     // a chosen one we do not have follows the system
    CHECK(pick("tlh", {L"de"}) == L"en");
    const std::vector<Language> noHant = {lang(L"en"), lang(L"zh-Hans")};
    CHECK(Resolve("system", {L"zh-TW", L"en"}, noHant) == L"en"); // Traditional is not a stand-in for Simplified
    CHECK(Resolve("system", {L"fr"}) == L"fr");               // the real list has French
    CHECK(Resolve("system", {L"tlh"}) == L"en");              // and falls back to English for a language it lacks
    CHECK(Find(L"EN") != nullptr && Find(L"en-us") == nullptr);
}
