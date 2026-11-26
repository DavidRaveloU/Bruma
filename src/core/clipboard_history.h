#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace bruma::core {

struct ClipboardItem {
    unsigned long long id = 0; // stable for the life of the item, never reused
    std::wstring text;
};

// What the island's clipboard widget lists: the text that went through the
// clipboard, newest first. It lives in memory only and is gone when Bruma exits, so
// nothing that was copied is ever written to disk.
class ClipboardHistory {
public:
    static constexpr size_t kMaxItems = 25;
    // Longer text is not kept at all: half of a document is worse than none.
    static constexpr size_t kMaxChars = 20000;

    // Records `text` as the newest item. Blank text and text that is too long are
    // ignored. Text already in the list moves to the front instead of repeating.
    // Returns true when the list changed.
    bool Add(const std::wstring& text);

    const std::vector<ClipboardItem>& Items() const { return items_; }
    bool Remove(unsigned long long id);
    void Clear();

    // Changes whenever the list does, so a view knows when to repaint.
    unsigned Revision() const { return revision_; }

private:
    std::vector<ClipboardItem> items_;
    unsigned long long nextId_ = 1;
    unsigned revision_ = 0;
};

// One line to show for an item: runs of whitespace (newlines and tabs included)
// become single spaces, the ends are trimmed, and anything past `maxChars` is cut
// with an ellipsis.
std::wstring ClipboardPreview(const std::wstring& text, size_t maxChars);

} // namespace bruma::core
