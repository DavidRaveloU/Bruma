#pragma once
#include <string>

namespace bruma::platform {

// The name people know an app by, for a dock entry (an exe path or "shell:AppsFolder\<AUMID>"): the Start
// menu's name for it ("Herdr"), else the shell's for a Store app, else what the exe's version resource says,
// else "" (the caller keeps its own label). Cheap after the first call per entry; the Start menu list is
// read once on a worker thread, and names found before it arrives are replaced as soon as it has.
std::wstring AppNameFor(const std::wstring& entry);

} // namespace bruma::platform
