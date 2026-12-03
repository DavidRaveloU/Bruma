#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace bruma::core {

// What the explorer knows about one directory entry, and how a listing is ordered and filtered.
// Pure, so the rules are tested; the platform layer fills the entries in.

struct FsEntry {
    std::wstring name;
    bool dir = false;
    bool hidden = false;
    bool system = false; // the system attribute: shown only when system files are
    unsigned long long size = 0;
    long long modified = 0; // FILETIME ticks (100 ns since 1601), 0 when unknown
    std::wstring origin;    // Recycle Bin items only: the folder it was deleted from (`modified` is then the delete time)
};

// Lower-case extension without the dot ("Report.PDF" -> "pdf"). Empty when there is none; a leading
// dot alone (".gitignore") is a name, not an extension.
std::wstring Extension(const std::wstring& name);

// Natural order: a run of digits compares by value ("file2" < "file10"), everything else ignoring
// case. Names that are still equal fall back to CompareOrdinal, so the result is never 0 for two
// different names. Returns <0, 0 or >0.
int NaturalCompare(const std::wstring& a, const std::wstring& b);

enum class SortKey { Name, Modified, Type, Size };
enum class FolderOrder { First, Last, Mixed };

struct SortSpec {
    SortKey key = SortKey::Name;
    bool ascending = true;
    FolderOrder folders = FolderOrder::First; // where folders go; the direction never moves them
};

// Orders `entries` in place. Stable: entries equal on the key keep their name order.
void SortEntries(std::vector<FsEntry>& entries, const SortSpec& spec);

// One entry that survived a filter.
struct FilterHit {
    std::size_t index = 0;         // position in the list that was filtered
    int score = 0;                 // higher is a better match; 0 for an empty query
    std::vector<unsigned> marks;   // matched positions in the name, for highlighting
};

// Entries whose name matches `query` (accent- and case-insensitive; every word of the query must
// appear in order, the matcher Spotlight uses), best first, ties in list order. An empty query keeps
// everything in list order.
std::vector<FilterHit> FilterEntries(const std::vector<FsEntry>& entries, const std::wstring& query);

// "512 B", "1.5 KB", "23 MB", "4.2 GB": 1024-based, one decimal below 10, none from 10 up.
std::wstring FormatSize(unsigned long long bytes);

} // namespace bruma::core
