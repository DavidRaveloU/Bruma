#pragma once
#include <string>

namespace bruma::platform {

// What came back from one HTTPS GET.
struct HttpReply {
    // 0 when the request never got an answer (no network, a timeout, a failed read).
    int status = 0;
    // The body was read to the end. Only read for a 200.
    bool complete = false;
    std::string body;

    bool ok() const { return status == 200 && complete; }
    // Whether the answer can be believed as it stands: a 404 means "there is none", while a
    // missing answer, 429 or a server error means "ask again later".
    bool definitive() const { return (ok() || (status >= 400 && status < 500 && status != 429)); }
};

// One HTTPS GET with short timeouts, so a dead network never parks a worker thread
// (closing Bruma waits for it). The body is capped at `maxBody` bytes: more counts as
// not complete.
HttpReply HttpGet(const wchar_t* host, const std::wstring& path, const wchar_t* userAgent,
                  size_t maxBody);

} // namespace bruma::platform
