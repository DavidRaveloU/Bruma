#pragma once
#include <memory>
#include <string>

namespace bruma::platform {

// Whether the song on show is in the user's Spotify library, and the means to change it.
// Windows has no "like" in its media sessions, so this talks to Spotify's web API: the user
// registers an app of their own at developer.spotify.com (its client id goes in settings as
// `spotify.client_id`, with http://127.0.0.1:43821/callback as a redirect URI) and signs in
// once in the browser. Everything runs on a worker thread; the UI reads State().
enum class SavedState {
    Unknown,     // not asked yet, or the song could not be found
    NotSaved,
    Saved,
    Working,     // a question or a change is on its way
    NeedsSignIn, // no token: a click starts the sign-in
    Failed,      // the last attempt failed (network, refused, not allowed)
};

class SpotifyLibrary {
public:
    SpotifyLibrary();
    ~SpotifyLibrary();
    SpotifyLibrary(const SpotifyLibrary&) = delete;
    SpotifyLibrary& operator=(const SpotifyLibrary&) = delete;

    // An empty client id leaves it off: Configured() is false and nothing is shown.
    void Start(const std::string& clientId);
    void Stop();
    bool Configured() const;

    SavedState State() const;
    // Counts changes of State(), so a page can tell when to repaint.
    unsigned Revision() const;

    // Looks the song up and asks whether it is saved. Only the latest request is kept.
    void Check(const std::wstring& title, const std::wstring& artist);
    // Saves the song, or removes it if it is saved; with no sign-in yet, starts the sign-in.
    void Toggle(const std::wstring& title, const std::wstring& artist);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
