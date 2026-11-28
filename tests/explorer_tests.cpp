#include <string>
#include <vector>

#include "check.h"
#include "core/fs_list.h"

namespace {

using bruma::core::FsEntry;

FsEntry File(const wchar_t* name, unsigned long long size = 0, long long modified = 0) {
    FsEntry e;
    e.name = name;
    e.size = size;
    e.modified = modified;
    return e;
}

FsEntry Dir(const wchar_t* name) {
    FsEntry e;
    e.name = name;
    e.dir = true;
    return e;
}

std::wstring Names(const std::vector<FsEntry>& entries) {
    std::wstring out;
    for (const FsEntry& e : entries) out += e.name + L"|";
    return out;
}

void SortAndFilterTests() {
    using namespace bruma::core;

    // Extension: lower case, no dot; a lone leading dot is a name.
    CHECK(Extension(L"Report.PDF") == L"pdf");
    CHECK(Extension(L"archive.tar.gz") == L"gz");
    CHECK(Extension(L"Makefile").empty());
    CHECK(Extension(L".gitignore").empty());
    CHECK(Extension(L"trailing.").empty());

    // Natural order: digit runs by value, case ignored, never 0 for different names.
    CHECK(NaturalCompare(L"file2", L"file10") < 0);
    CHECK(NaturalCompare(L"file10", L"file2") > 0);
    CHECK(NaturalCompare(L"a", L"B") < 0);
    CHECK(NaturalCompare(L"same", L"same") == 0);
    CHECK(NaturalCompare(L"a01", L"a1") != 0);
    CHECK((NaturalCompare(L"a01", L"a1") < 0) == (NaturalCompare(L"a1", L"a01") > 0));
    CHECK(NaturalCompare(L"x9", L"x10y") < 0);

    // Sorting by name: folders first by default, in either direction.
    std::vector<FsEntry> list = {File(L"b.txt"), Dir(L"zeta"), File(L"a10.txt"), Dir(L"alpha"), File(L"a2.txt")};
    SortSpec spec;
    SortEntries(list, spec);
    CHECK(Names(list) == L"alpha|zeta|a2.txt|a10.txt|b.txt|");
    spec.ascending = false;
    SortEntries(list, spec);
    CHECK(Names(list) == L"zeta|alpha|b.txt|a10.txt|a2.txt|");

    // Folders last, and mixed in with the files.
    spec = {};
    spec.folders = FolderOrder::Last;
    SortEntries(list, spec);
    CHECK(Names(list) == L"a2.txt|a10.txt|b.txt|alpha|zeta|");
    spec.folders = FolderOrder::Mixed;
    SortEntries(list, spec);
    CHECK(Names(list) == L"a2.txt|a10.txt|alpha|b.txt|zeta|");

    // By size: smallest first, equal sizes keep name order, folders still first.
    list = {File(L"big", 900), Dir(L"dir"), File(L"small", 10), File(L"also10", 10)};
    spec = {};
    spec.key = SortKey::Size;
    SortEntries(list, spec);
    CHECK(Names(list) == L"dir|also10|small|big|");
    spec.ascending = false;
    SortEntries(list, spec);
    CHECK(Names(list) == L"dir|big|also10|small|");

    // By date and by type.
    list = {File(L"new", 0, 300), File(L"old", 0, 100), File(L"mid", 0, 200)};
    spec = {};
    spec.key = SortKey::Modified;
    SortEntries(list, spec);
    CHECK(Names(list) == L"old|mid|new|");
    list = {File(L"b.txt"), File(L"a.png"), File(L"c.PNG"), File(L"noext")};
    spec = {};
    spec.key = SortKey::Type;
    SortEntries(list, spec);
    CHECK(Names(list) == L"noext|a.png|c.PNG|b.txt|");

    // Filter: empty keeps everything in order; a query keeps matches, best first.
    list = {File(L"notes.txt"), File(L"README.md"), File(L"readme-old.md"), File(L"Café.txt")};
    std::vector<FilterHit> all = FilterEntries(list, L"");
    CHECK(all.size() == 4);
    CHECK(all[0].index == 0 && all[3].index == 3);
    CHECK(all[0].marks.empty());

    std::vector<FilterHit> hits = FilterEntries(list, L"readme");
    CHECK(hits.size() == 2);
    CHECK(!hits.empty() && hits[0].index == 1); // the shorter, exact name ranks first
    CHECK(!hits.empty() && !hits[0].marks.empty());
    CHECK(FilterEntries(list, L"zzz").empty());
    CHECK(FilterEntries(list, L"cafe").size() == 1); // accents are ignored
    CHECK(FilterEntries(list, L"NOTES").size() == 1); // so is case
}

} // namespace

void RunExplorerTests() {
    SortAndFilterTests();
}
