#pragma once
#include <functional>
#include <string>

#include "core/release_info.h"

namespace bruma::platform {

// The newest release of Bruma on GitHub. `status` (when given) gets the HTTP status of the
// request, 0 when there was no answer. False when no usable release came back.
bool FetchLatestRelease(core::ReleaseInfo& out, int* status = nullptr);

// Downloads `url` (https, any host GitHub redirects to) into `path`, at most `maxBytes`; calls
// `progress(done, total)` as it goes (total 0 when unknown). A partial file is deleted.
bool DownloadFile(const std::string& url, const std::wstring& path, long long maxBytes,
                  const std::function<void(long long, long long)>& progress);

// The SHA-256 of a file as 64 lowercase hex digits, or "" when it cannot be read.
std::string Sha256OfFile(const std::wstring& path);

// Unpacks a zip into `folder` with the tar that ships with Windows. False on any failure.
bool ExtractZip(const std::wstring& zip, const std::wstring& folder);

} // namespace bruma::platform
