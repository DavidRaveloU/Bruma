#include "platform/package_fetch.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <vector>

#include "bruma_version.h"
#include "core/log.h"
#include "platform/http.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kAgent[] = L"Bruma/" BRUMA_VERSION_W;
constexpr size_t kMaxRelease = 512 * 1024;

std::wstring Widen(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

} // namespace

bool FetchLatestRelease(core::ReleaseInfo& out, int* status) {
    const HttpReply reply = HttpGet(L"api.github.com", L"/repos/DavidRaveloU/Bruma/releases/latest", kAgent, kMaxRelease);
    if (status) *status = reply.status;
    return reply.ok() && core::ParseRelease(reply.body, out);
}

bool DownloadFile(const std::string& url, const std::wstring& path, long long maxBytes,
                  const std::function<void(long long, long long)>& progress) {
    // Only an https address on GitHub is followed from here; GitHub itself redirects downloads
    // to its asset host, which WinHTTP follows.
    const std::wstring wide = Widen(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = {};
    wchar_t target[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = target;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(target));
    wchar_t extra[2048] = {};
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return false;
    if (_wcsicmp(host, L"github.com") != 0) return false;

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    bool ok = false;
    if (HINTERNET session = WinHttpOpen(kAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS, 0)) {
        // A downloaded zip is the one transfer allowed to take a while: the timeouts are per read.
        WinHttpSetTimeouts(session, 5000, 5000, 15000, 15000);
        if (HINTERNET connect = WinHttpConnect(session, host, parts.nPort, 0)) {
            const std::wstring pathAndQuery = std::wstring(target) + extra;
            if (HINTERNET request = WinHttpOpenRequest(connect, L"GET", pathAndQuery.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)) {
                DWORD status = 0;
                DWORD statusSize = sizeof(status);
                if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                    WinHttpReceiveResponse(request, nullptr) &&
                    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) &&
                    status == 200) {
                    DWORD64 total = 0;
                    DWORD totalSize = sizeof(total);
                    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                                             WINHTTP_HEADER_NAME_BY_INDEX, &total, &totalSize, WINHTTP_NO_HEADER_INDEX)) {
                        total = 0;
                    }
                    long long done = 0;
                    ok = true;
                    for (;;) {
                        DWORD available = 0;
                        if (!WinHttpQueryDataAvailable(request, &available)) {
                            ok = false;
                            break;
                        }
                        if (available == 0) break;
                        std::vector<char> chunk(available);
                        DWORD read = 0;
                        DWORD written = 0;
                        if (!WinHttpReadData(request, chunk.data(), available, &read) ||
                            !WriteFile(file, chunk.data(), read, &written, nullptr) || written != read) {
                            ok = false;
                            break;
                        }
                        done += read;
                        if (done > maxBytes) {
                            ok = false;
                            break;
                        }
                        if (progress) progress(done, static_cast<long long>(total));
                    }
                    // A short body is a failed download, not a smaller file.
                    if (ok && total > 0 && done != static_cast<long long>(total)) ok = false;
                }
                WinHttpCloseHandle(request);
            }
            WinHttpCloseHandle(connect);
        }
        WinHttpCloseHandle(session);
    }
    CloseHandle(file);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

std::string Sha256OfFile(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};

    std::string hex;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<unsigned char> buffer(1 << 16);
        bool ok = true;
        for (;;) {
            DWORD read = 0;
            if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
                ok = false;
                break;
            }
            if (read == 0) break;
            if (BCryptHashData(hash, buffer.data(), read, 0) != 0) {
                ok = false;
                break;
            }
        }
        unsigned char digest[32] = {};
        if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            static const char digits[] = "0123456789abcdef";
            for (const unsigned char byte : digest) {
                hex += digits[byte >> 4];
                hex += digits[byte & 15];
            }
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    return hex;
}

bool ExtractZip(const std::wstring& zip, const std::wstring& folder) {
    wchar_t system[MAX_PATH];
    const UINT n = GetSystemDirectoryW(system, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    // The tar that ships with Windows 10 and later; "-C" is where it unpacks.
    std::wstring command = std::wstring(L"\"") + system + L"\\tar.exe\" -xf \"" + zip + L"\" -C \"" + folder + L"\"";

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
        core::Log(L"setup: tar could not start (%lu)", GetLastError());
        return false;
    }
    const DWORD waited = WaitForSingleObject(info.hProcess, 120000);
    DWORD code = 1;
    if (waited == WAIT_OBJECT_0) {
        GetExitCodeProcess(info.hProcess, &code);
    } else {
        TerminateProcess(info.hProcess, 1);
    }
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return code == 0;
}

} // namespace bruma::platform
