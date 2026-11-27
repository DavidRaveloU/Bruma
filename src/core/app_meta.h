#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// Pure rules for reading what an installed app says about itself. The platform layer gathers the
// text (manifests, shortcuts); this decides what it means, so it can be tested without Windows.

// A Store (MSIX) app id is an AUMID, "Package_hash!App": it has a '!' and is not a path.
bool IsPackagedId(const std::wstring& id);

// What an AppxManifest.xml says about one app's look.
struct ManifestVisuals {
    std::vector<std::wstring> logos; // asset references, best first (Square44x44Logo, Square150x150Logo, ...)
    std::wstring description;        // raw: may be "ms-resource:Name"
};

// Reads the <Application> whose Id is `appId` (the part of the AUMID after '!'), or the first one
// when none matches. Plain text search, not an XML parser: manifests are small and regular.
ManifestVisuals ParseManifest(const std::wstring& xml, const std::wstring& appId);

// How good a candidate logo file is, from its name alone ("Logo.targetsize-256_altform-unplated.png").
// Unplated beats plain beats light-unplated; high contrast and non-images lose; bigger is better,
// and anything under 64 px is penalised. Negative means do not use it.
int LogoNameScore(const std::wstring& fileName);

// What follows "ms-resource:" ("Foo", "///resources/Foo", "//Pkg/Files/Foo"); empty when `text` is
// not a resource reference. The platform layer resolves it with SHLoadIndirectString.
std::wstring ResourceName(const std::wstring& text);

// True for the shortcuts an installer adds next to the program that are not programs: uninstallers,
// readmes, help files and web links. Decided by what the shortcut opens, not by its name, so a real
// tool that merely has "uninstall" in its name is kept. Store apps are never hidden.
bool IsUtilityShortcut(const std::wstring& name, const std::wstring& target, const std::wstring& args,
                       const std::wstring& id);

} // namespace bruma::core
