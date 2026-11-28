#pragma once
#include <functional>
#include <string>
#include <vector>

namespace bruma::core {

// Where an explorer tab has been and how a typed path is read. Pure, so it is tested.

// Back and forward through the folders a tab visited, like a browser.
class NavHistory {
public:
    explicit NavHistory(std::wstring start) { entries_.push_back(std::move(start)); }

    const std::wstring& Current() const { return entries_[at_]; }
    // Goes to `path` and forgets what was ahead. Visiting the folder already shown changes nothing.
    void Visit(const std::wstring& path);
    bool CanBack() const { return at_ > 0; }
    bool CanForward() const { return at_ + 1 < entries_.size(); }
    // Each returns false, and stays put, when there is nowhere to go.
    bool Back();
    bool Forward();

private:
    std::vector<std::wstring> entries_;
    std::size_t at_ = 0;
};

// The folder above `path`: "C:\a\b" -> "C:\a", "C:\a" -> "C:\", a drive root or a UNC share root ->
// "" (the list of drives). "" stays "". A trailing backslash is ignored.
std::wstring ParentPath(const std::wstring& path);

// One clickable piece of an address bar.
struct Crumb {
    std::wstring label;
    std::wstring path; // the folder it leads to
};

// "C:\Users\Ada" -> "C:" (C:\), "Users" (C:\Users), "Ada" (C:\Users\Ada). A UNC path starts with
// its server and share ("\\srv\share"). An empty path has no crumbs.
std::vector<Crumb> Breadcrumbs(const std::wstring& path);

// Reads what a person typed or pasted into the address bar: surrounding spaces and quotes go,
// a leading "~" becomes `home`, "%NAME%" becomes `env(NAME)` (left as typed when env returns
// nothing), and "/" becomes "\".
std::wstring ExpandPath(const std::wstring& typed, const std::wstring& home,
                        const std::function<std::wstring(const std::wstring&)>& env);

} // namespace bruma::core
