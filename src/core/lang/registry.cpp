#include "core/i18n.h"

namespace bruma::core::i18n {

// To add a language: write lang/<code>.cpp (the Entry table, see lang/README.md), declare it below, list it in
// `all`, and add the file to CMakeLists.txt. Nothing else knows which languages exist.
//
//   extern const Language kSpanish;

extern const Language kSpanish;
extern const Language kFrench;
extern const Language kGerman;
extern const Language kPortugueseBrazil;
extern const Language kItalian;
extern const Language kJapanese;
extern const Language kChineseSimplified;
extern const Language kKorean;
extern const Language kRussian;

const std::vector<Language>& Languages() {
    // English is the language the keys are written in, so it has no table; it must stay first.
    static const Language kEnglish{L"en", L"English", Plural::English, nullptr, 0};
    static const std::vector<Language> all = {
        kEnglish,
        kSpanish,
        kFrench,
        kGerman,
        kPortugueseBrazil,
        kItalian,
        kJapanese,
        kChineseSimplified,
        kKorean,
        kRussian,
    };
    return all;
}

} // namespace bruma::core::i18n
