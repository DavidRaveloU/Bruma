#include "core/spotify.h"

#include <cwctype>

namespace bruma::core {

namespace {

constexpr char kScopes[] = "user-library-read user-library-modify user-read-currently-playing";

bool IsHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

// The value of `"key": ...` in a flat piece of JSON, strings unquoted and numbers as written.
std::string JsonField(const std::string& body, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t at = body.find(needle);
    if (at == std::string::npos) return {};
    at = body.find(':', at + needle.size());
    if (at == std::string::npos) return {};
    ++at;
    while (at < body.size() && (body[at] == ' ' || body[at] == '\n' || body[at] == '\r' || body[at] == '\t')) ++at;
    if (at >= body.size()) return {};
    std::string value;
    if (body[at] == '"') {
        for (++at; at < body.size() && body[at] != '"'; ++at) {
            if (body[at] == '\\' && at + 1 < body.size()) ++at;
            value.push_back(body[at]);
        }
    } else {
        while (at < body.size() && body[at] != ',' && body[at] != '}' && body[at] != ' ') value.push_back(body[at++]);
    }
    return value;
}

} // namespace

bool IsSpotifySource(const std::wstring& sourceId) {
    static const wchar_t kName[] = L"spotify";
    if (sourceId.size() < 7) return false;
    for (size_t i = 0; i < 7; ++i) {
        if (static_cast<wchar_t>(std::towlower(sourceId[i])) != kName[i]) return false;
    }
    return true;
}

std::string Base64Url(const unsigned char* data, size_t size) {
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < size; i += 3) {
        const unsigned value = (static_cast<unsigned>(data[i]) << 16) |
                               (i + 1 < size ? static_cast<unsigned>(data[i + 1]) << 8 : 0u) |
                               (i + 2 < size ? static_cast<unsigned>(data[i + 2]) : 0u);
        out.push_back(kAlphabet[(value >> 18) & 63]);
        out.push_back(kAlphabet[(value >> 12) & 63]);
        if (i + 1 < size) out.push_back(kAlphabet[(value >> 6) & 63]);
        if (i + 2 < size) out.push_back(kAlphabet[value & 63]);
    }
    return out;
}

std::string UrlEncode(const std::string& text) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        const bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                          c == '-' || c == '_' || c == '.' || c == '~';
        if (safe) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 15]);
        }
    }
    return out;
}

std::string UrlDecode(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '+') {
            out.push_back(' ');
        } else if (text[i] == '%' && i + 2 < text.size() && IsHex(text[i + 1]) && IsHex(text[i + 2])) {
            out.push_back(static_cast<char>(HexValue(text[i + 1]) * 16 + HexValue(text[i + 2])));
            i += 2;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string BuildAuthorizeUrl(const std::string& clientId, const std::string& redirectUri,
                              const std::string& challenge, const std::string& state) {
    return "https://accounts.spotify.com/authorize?client_id=" + UrlEncode(clientId) +
           "&response_type=code&redirect_uri=" + UrlEncode(redirectUri) +
           "&code_challenge_method=S256&code_challenge=" + challenge + "&state=" + UrlEncode(state) +
           "&scope=" + UrlEncode(kScopes);
}

bool ParseCallbackRequest(const std::string& request, SpotifyCallback& out) {
    out = {};
    const std::string prefix = "GET /callback?";
    if (request.compare(0, prefix.size(), prefix) != 0) return false;
    const size_t end = request.find_first_of(" \r\n", prefix.size());
    const std::string query = request.substr(prefix.size(), end == std::string::npos ? std::string::npos
                                                                                       : end - prefix.size());
    size_t at = 0;
    while (at <= query.size()) {
        size_t amp = query.find('&', at);
        if (amp == std::string::npos) amp = query.size();
        const std::string pair = query.substr(at, amp - at);
        const size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            const std::string name = pair.substr(0, eq);
            const std::string value = UrlDecode(pair.substr(eq + 1));
            if (name == "code") out.code = value;
            if (name == "state") out.state = value;
            if (name == "error") out.error = value;
        }
        at = amp + 1;
    }
    return !out.code.empty() || !out.error.empty();
}

SpotifyTokens ParseTokenReply(const std::string& body) {
    SpotifyTokens tokens;
    tokens.access = JsonField(body, "access_token");
    tokens.refresh = JsonField(body, "refresh_token");
    const std::string expires = JsonField(body, "expires_in");
    for (const char c : expires) {
        if (c < '0' || c > '9') {
            tokens.expiresInSeconds = 0;
            break;
        }
        tokens.expiresInSeconds = tokens.expiresInSeconds * 10 + (c - '0');
    }
    return tokens;
}

std::string ExtractTrackUri(const std::string& body) {
    static const std::string kPrefix = "spotify:track:";
    const size_t at = body.find(kPrefix);
    if (at == std::string::npos) return {};
    size_t end = at + kPrefix.size();
    while (end < body.size() && ((body[end] >= '0' && body[end] <= '9') || (body[end] >= 'a' && body[end] <= 'z') ||
                                 (body[end] >= 'A' && body[end] <= 'Z'))) {
        ++end;
    }
    return end > at + kPrefix.size() ? body.substr(at, end - at) : std::string();
}

std::string TrackSearchPath(const std::string& title, const std::string& artist) {
    std::string query = "track:" + title;
    if (!artist.empty()) query += " artist:" + artist;
    return "/v1/search?type=track&limit=1&q=" + UrlEncode(query);
}

int ParseContains(const std::string& body) {
    const size_t open = body.find('[');
    if (open == std::string::npos) return -1;
    size_t at = open + 1;
    while (at < body.size() && (body[at] == ' ' || body[at] == '\n' || body[at] == '\r')) ++at;
    if (body.compare(at, 4, "true") == 0) return 1;
    if (body.compare(at, 5, "false") == 0) return 0;
    return -1;
}

} // namespace bruma::core
