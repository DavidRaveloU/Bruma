#pragma once
#include <cstddef>
#include <string>

namespace bruma::core {

// The pure half of saving the song that is playing to a Spotify library: the sign-in with
// PKCE (no client secret), the shapes of the web API's questions and answers. The network
// and the browser live in platform/spotify.

// Whether a media session id belongs to the Spotify desktop app ("Spotify.exe", or the
// store build's "SpotifyAB.SpotifyMusic_...!Spotify").
bool IsSpotifySource(const std::wstring& sourceId);

// base64url without padding, as PKCE wants for the challenge.
std::string Base64Url(const unsigned char* data, size_t size);

// Percent-encodes UTF-8 text as a query component; and the reverse (also "+" as a space).
std::string UrlEncode(const std::string& text);
std::string UrlDecode(const std::string& text);

// The page the user signs in on. `challenge` is the PKCE S256 challenge of the verifier.
std::string BuildAuthorizeUrl(const std::string& clientId, const std::string& redirectUri,
                              const std::string& challenge, const std::string& state);

// What the browser sent back to the loopback listener: the first line of its request,
// "GET /callback?code=...&state=... HTTP/1.1". False when it is not that (a favicon request,
// say); `error` is set when the user said no.
struct SpotifyCallback {
    std::string code;
    std::string state;
    std::string error;
};
bool ParseCallbackRequest(const std::string& request, SpotifyCallback& out);

// The token endpoint's answer. `refresh` is empty when the reply did not carry a new one.
struct SpotifyTokens {
    std::string access;
    std::string refresh;
    int expiresInSeconds = 0;

    bool ok() const { return !access.empty(); }
};
SpotifyTokens ParseTokenReply(const std::string& body);

// The first track URI ("spotify:track:...") in an answer, or empty. Albums and artists have
// their own URIs, so only a track one counts.
std::string ExtractTrackUri(const std::string& body);

// The request path that looks a song up by title and artist.
std::string TrackSearchPath(const std::string& title, const std::string& artist);

// The first answer of "is this saved", `[true]` or `[false]`: 1, 0, or -1 when it is neither.
int ParseContains(const std::string& body);

} // namespace bruma::core
