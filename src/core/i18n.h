#pragma once
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace bruma::core::i18n {

// Every user-facing text is written once in English and looked up by that English text, so a missing
// translation shows English and never an empty label.
//
//   Tr(L"Open")                    the text now, in the current language
//   TrMark(L"Go back")             marks a literal in a static table; returns it unchanged. The place that
//                                  shows it calls Tr(var).
//   TrN(n, L"{0} item|{0} items")  one text per plural form, split by '|'; {0} is the number
//   Format(Tr(L"Copied {0}"), {x}) fills {0}, {1}... in a text
//
// A tool and a test read the keys straight out of the sources, so keep each key one plain literal.

// How a language counts: how many forms its plural texts have and which one a number takes.
enum class Plural {
    English, // 2 forms: 1, other (en, es, de, it, pt)
    French,  // 2 forms: 0 and 1, other (fr)
    None,    // 1 form (ja, zh, ko)
    Russian, // 3 forms: 1, 2-4, other (ru, uk)
};
int PluralForms(Plural rule);
int PluralForm(Plural rule, long long n);

struct Entry {
    const wchar_t* key;  // the English text
    const wchar_t* text; // its translation; plural texts hold one form per PluralForms, split by '|'
};

struct Language {
    const wchar_t* code;       // BCP 47, "es", "pt-BR", "zh-Hans"
    const wchar_t* nativeName; // shown in the language list, in that language: "Español"
    Plural plural;
    const Entry* entries;
    std::size_t count;
};

// Every language the program has, English first. One line per language, in lang/registry.cpp.
const std::vector<Language>& Languages();
const Language* Find(std::wstring_view code); // case-insensitive; null when there is none

// "system" (or empty) follows the system: the first of its preferred languages that we have, else English.
// A code we have is that language; one we do not have follows the system too.
std::wstring Resolve(std::string_view setting, const std::vector<std::wstring>& preferred);
std::wstring Resolve(std::string_view setting, const std::vector<std::wstring>& preferred, const std::vector<Language>& available);

// Makes a language the current one; an unknown code is English. Safe to call while other threads read.
void SetLanguage(std::wstring_view code);
void Use(const Language& language); // for a language that is not in the registry (tests)
std::wstring_view CurrentCode();

const wchar_t* Tr(const wchar_t* key);
inline constexpr const wchar_t* TrMark(const wchar_t* key) { return key; }
std::wstring TrN(long long n, const wchar_t* key);
std::wstring Format(std::wstring_view pattern, std::initializer_list<std::wstring_view> args);

} // namespace bruma::core::i18n
