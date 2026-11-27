#include "platform/http.h"

#include <windows.h>
#include <winhttp.h>

#include <vector>

namespace bruma::platform {

HttpReply HttpSend(const wchar_t* method, const wchar_t* host, const std::wstring& path,
                   const std::wstring& headers, const std::string& body, const wchar_t* userAgent,
                   size_t maxBody) {
    HttpReply reply;
    HINTERNET session = WinHttpOpen(userAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return reply;
    // Resolve, connect, send, receive.
    WinHttpSetTimeouts(session, 3000, 3000, 4000, 5000);

    if (HINTERNET connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0)) {
        if (HINTERNET request = WinHttpOpenRequest(connect, method, path.c_str(), nullptr,
                                                   WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                   WINHTTP_FLAG_SECURE)) {
            DWORD status = 0;
            DWORD statusSize = sizeof(status);
            const DWORD length = static_cast<DWORD>(body.size());
            if (WinHttpSendRequest(request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                   headers.empty() ? 0 : static_cast<DWORD>(-1),
                                   body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                                   length, length, 0) &&
                WinHttpReceiveResponse(request, nullptr) &&
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                                    WINHTTP_NO_HEADER_INDEX)) {
                reply.status = static_cast<int>(status);
                if (status == 200) {
                    bool complete = true;
                    for (;;) {
                        DWORD available = 0;
                        if (!WinHttpQueryDataAvailable(request, &available)) {
                            complete = false;
                            break;
                        }
                        if (available == 0) break;
                        std::vector<char> chunk(available);
                        DWORD read = 0;
                        if (!WinHttpReadData(request, chunk.data(), available, &read)) {
                            complete = false;
                            break;
                        }
                        reply.body.append(chunk.data(), read);
                        if (reply.body.size() > maxBody) {
                            complete = false;
                            break;
                        }
                    }
                    reply.complete = complete;
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connect);
    }
    WinHttpCloseHandle(session);
    return reply;
}

HttpReply HttpGet(const wchar_t* host, const std::wstring& path, const wchar_t* userAgent,
                  size_t maxBody) {
    return HttpSend(L"GET", host, path, std::wstring(), std::string(), userAgent, maxBody);
}

} // namespace bruma::platform
