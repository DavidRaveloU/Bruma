#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/fs_list.h"

namespace bruma::core {

// Which rows of a listing are selected and which one has the keyboard focus. Pure, so it is tested.
// Indexes are positions in the list as shown (after sorting and filtering).
class Selection {
public:
    // A new listing: nothing selected, no focus.
    void Reset(std::size_t count);

    std::size_t Count() const { return selected_.size(); }
    std::size_t SelectedCount() const { return selectedCount_; }
    bool IsSelected(std::size_t row) const { return row < selected_.size() && selected_[row]; }
    // The row with the focus, or -1 when the list is empty or nothing was touched yet.
    long Focus() const { return focus_; }
    std::vector<std::size_t> Rows() const;

    void Click(std::size_t row);  // only this row
    void Toggle(std::size_t row); // Ctrl+click: flips this row, keeps the rest
    void Extend(std::size_t row); // Shift+click: the span from the anchor to this row, replacing the rest
    // An arrow key: moves the focus by `delta` rows (clamped). With `extend` the span from the anchor
    // follows it, otherwise the new row alone is selected. The first move from nowhere lands on row 0
    // (down) or the last row (up).
    void Move(long delta, bool extend);
    void MoveTo(std::size_t row, bool extend); // Home / End
    void SelectAll();
    void Clear();
    void Invert();

    // A rubber band: `BeginBand` remembers what was selected (kept when `additive`, as with Ctrl held),
    // `Band` then selects rows [first, last] on top of that, however often the band changes.
    void BeginBand(bool additive);
    void Band(std::size_t first, std::size_t last);
    // The same for a set of rows that is not one run (the cells a rectangle touches in a grid).
    void BandRows(const std::vector<std::size_t>& rows);

private:
    void SetSpan(std::size_t a, std::size_t b);
    void Count_();

    std::vector<bool> selected_;
    std::vector<bool> base_;
    std::size_t selectedCount_ = 0;
    long focus_ = -1;
    long anchor_ = -1;
};

// Typing a name to jump to it. Characters typed within `timeoutMs` of each other build one prefix;
// a pause starts over.
class TypeAhead {
public:
    explicit TypeAhead(unsigned long long timeoutMs = 1000) : timeoutMs_(timeoutMs) {}

    // Adds `c` typed at `nowMs` and returns the prefix so far.
    const std::wstring& Type(wchar_t c, unsigned long long nowMs);
    void Reset() { prefix_.clear(); }
    const std::wstring& Prefix() const { return prefix_; }

    // The row to focus for the prefix so far, or -1 when no name starts with it (case and accents
    // ignored). Typing the same letter again and again walks through the names that start with it;
    // otherwise the search starts at `focus`, so the current row stays when it still matches.
    // It wraps around the end of the list.
    long Find(const std::vector<FsEntry>& rows, long focus) const;

private:
    std::wstring prefix_;
    unsigned long long timeoutMs_;
    unsigned long long lastMs_ = 0;
};

} // namespace bruma::core
