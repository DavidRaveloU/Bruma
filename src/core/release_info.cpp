#include "core/release_info.h"

#include "core/lyrics.h"

#include <cstdlib>
#include <map>
#include <memory>
#include <vector>

namespace bruma::core {

namespace {

// A small, strict JSON reader: just enough to walk a release without picking keys out of the
// raw text (an "assets" array has its own "name" keys).
struct Value {
    enum class Kind { Null, Bool, Number, String, Array, Object } kind = Kind::Null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Value> items;
    std::map<std::string, Value> fields;

    const Value* Find(const std::string& key) const {
        if (kind != Kind::Object) return nullptr;
        const auto it = fields.find(key);
        return it == fields.end() ? nullptr : &it->second;
    }
    const std::string* String(const std::string& key) const {
        const Value* v = Find(key);
        return v && v->kind == Kind::String ? &v->text : nullptr;
    }
    bool Bool(const std::string& key) const {
        const Value* v = Find(key);
        return v && v->kind == Kind::Bool && v->boolean;
    }
};

constexpr int kMaxDepth = 16;

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    bool Parse(Value& out) {
        if (!Read(out, 0)) return false;
        Space();
        return at_ == s_.size();
    }

private:
    void Space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\n' || s_[at_] == '\r')) ++at_;
    }
    bool Word(std::string_view word) {
        if (s_.substr(at_, word.size()) != word) return false;
        at_ += word.size();
        return true;
    }

    static void AppendUtf8(std::string& out, unsigned code) {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    bool Hex4(unsigned& out) {
        if (at_ + 4 > s_.size()) return false;
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[at_ + i];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        at_ += 4;
        out = value;
        return true;
    }

    bool String(std::string& out) {
        if (at_ >= s_.size() || s_[at_] != '"') return false;
        ++at_;
        while (at_ < s_.size()) {
            const char c = s_[at_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= s_.size()) return false;
            const char e = s_[at_++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned code = 0;
                if (!Hex4(code)) return false;
                if (code >= 0xD800 && code < 0xDC00) { // a surrogate pair
                    unsigned low = 0;
                    if (!Word("\\u") || !Hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                }
                AppendUtf8(out, code);
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    bool Read(Value& out, int depth) {
        if (depth > kMaxDepth) return false;
        Space();
        if (at_ >= s_.size()) return false;
        const char c = s_[at_];
        if (c == '{') {
            ++at_;
            out.kind = Value::Kind::Object;
            Space();
            if (at_ < s_.size() && s_[at_] == '}') return ++at_, true;
            for (;;) {
                Space();
                std::string key;
                if (!String(key)) return false;
                Space();
                if (at_ >= s_.size() || s_[at_++] != ':') return false;
                if (!Read(out.fields[key], depth + 1)) return false;
                Space();
                if (at_ >= s_.size()) return false;
                const char next = s_[at_++];
                if (next == '}') return true;
                if (next != ',') return false;
            }
        }
        if (c == '[') {
            ++at_;
            out.kind = Value::Kind::Array;
            Space();
            if (at_ < s_.size() && s_[at_] == ']') return ++at_, true;
            for (;;) {
                out.items.emplace_back();
                if (!Read(out.items.back(), depth + 1)) return false;
                Space();
                if (at_ >= s_.size()) return false;
                const char next = s_[at_++];
                if (next == ']') return true;
                if (next != ',') return false;
            }
        }
        if (c == '"') {
            out.kind = Value::Kind::String;
            return String(out.text);
        }
        if (Word("true")) return out.kind = Value::Kind::Bool, out.boolean = true, true;
        if (Word("false")) return out.kind = Value::Kind::Bool, true;
        if (Word("null")) return true;
        // A number: only its value matters (asset sizes).
        const size_t start = at_;
        if (s_[at_] == '-') ++at_;
        while (at_ < s_.size() && ((s_[at_] >= '0' && s_[at_] <= '9') || s_[at_] == '.' || s_[at_] == 'e' ||
                                   s_[at_] == 'E' || s_[at_] == '+' || s_[at_] == '-')) {
            ++at_;
        }
        if (at_ == start) return false;
        out.kind = Value::Kind::Number;
        out.number = std::strtod(std::string(s_.substr(start, at_ - start)).c_str(), nullptr);
        return true;
    }

    std::string_view s_;
    size_t at_ = 0;
};

bool StartsWith(const std::string& text, std::string_view prefix) { return text.compare(0, prefix.size(), prefix) == 0; }

// "Bruma-<something>.zip", and only a file name: it is used as one on disk.
bool IsBrumaZip(const std::string& name) {
    if (name.find_first_of("\\/:") != std::string::npos || name.find("..") != std::string::npos) return false;
    return name.size() > 10 && StartsWith(name, "Bruma-") && name.compare(name.size() - 4, 4, ".zip") == 0;
}

} // namespace

std::string NormaliseSha256(std::string_view text) {
    constexpr std::string_view prefix = "sha256:";
    if (text.substr(0, prefix.size()) == prefix) text.remove_prefix(prefix.size());
    if (text.size() != 64) return {};
    std::string out;
    for (const char c : text) {
        if (c >= '0' && c <= '9') out += c;
        else if (c >= 'a' && c <= 'f') out += c;
        else if (c >= 'A' && c <= 'F') out += static_cast<char>(c - 'A' + 'a');
        else return {};
    }
    return out;
}

bool ParseRelease(std::string_view json, ReleaseInfo& out) {
    Value root;
    if (!Reader(json).Parse(root) || root.kind != Value::Kind::Object) return false;
    const std::string* tag = root.String("tag_name");
    if (!tag || tag->empty() || root.Bool("draft") || root.Bool("prerelease")) return false;

    const Value* assets = root.Find("assets");
    if (!assets || assets->kind != Value::Kind::Array) return false;
    for (const Value& asset : assets->items) {
        const std::string* name = asset.String("name");
        const std::string* url = asset.String("browser_download_url");
        if (!name || !url || !IsBrumaZip(*name)) continue;
        // Only a download from GitHub itself is followed.
        if (!StartsWith(*url, "https://github.com/")) continue;

        ReleaseInfo info;
        info.tag = *tag;
        if (const std::string* body = root.String("body")) info.notes = *body;
        info.assetName = *name;
        info.assetUrl = *url;
        if (const std::string* digest = asset.String("digest")) info.sha256 = NormaliseSha256(*digest);
        if (const Value* size = asset.Find("size"); size && size->kind == Value::Kind::Number && size->number > 0) {
            info.assetSize = static_cast<long long>(size->number);
        }
        out = std::move(info);
        return true;
    }
    return false;
}

std::vector<std::wstring> ReleaseNoteLines(std::string_view notes) {
    std::vector<std::wstring> lines;
    size_t at = 0;
    while (at <= notes.size()) {
        size_t end = notes.find('\n', at);
        if (end == std::string_view::npos) end = notes.size();
        std::string line(notes.substr(at, end - at));
        at = end + 1;
        const auto blank = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r'; };
        while (!line.empty() && blank(line.back())) line.pop_back();
        while (!line.empty() && blank(line.front())) line.erase(0, 1);
        // Markdown marks: headings, bullets, bold and code.
        while (!line.empty() && line[0] == '#') line.erase(0, 1);
        while (!line.empty() && line[0] == ' ') line.erase(0, 1); // the space after the #
        const bool bullet = line.size() > 1 && (line[0] == '-' || line[0] == '*') && line[1] == ' ';
        if (bullet) line = "\xE2\x80\xA2" + line.substr(1);
        for (const std::string_view mark : {"**", "__", "`"}) {
            for (size_t p = line.find(mark); p != std::string::npos; p = line.find(mark, p)) line.erase(p, mark.size());
        }
        if (line.empty() && (lines.empty() || lines.back().empty())) continue; // no leading or doubled blank lines
        lines.push_back(Utf8ToWide(line));
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    return lines;
}

} // namespace bruma::core
