#include "check.h"

#include "core/spotify.h"

using namespace bruma::core;

void RunSpotifyTests() {
    // Which sessions are Spotify, in either build and any case.
    CHECK(IsSpotifySource(L"Spotify.exe"));
    CHECK(IsSpotifySource(L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify"));
    CHECK(IsSpotifySource(L"spotify.exe"));
    CHECK(!IsSpotifySource(L"Helium.SS726HZ4YZ7OP5WFYCTIVQFP5Y"));
    CHECK(!IsSpotifySource(L"Spot"));
    CHECK(!IsSpotifySource(L""));

    // base64url without padding: the RFC 4648 vectors, with the URL alphabet.
    const unsigned char bytes[] = {'f', 'o', 'o', 'b', 'a', 'r'};
    CHECK(Base64Url(bytes, 0) == "");
    CHECK(Base64Url(bytes, 1) == "Zg");
    CHECK(Base64Url(bytes, 2) == "Zm8");
    CHECK(Base64Url(bytes, 3) == "Zm9v");
    CHECK(Base64Url(bytes, 6) == "Zm9vYmFy");
    const unsigned char high[] = {0xFB, 0xFF, 0xFE};
    CHECK(Base64Url(high, 3) == "-__-");

    // Percent-encoding round-trips, spaces included, and keeps UTF-8 bytes whole.
    CHECK(UrlEncode("a b&c=d/é") == "a%20b%26c%3Dd%2F%C3%A9");
    CHECK(UrlDecode("a%20b%26c%3Dd%2F%C3%A9") == "a b&c=d/\xC3\xA9");
    CHECK(UrlDecode("a+b") == "a b");
    CHECK(UrlDecode("100%") == "100%");
    CHECK(UrlDecode(UrlEncode("Mora x Bad Bunny: Sech?")) == "Mora x Bad Bunny: Sech?");

    // The sign-in page asks for PKCE and the three scopes, and carries the state back.
    const std::string url = BuildAuthorizeUrl("abc123", "http://127.0.0.1:43821/callback", "CHAL", "st 1");
    CHECK(url.rfind("https://accounts.spotify.com/authorize?", 0) == 0);
    CHECK(url.find("client_id=abc123") != std::string::npos);
    CHECK(url.find("response_type=code") != std::string::npos);
    CHECK(url.find("redirect_uri=http%3A%2F%2F127.0.0.1%3A43821%2Fcallback") != std::string::npos);
    CHECK(url.find("code_challenge_method=S256&code_challenge=CHAL") != std::string::npos);
    CHECK(url.find("state=st%201") != std::string::npos);
    CHECK(url.find("user-library-modify") != std::string::npos);
    CHECK(url.find("user-library-read") != std::string::npos);

    // What the browser comes back with: the code and state, or the user's refusal; nothing
    // else (a favicon request, a stray path) counts.
    SpotifyCallback callback;
    CHECK(ParseCallbackRequest("GET /callback?code=AQD%2Fx&state=st%201 HTTP/1.1\r\nHost: 127.0.0.1\r\n", callback));
    CHECK(callback.code == "AQD/x" && callback.state == "st 1" && callback.error.empty());
    CHECK(ParseCallbackRequest("GET /callback?error=access_denied&state=s HTTP/1.1\r\n", callback));
    CHECK(callback.error == "access_denied" && callback.code.empty());
    CHECK(!ParseCallbackRequest("GET /favicon.ico HTTP/1.1\r\n", callback));
    CHECK(!ParseCallbackRequest("GET /callback? HTTP/1.1\r\n", callback));
    CHECK(!ParseCallbackRequest("POST /callback?code=x HTTP/1.1\r\n", callback));
    CHECK(!ParseCallbackRequest("", callback));

    // Tokens out of the token endpoint's JSON, with or without a new refresh token.
    SpotifyTokens tokens = ParseTokenReply(
        "{\"access_token\":\"BQ.abc\",\"token_type\":\"Bearer\",\"expires_in\":3600,"
        "\"refresh_token\":\"AQ.def\",\"scope\":\"user-library-read\"}");
    CHECK(tokens.ok() && tokens.access == "BQ.abc" && tokens.refresh == "AQ.def" && tokens.expiresInSeconds == 3600);
    tokens = ParseTokenReply("{\"access_token\": \"BQ.x\", \"expires_in\": 60}");
    CHECK(tokens.ok() && tokens.refresh.empty() && tokens.expiresInSeconds == 60);
    CHECK(!ParseTokenReply("{\"error\":\"invalid_grant\"}").ok());
    CHECK(!ParseTokenReply("").ok());

    // The first track URI, skipping the album's and the artists'; none for an episode.
    CHECK(ExtractTrackUri("{\"item\":{\"album\":{\"uri\":\"spotify:album:1AAA\"},"
                          "\"uri\":\"spotify:track:4uLU6hMCjMI75M1A2tKUQC\"}}") == "spotify:track:4uLU6hMCjMI75M1A2tKUQC");
    CHECK(ExtractTrackUri("{\"item\":{\"uri\":\"spotify:episode:abc\"}}").empty());
    CHECK(ExtractTrackUri("").empty());
    CHECK(ExtractTrackUri("spotify:track:").empty());

    // The search path puts the title and artist in one encoded query.
    CHECK(TrackSearchPath("RATHER LIE", "Playboi Carti") ==
          "/v1/search?type=track&limit=1&q=track%3ARATHER%20LIE%20artist%3APlayboi%20Carti");
    CHECK(TrackSearchPath("Solo", "") == "/v1/search?type=track&limit=1&q=track%3ASolo");

    // "Is it saved": the first boolean of the array.
    CHECK(ParseContains("[true]") == 1);
    CHECK(ParseContains("[ false ]") == 0);
    CHECK(ParseContains("[\n  true\n]") == 1);
    CHECK(ParseContains("{}") == -1);
    CHECK(ParseContains("[null]") == -1);
    CHECK(ParseContains("") == -1);
}
