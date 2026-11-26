#include "check.h"

#include <string>

#include "core/clipboard_history.h"

using bruma::core::ClipboardHistory;
using bruma::core::ClipboardPreview;

void RunClipboardHistoryTests() {
    ClipboardHistory history;
    CHECK(history.Items().empty());
    const unsigned start = history.Revision();

    // Newest first, and every change moves the revision.
    CHECK(history.Add(L"one"));
    CHECK(history.Add(L"two"));
    CHECK(history.Items().size() == 2);
    CHECK(history.Items()[0].text == L"two");
    CHECK(history.Items()[1].text == L"one");
    CHECK(history.Revision() != start);

    // Copying what is already newest changes nothing; copying an older item again
    // brings it to the front rather than repeating it.
    const unsigned before = history.Revision();
    CHECK(!history.Add(L"two"));
    CHECK(history.Revision() == before);
    CHECK(history.Add(L"one"));
    CHECK(history.Items().size() == 2);
    CHECK(history.Items()[0].text == L"one");

    // Blank text and text too long to keep are ignored.
    CHECK(!history.Add(L""));
    CHECK(!history.Add(L" \t\r\n "));
    CHECK(!history.Add(std::wstring(ClipboardHistory::kMaxChars + 1, L'x')));
    CHECK(history.Add(std::wstring(ClipboardHistory::kMaxChars, L'x')));

    // The list is capped and the oldest falls off.
    ClipboardHistory capped;
    for (size_t i = 0; i < ClipboardHistory::kMaxItems + 5; ++i) {
        capped.Add(L"item " + std::to_wstring(i));
    }
    CHECK(capped.Items().size() == ClipboardHistory::kMaxItems);
    CHECK(capped.Items().front().text == L"item " + std::to_wstring(ClipboardHistory::kMaxItems + 4));
    CHECK(capped.Items().back().text == L"item 5");

    // Ids stay with their item when the order changes, and are never reused.
    ClipboardHistory ids;
    ids.Add(L"a");
    ids.Add(L"b");
    const unsigned long long idA = ids.Items()[1].id;
    ids.Add(L"a");
    CHECK(ids.Items()[0].id == idA);
    CHECK(ids.Remove(idA));
    CHECK(!ids.Remove(idA));
    ids.Add(L"c");
    CHECK(ids.Items()[0].id != idA);
    CHECK(ids.Items().size() == 2);

    ids.Clear();
    CHECK(ids.Items().empty());
    const unsigned cleared = ids.Revision();
    ids.Clear(); // clearing an empty list is not a change
    CHECK(ids.Revision() == cleared);

    // One line for display.
    CHECK(ClipboardPreview(L"  hello \r\n\t world  ", 40) == L"hello world");
    CHECK(ClipboardPreview(L"abcdefghij", 6) == L"abcde…");
    CHECK(ClipboardPreview(L"abcdef", 6) == L"abcdef");
    CHECK(ClipboardPreview(L"", 6).empty());
}
