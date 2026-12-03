#pragma once
#include <string>
#include <vector>

namespace bruma::platform {

// The languages the user asked Windows to show, best first ("es-CO", "en-US").
std::vector<std::wstring> PreferredLanguages();

// Makes the program speak the `language` setting: "system" (or empty) follows Windows, anything else is a
// language code. English when there is nothing better. Call before any text is shown.
void ApplyLanguage(const std::string& setting);

} // namespace bruma::platform
