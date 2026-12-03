#include "core/text_edit.h"

#include <cwctype>

namespace bruma::core {
namespace {

bool IsWordChar(wchar_t c) { return std::iswalnum(c) != 0 || c == L'_'; }

// Start of the word before `pos`: skips separators, then the word itself.
std::size_t WordBefore(const std::wstring& text, std::size_t pos) {
    while (pos > 0 && !IsWordChar(text[pos - 1])) --pos;
    while (pos > 0 && IsWordChar(text[pos - 1])) --pos;
    return pos;
}

// Start of the word after `pos`: skips the rest of the current word, then the separators.
std::size_t WordAfter(const std::wstring& text, std::size_t pos) {
    while (pos < text.size() && IsWordChar(text[pos])) ++pos;
    while (pos < text.size() && !IsWordChar(text[pos])) ++pos;
    return pos;
}

} // namespace

void TextEdit::SetText(std::wstring text) {
    text_ = std::move(text);
    caret_ = anchor_ = text_.size();
}

void TextEdit::EraseSelection() {
    const std::size_t from = SelectionStart();
    text_.erase(from, SelectionEnd() - from);
    caret_ = anchor_ = from;
}

void TextEdit::Insert(const std::wstring& text) {
    std::wstring clean;
    for (wchar_t c : text) {
        if (c != L'\r' && c != L'\n') clean += c;
    }
    if (HasSelection()) EraseSelection();
    text_.insert(caret_, clean);
    caret_ = anchor_ = caret_ + clean.size();
}

void TextEdit::Backspace(bool word) {
    if (HasSelection()) return EraseSelection();
    const std::size_t from = word ? WordBefore(text_, caret_) : (caret_ > 0 ? caret_ - 1 : 0);
    text_.erase(from, caret_ - from);
    caret_ = anchor_ = from;
}

void TextEdit::Delete(bool word) {
    if (HasSelection()) return EraseSelection();
    const std::size_t to = word ? WordAfter(text_, caret_) : (caret_ < text_.size() ? caret_ + 1 : caret_);
    text_.erase(caret_, to - caret_);
    anchor_ = caret_;
}

void TextEdit::MoveTo(std::size_t caret, bool extend) {
    caret_ = caret;
    if (!extend) anchor_ = caret;
}

void TextEdit::Left(bool word, bool extend) {
    if (HasSelection() && !extend) return MoveTo(SelectionStart(), false);
    MoveTo(word ? WordBefore(text_, caret_) : (caret_ > 0 ? caret_ - 1 : 0), extend);
}

void TextEdit::Right(bool word, bool extend) {
    if (HasSelection() && !extend) return MoveTo(SelectionEnd(), false);
    MoveTo(word ? WordAfter(text_, caret_) : (caret_ < text_.size() ? caret_ + 1 : caret_), extend);
}

void TextEdit::Home(bool extend) { MoveTo(0, extend); }

void TextEdit::End(bool extend) { MoveTo(text_.size(), extend); }

void TextEdit::SelectAll() {
    anchor_ = 0;
    caret_ = text_.size();
}

void TextEdit::SelectRange(std::size_t from, std::size_t to) {
    anchor_ = from < text_.size() ? from : text_.size();
    caret_ = to < text_.size() ? to : text_.size();
}

} // namespace bruma::core
