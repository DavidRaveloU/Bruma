#include "core/i18n.h"

#include <atomic>
#include <cwctype>
#include <memory>
#include <unordered_map>

namespace bruma::core::i18n {
namespace {

struct Catalog {
    Language language{};
    std::unordered_map<std::wstring_view, const wchar_t*> texts;
};

// Catalogs are never freed: a language is picked a handful of times in a run, and a reader on another
// thread may still hold the old one.
std::atomic<const Catalog*> gCatalog{nullptr};

std::wstring Lower(std::wstring_view text) {
    std::wstring out(text);
    for (wchar_t& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

std::vector<std::wstring> Split(std::wstring_view text, wchar_t separator) {
    std::vector<std::wstring> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find(separator, start);
        parts.emplace_back(text.substr(start, end == std::wstring_view::npos ? end : end - start));
        if (end == std::wstring_view::npos) return parts;
        start = end + 1;
    }
}

bool Has(const std::vector<std::wstring>& parts, std::size_t from, const wchar_t* subtag) {
    for (std::size_t i = from; i < parts.size(); ++i) {
        if (parts[i] == subtag) return true;
    }
    return false;
}

const Language* FindIn(const std::vector<Language>& available, std::wstring_view code) {
    const std::wstring wanted = Lower(code);
    for (const Language& language : available) {
        if (Lower(language.code) == wanted) return &language;
    }
    return nullptr;
}

// The language we have for one tag of the system's list, or null.
const Language* Match(const std::vector<Language>& available, const std::wstring& tag) {
    std::wstring normal = Lower(tag);
    for (wchar_t& c : normal) {
        if (c == L'_') c = L'-';
    }
    const std::vector<std::wstring> parts = Split(normal, L'-');
    const std::wstring& base = parts[0];
    if (base == L"zh") { // Chinese is told apart by script, and Traditional is not a stand-in for Simplified
        const bool traditional = Has(parts, 1, L"hant") || (!Has(parts, 1, L"hans") && (Has(parts, 1, L"tw") || Has(parts, 1, L"hk") || Has(parts, 1, L"mo")));
        return FindIn(available, traditional ? L"zh-hant" : L"zh-hans");
    }
    for (std::size_t keep = parts.size(); keep >= 1; --keep) { // "pt-br-x" -> "pt-br" -> "pt"
        std::wstring prefix = parts[0];
        for (std::size_t i = 1; i < keep; ++i) prefix += L"-" + parts[i];
        if (const Language* found = FindIn(available, prefix)) return found;
    }
    for (const Language& language : available) { // "pt-PT" has no entry of its own: take the Portuguese we have
        if (Split(Lower(language.code), L'-')[0] == base) return &language;
    }
    return nullptr;
}

const Language& English() { return Languages().front(); }

} // namespace

int PluralForms(Plural rule) {
    switch (rule) {
    case Plural::None: return 1;
    case Plural::Russian: return 3;
    default: return 2;
    }
}

int PluralForm(Plural rule, long long n) {
    if (n < 0) n = -n;
    switch (rule) {
    case Plural::English: return n == 1 ? 0 : 1;
    case Plural::French: return n <= 1 ? 0 : 1;
    case Plural::None: return 0;
    case Plural::Russian:
        if (n % 10 == 1 && n % 100 != 11) return 0;
        if (n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14)) return 1;
        return 2;
    }
    return 0;
}

const Language* Find(std::wstring_view code) { return FindIn(Languages(), code); }

std::wstring Resolve(std::string_view setting, const std::vector<std::wstring>& preferred, const std::vector<Language>& available) {
    if (!setting.empty() && setting != "system") {
        if (const Language* chosen = FindIn(available, std::wstring(setting.begin(), setting.end()))) return chosen->code;
    }
    for (const std::wstring& tag : preferred) {
        if (tag.empty()) continue;
        if (const Language* found = Match(available, tag)) return found->code;
    }
    return L"en";
}

std::wstring Resolve(std::string_view setting, const std::vector<std::wstring>& preferred) {
    return Resolve(setting, preferred, Languages());
}

void Use(const Language& language) {
    auto catalog = std::make_unique<Catalog>();
    catalog->language = language;
    for (std::size_t i = 0; i < language.count; ++i) catalog->texts.emplace(language.entries[i].key, language.entries[i].text);
    gCatalog.store(catalog.release()); // see gCatalog: the old one stays
}

void SetLanguage(std::wstring_view code) {
    const Language* language = Find(code);
    Use(language ? *language : English());
}

std::wstring_view CurrentCode() {
    const Catalog* catalog = gCatalog.load();
    return catalog ? catalog->language.code : English().code;
}

const wchar_t* Tr(const wchar_t* key) {
    const Catalog* catalog = gCatalog.load();
    if (!catalog) return key;
    const auto found = catalog->texts.find(key);
    return found == catalog->texts.end() ? key : found->second;
}

std::wstring Format(std::wstring_view pattern, std::initializer_list<std::wstring_view> args) {
    std::wstring out;
    out.reserve(pattern.size() + 8);
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == L'{' && i + 2 < pattern.size() && pattern[i + 1] >= L'0' && pattern[i + 1] <= L'9' && pattern[i + 2] == L'}') {
            const std::size_t index = static_cast<std::size_t>(pattern[i + 1] - L'0');
            if (index < args.size()) {
                out += *(args.begin() + index);
                i += 2;
                continue;
            }
        }
        out += pattern[i];
    }
    return out;
}

std::wstring TrN(long long n, const wchar_t* key) {
    const Catalog* catalog = gCatalog.load();
    const wchar_t* text = key;
    Plural rule = Plural::English; // the key's own forms are English
    if (catalog) {
        if (const auto found = catalog->texts.find(key); found != catalog->texts.end()) {
            text = found->second;
            rule = catalog->language.plural;
        }
    }
    const std::vector<std::wstring> forms = Split(text, L'|');
    std::size_t index = static_cast<std::size_t>(PluralForm(rule, n));
    if (index >= forms.size()) index = forms.size() - 1;
    return Format(forms[index], {std::to_wstring(n)});
}

} // namespace bruma::core::i18n
