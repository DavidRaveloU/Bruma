#include "core/selection.h"

#include <algorithm>

#include "core/spotlight_match.h"

namespace bruma::core {

void Selection::Count_() {
    selectedCount_ = static_cast<std::size_t>(std::count(selected_.begin(), selected_.end(), true));
}

void Selection::Reset(std::size_t count) {
    selected_.assign(count, false);
    base_.clear();
    selectedCount_ = 0;
    focus_ = anchor_ = -1;
}

std::vector<std::size_t> Selection::Rows() const {
    std::vector<std::size_t> rows;
    for (std::size_t i = 0; i < selected_.size(); ++i) {
        if (selected_[i]) rows.push_back(i);
    }
    return rows;
}

void Selection::SetSpan(std::size_t a, std::size_t b) {
    if (selected_.empty()) return;
    const std::size_t last = selected_.size() - 1;
    const std::size_t lo = std::min(std::min(a, b), last), hi = std::min(std::max(a, b), last);
    selected_.assign(selected_.size(), false);
    for (std::size_t i = lo; i <= hi; ++i) selected_[i] = true;
    Count_();
}

void Selection::Click(std::size_t row) {
    if (row >= selected_.size()) return;
    selected_.assign(selected_.size(), false);
    selected_[row] = true;
    selectedCount_ = 1;
    focus_ = anchor_ = static_cast<long>(row);
}

void Selection::Toggle(std::size_t row) {
    if (row >= selected_.size()) return;
    selected_[row] = !selected_[row];
    Count_();
    focus_ = anchor_ = static_cast<long>(row);
}

void Selection::Extend(std::size_t row) {
    if (row >= selected_.size()) return;
    if (anchor_ < 0) anchor_ = static_cast<long>(row);
    SetSpan(static_cast<std::size_t>(anchor_), row);
    focus_ = static_cast<long>(row);
}

void Selection::Move(long delta, bool extend) {
    if (selected_.empty()) return;
    const long last = static_cast<long>(selected_.size()) - 1;
    const long target = focus_ < 0 ? (delta > 0 ? 0 : last) : std::clamp(focus_ + delta, 0L, last);
    MoveTo(static_cast<std::size_t>(target), extend);
}

void Selection::MoveTo(std::size_t row, bool extend) {
    if (selected_.empty()) return;
    row = std::min(row, selected_.size() - 1);
    if (extend) {
        if (anchor_ < 0) anchor_ = focus_ >= 0 ? focus_ : static_cast<long>(row);
        Extend(row);
    } else {
        Click(row);
    }
}

void Selection::SelectAll() {
    selected_.assign(selected_.size(), true);
    selectedCount_ = selected_.size();
    if (anchor_ < 0 && !selected_.empty()) anchor_ = 0;
}

void Selection::Clear() {
    selected_.assign(selected_.size(), false);
    selectedCount_ = 0;
    focus_ = anchor_ = -1;
}

void Selection::Invert() {
    selected_.flip();
    Count_();
}

void Selection::BeginBand(bool additive) {
    base_ = additive ? selected_ : std::vector<bool>(selected_.size(), false);
}

void Selection::Band(std::size_t first, std::size_t last) {
    if (selected_.empty()) return;
    if (first > last) std::swap(first, last);
    selected_ = base_.size() == selected_.size() ? base_ : std::vector<bool>(selected_.size(), false);
    for (std::size_t i = first; i <= std::min(last, selected_.size() - 1); ++i) selected_[i] = true;
    Count_();
}

void Selection::BandRows(const std::vector<std::size_t>& rows) {
    if (selected_.empty()) return;
    selected_ = base_.size() == selected_.size() ? base_ : std::vector<bool>(selected_.size(), false);
    for (std::size_t row : rows) {
        if (row < selected_.size()) selected_[row] = true;
    }
    Count_();
}

const std::wstring& TypeAhead::Type(wchar_t c, unsigned long long nowMs) {
    if (!prefix_.empty() && nowMs - lastMs_ > timeoutMs_) prefix_.clear();
    prefix_ += c;
    lastMs_ = nowMs;
    return prefix_;
}

long TypeAhead::Find(const std::vector<FsEntry>& rows, long focus) const {
    if (prefix_.empty() || rows.empty()) return -1;
    std::wstring target = Fold(prefix_);
    const bool walking = target.size() > 1 && target.find_first_not_of(target[0]) == std::wstring::npos;
    if (walking) target.resize(1);
    const long n = static_cast<long>(rows.size());
    const long start = walking ? focus + 1 : std::max(focus, 0L);
    for (long k = 0; k < n; ++k) {
        const long row = (start + k) % n;
        if (Fold(rows[static_cast<std::size_t>(row)].name).rfind(target, 0) == 0) return row;
    }
    return -1;
}

} // namespace bruma::core
