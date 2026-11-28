#include "core/i18n.h"

namespace bruma::core::i18n {

// To add a language: write lang/<code>.cpp (the Entry table, see lang/README.md), declare it below, list it in
// `all`, and add the file to CMakeLists.txt. Nothing else knows which languages exist.
//
//   extern const Language kSpanish;

const std::vector<Language>& Languages() {
    // English is the language the keys are written in, so it has no table; it must stay first.
    static const Language kEnglish{L"en", L"English", Plural::English, nullptr, 0};
    static const std::vector<Language> all = {
        kEnglish,
    };
    return all;
}

} // namespace bruma::core::i18n
