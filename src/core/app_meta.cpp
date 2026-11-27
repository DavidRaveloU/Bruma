#include "core/app_meta.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {

namespace {

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

bool StartsWith(const std::wstring& text, const std::wstring& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::wstring& text, const std::wstring& suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::wstring Trim(std::wstring text) {
    const auto notSpace = [](wchar_t c) { return !std::iswspace(c); };
    text.erase(text.begin(), std::find_if(text.begin(), text.end(), notSpace));
    text.erase(std::find_if(text.rbegin(), text.rend(), notSpace).base(), text.end());
    return text;
}

// A path as a shortcut stores it: maybe quoted, maybe padded.
std::wstring Unquote(std::wstring text) {
    text = Trim(std::move(text));
    if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') text = text.substr(1, text.size() - 2);
    return text;
}

std::wstring FileName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring Unescape(std::wstring text) {
    const std::pair<const wchar_t*, wchar_t> entities[] = {
        {L"&quot;", L'"'}, {L"&apos;", L'\''}, {L"&lt;", L'<'}, {L"&gt;", L'>'}, {L"&amp;", L'&'}};
    for (const auto& [entity, plain] : entities) {
        const std::wstring from = entity;
        for (size_t at = text.find(from); at != std::wstring::npos; at = text.find(from, at + 1)) {
            text.replace(at, from.size(), 1, plain);
        }
    }
    return text;
}

// The value of `name="..."` inside one tag. The name must start after whitespace, so "Logo" does
// not match inside "Square44x44Logo".
std::wstring Attr(const std::wstring& tag, const std::wstring& name) {
    const std::wstring key = name + L"=";
    for (size_t at = tag.find(key); at != std::wstring::npos; at = tag.find(key, at + key.size())) {
        if (at == 0 || !std::iswspace(tag[at - 1])) continue;
        const size_t quote = at + key.size();
        if (quote >= tag.size() || (tag[quote] != L'"' && tag[quote] != L'\'')) continue;
        const size_t end = tag.find(tag[quote], quote + 1);
        if (end != std::wstring::npos) return Unescape(tag.substr(quote + 1, end - quote - 1));
    }
    return {};
}

// The tag that starts at `open` (a '<'), through its '>'.
std::wstring TagFrom(const std::wstring& xml, size_t open) {
    const size_t close = xml.find(L'>', open);
    return xml.substr(open, close == std::wstring::npos ? std::wstring::npos : close - open + 1);
}

// The number right after `key` in `text`, or -1.
int NumberAfter(const std::wstring& text, const std::wstring& key) {
    const size_t at = text.find(key);
    if (at == std::wstring::npos) return -1;
    int value = -1;
    for (size_t i = at + key.size(); i < text.size() && text[i] >= L'0' && text[i] <= L'9'; ++i) {
        value = (value < 0 ? 0 : value * 10) + (text[i] - L'0');
        if (value > 100000) break;
    }
    return value;
}

bool EndsWithDocument(const std::wstring& lowered) {
    for (const wchar_t* ext : {L".url", L".chm", L".htm", L".html", L".mht", L".txt", L".rtf", L".pdf"}) {
        if (EndsWith(lowered, ext)) return true;
    }
    return false;
}

// "readme", "read me": the word, not a prefix of a longer one ("readmemore").
bool StartsWithWord(const std::wstring& lowered, const std::wstring& word) {
    if (!StartsWith(lowered, word)) return false;
    return lowered.size() == word.size() || !std::iswalnum(lowered[word.size()]);
}

bool IsUninstallerExeName(const std::wstring& exe) {
    for (const wchar_t* prefix : {L"uninstall", L"uninst", L"unins0", L"unwise"}) {
        if (StartsWith(exe, prefix)) return true;
    }
    return false;
}

} // namespace

bool IsPackagedId(const std::wstring& id) {
    return id.find(L'!') != std::wstring::npos && id.find_first_of(L"\\/:") == std::wstring::npos;
}

ManifestVisuals ParseManifest(const std::wstring& xml, const std::wstring& appId) {
    ManifestVisuals out;

    // The <Application> blocks, not <Applications>.
    struct Block {
        size_t begin;
        size_t end;
        std::wstring id;
    };
    std::vector<Block> blocks;
    const std::wstring open = L"<Application";
    for (size_t at = xml.find(open); at != std::wstring::npos; at = xml.find(open, at + open.size())) {
        const size_t after = at + open.size();
        if (after >= xml.size() || !std::iswspace(xml[after])) continue;
        Block block{at, xml.size(), Attr(TagFrom(xml, at), L"Id")};
        const size_t closing = xml.find(L"</Application>", at);
        if (closing != std::wstring::npos) block.end = closing;
        blocks.push_back(std::move(block));
    }
    if (blocks.empty()) return out;

    const Block* chosen = &blocks.front();
    const std::wstring wanted = Lower(appId);
    for (const Block& block : blocks) {
        if (!wanted.empty() && Lower(block.id) == wanted) {
            chosen = &block;
            break;
        }
    }

    const std::wstring body = xml.substr(chosen->begin, chosen->end - chosen->begin);
    for (size_t at = body.find(L"VisualElements"); at != std::wstring::npos; at = body.find(L"VisualElements", at + 1)) {
        const size_t open_ = body.rfind(L'<', at);
        if (open_ == std::wstring::npos || (open_ + 1 < body.size() && body[open_ + 1] == L'/')) continue;
        const std::wstring tag = TagFrom(body, open_);
        for (const wchar_t* name : {L"Square44x44Logo", L"Square150x150Logo", L"SmallLogo", L"Logo"}) {
            const std::wstring value = Attr(tag, name);
            if (!value.empty()) out.logos.push_back(value);
        }
        out.description = Attr(tag, L"Description");
        break;
    }
    return out;
}

int LogoNameScore(const std::wstring& fileName) {
    const std::wstring name = Lower(fileName);
    if (!EndsWith(name, L".png") && !EndsWith(name, L".jpg")) return -1000000;

    int score = 0;
    if (name.find(L"contrast-") != std::wstring::npos) score -= 1000;
    if (name.find(L"lightunplated") != std::wstring::npos) score += 300;
    else if (name.find(L"altform-unplated") != std::wstring::npos) score += 400;
    else if (name.find(L"altform-") != std::wstring::npos) score += 100;
    else score += 350;

    const int target = NumberAfter(name, L"targetsize-");
    if (target >= 0) {
        score += std::min(target, 256) / 8;
        if (target < 64) score -= 20;
    } else {
        const int scale = NumberAfter(name, L"scale-");
        if (scale >= 0) score += std::min(scale, 400) / 25;
    }
    return score;
}

std::wstring ResourceName(const std::wstring& text) {
    const std::wstring prefix = L"ms-resource:";
    if (text.size() <= prefix.size() || Lower(text.substr(0, prefix.size())) != prefix) return {};
    return text.substr(prefix.size());
}

bool IsUtilityShortcut(const std::wstring& name, const std::wstring& target, const std::wstring& args,
                       const std::wstring& id) {
    if (IsPackagedId(id)) return false;
    const std::wstring lowName = Lower(Trim(name));
    const std::wstring lowTarget = Lower(Unquote(target));
    const std::wstring lowArgs = Lower(Unquote(args));

    // A shortcut that opens a document or a web link is not a program.
    if (EndsWithDocument(Lower(id)) || EndsWithDocument(lowTarget) || EndsWithDocument(lowArgs)) return true;
    if (StartsWith(lowTarget, L"http://") || StartsWith(lowTarget, L"https://")) return true;
    for (const wchar_t* word : {L"readme", L"read me", L"release notes", L"leeme", L"notas de la version"}) {
        if (StartsWithWord(lowName, word)) return true;
    }

    if (!lowTarget.empty()) {
        const std::wstring exe = FileName(lowTarget);
        return exe == L"msiexec.exe" || IsUninstallerExeName(exe) || lowArgs.find(L"uninstall") != std::wstring::npos ||
               lowArgs.find(L"removeonly") != std::wstring::npos;
    }
    // Nothing known about the target: only an imperative name gives it away.
    return StartsWithWord(lowName, L"uninstall") || StartsWithWord(lowName, L"desinstalar");
}

} // namespace bruma::core
