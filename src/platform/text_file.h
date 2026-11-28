#pragma once
#include <string>

namespace bruma::platform {

// A whole small text file as UTF-8 to and from wide text, for the files programs hand each other
// (the file dialog request and its answer). False when the file cannot be read or written; reads are
// capped at `maxBytes` so a stray huge file is not slurped.
bool ReadTextFile(const std::wstring& path, std::wstring& text, unsigned long maxBytes = 1u << 20);
bool WriteTextFile(const std::wstring& path, const std::wstring& text);

} // namespace bruma::platform
