#include "platform/spotify.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <wincrypt.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/spotify.h"
#include "platform/http.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kApiHost[] = L"api.spotify.com";
constexpr wchar_t kAccountsHost[] = L"accounts.spotify.com";
constexpr wchar_t kUserAgent[] = L"Bruma/1.0";
constexpr size_t kMaxBody = 256 * 1024;
constexpr unsigned short kPort = 43821;
constexpr char kRedirectUri[] = "http://127.0.0.1:43821/callback";
// How long the browser has to come back after the sign-in page opens.
constexpr int kSignInSeconds = 150;

std::string ToUtf8(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0,
                                         nullptr, nullptr);
    std::string out(static_cast<size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size, nullptr,
                            nullptr);
    }
    return out;
}

std::wstring ToWide(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(size > 0 ? size : 0), L'\0');
    if (size > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string RandomText(size_t length) {
    static const char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    std::vector<unsigned char> bytes(length);
    BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::string out;
    for (const unsigned char byte : bytes) out.push_back(kChars[byte % (sizeof(kChars) - 1)]);
    return out;
}

std::vector<unsigned char> Sha256(const std::string& text) {
    std::vector<unsigned char> hash(32);
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())),
               static_cast<ULONG>(text.size()), hash.data(), static_cast<ULONG>(hash.size()));
    return hash;
}

std::wstring TokenFile() { return core::Join(core::Join(core::LocalAppData(), L"Bruma"), L"spotify.dat"); }

// The refresh token lives on disk encrypted for this Windows user (DPAPI), never as text.
void SaveRefreshToken(const std::string& token) {
    DATA_BLOB in{static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data()))};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"Bruma Spotify", nullptr, nullptr, nullptr, 0, &out)) return;
    core::EnsureDirectory(core::Join(core::LocalAppData(), L"Bruma"));
    std::ofstream file(TokenFile(), std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.pbData), static_cast<std::streamsize>(out.cbData));
    LocalFree(out.pbData);
}

std::string LoadRefreshToken() {
    std::ifstream file(TokenFile(), std::ios::binary);
    if (!file) return {};
    std::string raw((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    DATA_BLOB in{static_cast<DWORD>(raw.size()), reinterpret_cast<BYTE*>(raw.data())};
    DATA_BLOB out{};
    if (raw.empty() || !CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) return {};
    std::string token(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return token;
}

} // namespace

struct SpotifyLibrary::Impl {
    enum class Kind { Check, Toggle };
    struct Job {
        Kind kind;
        std::wstring title;
        std::wstring artist;
    };

    std::string clientId;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    bool stop = false;
    std::deque<Job> queue;
    SavedState state = SavedState::Unknown;
    unsigned revision = 0;

    // Worker only.
    std::string accessToken;
    std::string refreshToken;
    std::chrono::steady_clock::time_point accessExpires{};
    std::wstring knownKey;   // the song the next two describe
    std::string knownUri;
    int knownSaved = -1;

    void Publish(SavedState next) {
        std::lock_guard<std::mutex> lock(mutex);
        if (state != next) {
            state = next;
            ++revision;
        }
    }

    bool PostToken(const std::string& form, core::SpotifyTokens& out) {
        const HttpReply reply = HttpSend(L"POST", kAccountsHost, L"/api/token",
                                         L"Content-Type: application/x-www-form-urlencoded", form, kUserAgent,
                                         kMaxBody);
        if (!reply.ok()) {
            core::Log(L"spotify: token request answered %d", reply.status);
            return false;
        }
        out = core::ParseTokenReply(reply.body);
        if (!out.ok()) return false;
        accessToken = out.access;
        accessExpires = std::chrono::steady_clock::now() + std::chrono::seconds((std::max)(out.expiresInSeconds, 60) - 30);
        if (!out.refresh.empty()) {
            refreshToken = out.refresh;
            SaveRefreshToken(refreshToken);
        }
        return true;
    }

    bool Refresh() {
        if (refreshToken.empty()) return false;
        core::SpotifyTokens tokens;
        const bool ok = PostToken("grant_type=refresh_token&refresh_token=" + core::UrlEncode(refreshToken) +
                                      "&client_id=" + core::UrlEncode(clientId),
                                  tokens);
        // A refresh token that is refused is gone for good: ask for a new sign-in.
        if (!ok && accessToken.empty()) refreshToken.clear();
        return ok;
    }

    // Opens the browser on Spotify's page and waits for it to come back to the loopback port.
    bool SignIn() {
        const std::string verifier = RandomText(96);
        const std::string oauthState = RandomText(24);
        const std::vector<unsigned char> hash = Sha256(verifier);
        const std::string url =
            core::BuildAuthorizeUrl(clientId, kRedirectUri, core::Base64Url(hash.data(), hash.size()), oauthState);

        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        bool ok = false;
        if (listener != INVALID_SOCKET) {
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(kPort);
            inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
            if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 &&
                listen(listener, 1) == 0) {
                ShellExecuteW(nullptr, L"open", ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(kSignInSeconds);
                while (!ok && std::chrono::steady_clock::now() < deadline) {
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        if (stop) break;
                    }
                    fd_set readable;
                    FD_ZERO(&readable);
                    FD_SET(listener, &readable);
                    timeval wait{1, 0};
                    if (select(0, &readable, nullptr, nullptr, &wait) <= 0) continue;
                    SOCKET client = accept(listener, nullptr, nullptr);
                    if (client == INVALID_SOCKET) continue;
                    DWORD timeout = 2000;
                    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
                    char buffer[4096];
                    const int got = recv(client, buffer, sizeof(buffer) - 1, 0);
                    core::SpotifyCallback callback;
                    const bool isCallback =
                        got > 0 && core::ParseCallbackRequest(std::string(buffer, static_cast<size_t>(got)), callback);
                    const bool good = isCallback && callback.error.empty() && callback.state == oauthState;
                    const std::string page =
                        good ? "<html><body style=\"font-family:Segoe UI;text-align:center;margin-top:20vh\">"
                                   "<h2>" + ToUtf8(core::i18n::Tr(L"Bruma is connected to Spotify.")) + "</h2><p>" +
                                   ToUtf8(core::i18n::Tr(L"You can close this tab.")) + "</p></body></html>"
                             : "<html><body style=\"font-family:Segoe UI;text-align:center;margin-top:20vh\">"
                                   "<h2>" + ToUtf8(core::i18n::Tr(L"Nothing was connected.")) + "</h2></body></html>";
                    const std::string reply = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                                              std::to_string(page.size()) + "\r\nConnection: close\r\n\r\n" + page;
                    send(client, reply.data(), static_cast<int>(reply.size()), 0);
                    closesocket(client);
                    if (!isCallback) continue; // a favicon, a probe
                    if (!good) break;
                    core::SpotifyTokens tokens;
                    ok = PostToken("grant_type=authorization_code&code=" + core::UrlEncode(callback.code) +
                                       "&redirect_uri=" + core::UrlEncode(kRedirectUri) +
                                       "&client_id=" + core::UrlEncode(clientId) +
                                       "&code_verifier=" + verifier,
                                   tokens);
                    break;
                }
            } else {
                core::Log(L"spotify: cannot listen on 127.0.0.1:%u", static_cast<unsigned>(kPort));
            }
            closesocket(listener);
        }
        WSACleanup();
        return ok;
    }

    bool HaveToken() {
        if (!accessToken.empty() && std::chrono::steady_clock::now() < accessExpires) return true;
        return Refresh();
    }

    // One authorized request; a 401 gets a refresh and one more try.
    HttpReply Api(const wchar_t* method, const std::string& path) {
        for (int attempt = 0; attempt < 2; ++attempt) {
            const HttpReply reply = HttpSend(method, kApiHost, ToWide(path),
                                             L"Authorization: Bearer " + ToWide(accessToken), std::string(),
                                             kUserAgent, kMaxBody);
            if (reply.status != 401) return reply;
            accessToken.clear();
            if (!Refresh()) return reply;
        }
        return {};
    }

    // The URI of the song: the one Spotify says is playing when its name matches, else a search.
    std::string ResolveUri(const std::wstring& title, const std::wstring& artist) {
        const std::string name = ToUtf8(title);
        const HttpReply current = Api(L"GET", "/v1/me/player/currently-playing");
        if (current.ok() && current.body.find(name) != std::string::npos) {
            const std::string uri = core::ExtractTrackUri(current.body);
            if (!uri.empty()) return uri;
        }
        const HttpReply found = Api(L"GET", core::TrackSearchPath(name, ToUtf8(artist)));
        return found.ok() ? core::ExtractTrackUri(found.body) : std::string();
    }

    // Looks the song up and asks whether it is saved; the answer is kept for the next Toggle.
    bool Learn(const std::wstring& title, const std::wstring& artist) {
        const std::wstring key = title + L"\n" + artist;
        if (key == knownKey && !knownUri.empty() && knownSaved >= 0) return true;
        knownKey = key;
        knownUri.clear();
        knownSaved = -1;
        const std::string uri = ResolveUri(title, artist);
        if (uri.empty()) return false;
        const HttpReply contains = Api(L"GET", "/v1/me/library/contains?uris=" + core::UrlEncode(uri));
        const int saved = contains.ok() ? core::ParseContains(contains.body) : -1;
        if (saved < 0) return false;
        knownUri = uri;
        knownSaved = saved;
        return true;
    }

    void Process(const Job& job) {
        if (!HaveToken()) {
            if (job.kind != Kind::Toggle) {
                Publish(SavedState::NeedsSignIn);
                return;
            }
            Publish(SavedState::Working);
            if (!SignIn()) {
                Publish(SavedState::NeedsSignIn);
                return;
            }
        }
        Publish(SavedState::Working);
        if (!Learn(job.title, job.artist)) {
            Publish(accessToken.empty() ? SavedState::NeedsSignIn : SavedState::Unknown);
            return;
        }
        if (job.kind == Kind::Toggle) {
            const bool remove = knownSaved == 1;
            const HttpReply reply =
                Api(remove ? L"DELETE" : L"PUT", "/v1/me/library?uris=" + core::UrlEncode(knownUri));
            if (reply.status != 200) {
                core::Log(L"spotify: %ls answered %d", remove ? L"remove" : L"save", reply.status);
                Publish(SavedState::Failed);
                return;
            }
            knownSaved = remove ? 0 : 1;
        }
        Publish(knownSaved == 1 ? SavedState::Saved : SavedState::NotSaved);
    }

    void Run() {
        refreshToken = LoadRefreshToken();
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return stop || !queue.empty(); });
                if (stop) return;
                job = std::move(queue.front());
                queue.pop_front();
            }
            Process(job);
        }
    }
};

SpotifyLibrary::SpotifyLibrary() : impl_(std::make_unique<Impl>()) {}

SpotifyLibrary::~SpotifyLibrary() { Stop(); }

void SpotifyLibrary::Start(const std::string& clientId) {
    if (clientId.empty() || impl_->thread.joinable()) return;
    impl_->clientId = clientId;
    impl_->stop = false;
    impl_->thread = std::thread([this] { impl_->Run(); });
}

void SpotifyLibrary::Stop() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
    }
    impl_->wake.notify_all();
    if (impl_->thread.joinable()) impl_->thread.join();
}

bool SpotifyLibrary::Configured() const { return !impl_->clientId.empty(); }

SavedState SpotifyLibrary::State() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->state;
}

unsigned SpotifyLibrary::Revision() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->revision;
}

void SpotifyLibrary::Check(const std::wstring& title, const std::wstring& artist) {
    if (!Configured()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        // Only the latest question matters; a pending change must not be dropped.
        impl_->queue.erase(std::remove_if(impl_->queue.begin(), impl_->queue.end(),
                                          [](const Impl::Job& job) { return job.kind == Impl::Kind::Check; }),
                           impl_->queue.end());
        impl_->queue.push_back({Impl::Kind::Check, title, artist});
    }
    impl_->wake.notify_one();
}

void SpotifyLibrary::Toggle(const std::wstring& title, const std::wstring& artist) {
    if (!Configured()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->queue.push_back({Impl::Kind::Toggle, title, artist});
    }
    impl_->wake.notify_one();
}

} // namespace bruma::platform
