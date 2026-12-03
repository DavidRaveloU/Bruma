#include "core/explorer_tabs.h"

#include <algorithm>

namespace bruma::core {
namespace {
constexpr std::size_t kClosedKept = 20;

std::ptrdiff_t D(std::size_t i) { return static_cast<std::ptrdiff_t>(i); }
} // namespace

ExplorerTabs::ExplorerTabs(std::wstring startPath) { tabs_.emplace_back(std::move(startPath)); }

std::size_t ExplorerTabs::Open(const std::wstring& path) {
    ExplorerTab tab(path);
    tab.view = openView_;
    tabs_.insert(tabs_.begin() + D(active_) + 1, std::move(tab));
    return active_ = active_ + 1;
}

std::size_t ExplorerTabs::Duplicate() {
    ExplorerTab copy = tabs_[active_];
    tabs_.insert(tabs_.begin() + D(active_) + 1, std::move(copy));
    return active_ = active_ + 1;
}

void ExplorerTabs::Activate(std::size_t i) {
    if (i < tabs_.size()) active_ = i;
}

void ExplorerTabs::Next() { active_ = (active_ + 1) % tabs_.size(); }

void ExplorerTabs::Previous() { active_ = (active_ + tabs_.size() - 1) % tabs_.size(); }

bool ExplorerTabs::Close(std::size_t i) {
    if (tabs_.size() <= 1 || i >= tabs_.size()) return false;
    closed_.push_back(tabs_[i].history.Current());
    if (closed_.size() > kClosedKept) closed_.erase(closed_.begin());
    tabs_.erase(tabs_.begin() + D(i));
    if (i < active_ || active_ >= tabs_.size()) --active_;
    return true;
}

bool ExplorerTabs::Reopen() {
    if (closed_.empty()) return false;
    const std::wstring path = closed_.back();
    closed_.pop_back();
    Open(path);
    return true;
}

void ExplorerTabs::Move(std::size_t from, std::size_t to) {
    if (from >= tabs_.size()) return;
    to = std::min(to, tabs_.size() - 1);
    if (from == to) return;
    const bool wasActive = from == active_;
    if (from < to) std::rotate(tabs_.begin() + D(from), tabs_.begin() + D(from) + 1, tabs_.begin() + D(to) + 1);
    else std::rotate(tabs_.begin() + D(to), tabs_.begin() + D(from), tabs_.begin() + D(from) + 1);
    if (wasActive) active_ = to;
    else if (from < active_ && to >= active_) --active_;
    else if (from > active_ && to <= active_) ++active_;
}

} // namespace bruma::core
