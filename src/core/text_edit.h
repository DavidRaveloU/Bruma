#pragma once
#include <cstddef>
#include <string>

namespace bruma::core {

// The text of a one-line field (address bar, filter, rename) with a caret and a selection, and the
// usual keys that edit it. Pure, so it is tested; the field widget only draws it and feeds it keys.
class TextEdit {
public:
    const std::wstring& Text() const { return text_; }
    std::size_t Caret() const { return caret_; }
    bool HasSelection() const { return anchor_ != caret_; }
    std::size_t SelectionStart() const { return anchor_ < caret_ ? anchor_ : caret_; }
    std::size_t SelectionEnd() const { return anchor_ < caret_ ? caret_ : anchor_; }
    std::wstring Selected() const { return text_.substr(SelectionStart(), SelectionEnd() - SelectionStart()); }

    // Replaces everything; the caret goes to the end with nothing selected.
    void SetText(std::wstring text);
    // Replaces the selection (or inserts at the caret). Line breaks are dropped: the field has one line.
    void Insert(const std::wstring& text);
    // Deletes the selection, or else the character (or with `word`, the word) before / after the caret.
    void Backspace(bool word);
    void Delete(bool word);

    // Caret keys. `extend` (Shift held) grows the selection instead of dropping it; without it, a
    // selection collapses to its near edge on Left / Right. `word` (Ctrl held) jumps to the start of
    // the previous word, or the start of the next one.
    void Left(bool word, bool extend);
    void Right(bool word, bool extend);
    void Home(bool extend);
    void End(bool extend);
    void SelectAll();
    // Selects [from, to), both clamped to the text; the caret ends at `to`.
    void SelectRange(std::size_t from, std::size_t to);

private:
    void MoveTo(std::size_t caret, bool extend);
    void EraseSelection();

    std::wstring text_;
    std::size_t caret_ = 0;
    std::size_t anchor_ = 0; // the other end of the selection; equal to caret_ when nothing is selected
};

} // namespace bruma::core
