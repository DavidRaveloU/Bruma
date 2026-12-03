#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/explorer_choose.h"
#include "core/explorer_commands.h"
#include "core/explorer_pins.h"
#include "core/explorer_session.h"
#include "core/tooltip_place.h"
#include "platform/dialog_hook.h"
#include "platform/text_file.h"
#include "core/file_plan.h"
#include "core/explorer_tabs.h"
#include "core/fs_list.h"
#include "core/nav_history.h"
#include "core/selection.h"
#include "core/undo_stack.h"
#include "core/text_edit.h"
#include "platform/file_clipboard.h"
#include "platform/file_icons.h"
#include "platform/recycle_bin.h"
#include "platform/file_ops.h"
#include "platform/fs_enumerate.h"
#include "platform/fs_watch.h"
#include "platform/known_folders.h"
#include "ui/explorer_layout.h"
#include "ui/list_layout.h"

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

    CHECK(FormatSize(0) == L"0 B" && FormatSize(512) == L"512 B");
    CHECK(FormatSize(1536) == L"1.5 KB" && FormatSize(10 * 1024) == L"10 KB");
    CHECK(FormatSize(5ull * 1024 * 1024) == L"5.0 MB" && FormatSize(3ull << 30) == L"3.0 GB");
    CHECK(FormatSize(5ull << 40) == L"5.0 TB" && FormatSize(5000ull << 40) == L"5000 TB");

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

std::wstring EnvStub(const std::wstring& name) { return name == L"TEMP" ? L"C:\\Temp" : L""; }

void NavigationTests() {
    using namespace bruma::core;

    NavHistory h(L"C:\\a");
    CHECK(h.Current() == L"C:\\a");
    CHECK(!h.CanBack() && !h.CanForward());
    h.Visit(L"C:\\b");
    h.Visit(L"C:\\c");
    CHECK(h.Current() == L"C:\\c" && h.CanBack());
    CHECK(h.Back() && h.Current() == L"C:\\b" && h.CanForward());
    h.Visit(L"C:\\b"); // the folder already shown: nothing changes
    CHECK(h.CanForward());
    CHECK(h.Forward() && h.Current() == L"C:\\c");
    CHECK(!h.Forward());
    h.Back();
    h.Back();
    CHECK(!h.Back() && h.Current() == L"C:\\a");
    h.Visit(L"C:\\d"); // a new visit forgets what was ahead
    CHECK(!h.CanForward());
    CHECK(h.Back() && h.Current() == L"C:\\a");

    CHECK(ParentPath(L"C:\\a\\b") == L"C:\\a");
    CHECK(ParentPath(L"C:\\a") == L"C:\\");
    CHECK(ParentPath(L"C:\\a\\") == L"C:\\");
    CHECK(ParentPath(L"C:\\").empty());
    CHECK(ParentPath(L"").empty());
    CHECK(ParentPath(L"\\\\srv\\share\\x") == L"\\\\srv\\share");
    CHECK(ParentPath(L"\\\\srv\\share").empty());

    std::vector<Crumb> crumbs = Breadcrumbs(L"C:\\Users\\Ada");
    CHECK(crumbs.size() == 3);
    if (crumbs.size() == 3) {
        CHECK(crumbs[0].label == L"C:" && crumbs[0].path == L"C:\\");
        CHECK(crumbs[1].label == L"Users" && crumbs[1].path == L"C:\\Users");
        CHECK(crumbs[2].label == L"Ada" && crumbs[2].path == L"C:\\Users\\Ada");
    }
    CHECK(Breadcrumbs(L"C:\\").size() == 1);
    CHECK(Breadcrumbs(L"").empty());
    crumbs = Breadcrumbs(L"\\\\srv\\share\\x");
    CHECK(crumbs.size() == 2);
    if (crumbs.size() == 2) {
        CHECK(crumbs[0].label == L"\\\\srv\\share" && crumbs[0].path == L"\\\\srv\\share");
        CHECK(crumbs[1].label == L"x" && crumbs[1].path == L"\\\\srv\\share\\x");
    }

    const std::wstring home = L"C:\\Users\\Ada";
    CHECK(ExpandPath(L"  \"C:/Users/Ada\"  ", home, EnvStub) == L"C:\\Users\\Ada");
    CHECK(ExpandPath(L"~", home, EnvStub) == home);
    CHECK(ExpandPath(L"~\\Docs", home, EnvStub) == L"C:\\Users\\Ada\\Docs");
    CHECK(ExpandPath(L"~/Docs", home, EnvStub) == L"C:\\Users\\Ada\\Docs");
    CHECK(ExpandPath(L"~name", home, EnvStub) == L"~name");
    CHECK(ExpandPath(L"%TEMP%\\x", home, EnvStub) == L"C:\\Temp\\x");
    CHECK(ExpandPath(L"%NOPE%\\x", home, EnvStub) == L"%NOPE%\\x");
}

void SelectionTests() {
    using namespace bruma::core;

    Selection s;
    s.Reset(10);
    CHECK(s.Focus() == -1 && s.SelectedCount() == 0);
    s.Move(1, false); // from nowhere, down: the first row
    CHECK(s.Focus() == 0 && s.SelectedCount() == 1 && s.IsSelected(0));
    s.Move(1, false);
    CHECK(s.Focus() == 1 && s.SelectedCount() == 1 && !s.IsSelected(0) && s.IsSelected(1));
    s.Move(100, false);
    CHECK(s.Focus() == 9); // clamped
    s.Move(-100, false);
    CHECK(s.Focus() == 0);
    s.Reset(5);
    s.Move(-1, false); // from nowhere, up: the last row
    CHECK(s.Focus() == 4);
    s.Reset(0);
    s.Move(1, false);
    CHECK(s.Focus() == -1 && s.SelectedCount() == 0);

    s.Reset(10);
    s.Click(2);
    s.Extend(5);
    CHECK(s.SelectedCount() == 4 && s.IsSelected(2) && s.IsSelected(5) && s.Focus() == 5);
    s.Extend(0); // the anchor stays on 2
    CHECK(s.SelectedCount() == 3 && s.IsSelected(0) && s.IsSelected(2) && !s.IsSelected(3) && s.Focus() == 0);

    s.Click(3);
    s.Move(2, true);
    CHECK(s.SelectedCount() == 3 && s.IsSelected(3) && s.IsSelected(5));
    s.Move(-1, true);
    CHECK(s.SelectedCount() == 2 && !s.IsSelected(5));
    s.Move(-4, true); // past the anchor: the span flips to the other side
    CHECK(s.SelectedCount() == 4 && s.IsSelected(0) && s.IsSelected(3) && s.Focus() == 0);
    s.MoveTo(9, false);
    CHECK(s.Focus() == 9 && s.SelectedCount() == 1);
    s.MoveTo(0, true);
    CHECK(s.SelectedCount() == 10);

    s.Click(1);
    s.Toggle(3);
    CHECK(s.SelectedCount() == 2 && s.IsSelected(1) && s.IsSelected(3));
    s.Toggle(1);
    CHECK(s.SelectedCount() == 1 && !s.IsSelected(1) && s.Focus() == 1);

    s.SelectAll();
    CHECK(s.SelectedCount() == 10);
    s.Click(2);
    s.Invert();
    CHECK(s.SelectedCount() == 9 && !s.IsSelected(2));
    s.Clear();
    CHECK(s.SelectedCount() == 0 && s.Rows().empty());
    CHECK(s.Focus() == -1); // clearing forgets the focus too, so a reload cannot bring a row back

    s.Reset(10); // rubber band, with and without Ctrl held
    s.Click(1);
    s.BeginBand(true);
    s.Band(4, 6);
    CHECK(s.SelectedCount() == 4 && s.IsSelected(1) && s.IsSelected(4) && s.IsSelected(6));
    s.Band(5, 5);
    CHECK(s.SelectedCount() == 2 && s.IsSelected(1) && s.IsSelected(5) && !s.IsSelected(4));
    s.BeginBand(false);
    s.Band(6, 4); // the corners can come in either order
    CHECK(s.SelectedCount() == 3 && !s.IsSelected(1) && s.IsSelected(4));
}

void TypeAheadTests() {
    using namespace bruma::core;

    TypeAhead t(1000);
    CHECK(t.Type(L'r', 0) == L"r");
    CHECK(t.Type(L'e', 500) == L"re");
    CHECK(t.Type(L'a', 2000) == L"a"); // a pause starts over

    const std::vector<FsEntry> rows = {File(L"alpha"), File(L"Bravo"), File(L"readme"), File(L"Résumé"), File(L"reports")};
    t.Reset();
    t.Type(L'r', 0);
    CHECK(t.Find(rows, -1) == 2);
    CHECK(t.Find(rows, 2) == 2); // the current row stays while it matches
    t.Type(L'r', 100); // the same letter again walks on
    CHECK(t.Find(rows, 2) == 3);
    t.Type(L'r', 200);
    CHECK(t.Find(rows, 3) == 4);
    t.Type(L'r', 300);
    CHECK(t.Find(rows, 4) == 2); // wraps around

    t.Reset();
    t.Type(L'r', 0);
    t.Type(L'e', 10);
    t.Type(L'p', 20);
    CHECK(t.Find(rows, 2) == 4);
    t.Reset();
    t.Type(L'r', 0);
    t.Type(L'e', 10);
    t.Type(L's', 20); // accents and case are ignored
    CHECK(t.Find(rows, 0) == 3);
    t.Reset();
    t.Type(L'z', 0);
    CHECK(t.Find(rows, 0) == -1);
    t.Reset();
    CHECK(t.Find(rows, 0) == -1);
    CHECK(t.Find({}, -1) == -1);
}

void TextEditTests() {
    using bruma::core::TextEdit;

    TextEdit e;
    e.SetText(L"hello world");
    CHECK(e.Caret() == 11 && !e.HasSelection());
    e.Home(false);
    CHECK(e.Caret() == 0);
    e.Right(true, false); // Ctrl+Right: the start of the next word
    CHECK(e.Caret() == 6);
    e.Right(true, false);
    CHECK(e.Caret() == 11);
    e.Left(true, false);
    CHECK(e.Caret() == 6);
    e.End(true); // Shift+End selects to the end
    CHECK(e.HasSelection() && e.Selected() == L"world");
    e.Insert(L"there"); // typing replaces the selection
    CHECK(e.Text() == L"hello there" && e.Caret() == 11 && !e.HasSelection());
    e.Backspace(true);
    CHECK(e.Text() == L"hello " && e.Caret() == 6);
    e.Backspace(false);
    CHECK(e.Text() == L"hello" && e.Caret() == 5);

    e.SelectAll();
    CHECK(e.Selected() == L"hello");
    e.Left(false, false); // a selection collapses to its near edge
    CHECK(e.Caret() == 0 && !e.HasSelection());
    e.SelectAll();
    e.Right(false, false);
    CHECK(e.Caret() == 5 && !e.HasSelection());
    e.Backspace(false);
    e.SelectAll();
    e.Backspace(false); // with a selection, only the selection goes
    CHECK(e.Text().empty());

    e.SetText(L"report.txt");
    e.SelectRange(0, 6); // a rename selects the stem
    CHECK(e.Selected() == L"report" && e.Caret() == 6);
    e.SelectRange(3, 99); // out of range is clamped
    CHECK(e.Selected() == L"ort.txt" && e.Caret() == 10);
    e.SelectRange(99, 99);
    CHECK(!e.HasSelection() && e.Caret() == 10);

    e.SetText(L"ab");
    e.Home(false);
    e.Delete(false);
    CHECK(e.Text() == L"b");
    e.End(false);
    e.Delete(false); // at the end there is nothing to delete
    CHECK(e.Text() == L"b");
    e.Backspace(false);
    e.Backspace(false); // nor before the start
    CHECK(e.Text().empty() && e.Caret() == 0);

    e.SetText(L"abc");
    e.Left(false, true);
    CHECK(e.HasSelection() && e.Selected() == L"c");
    e.Left(false, false);
    CHECK(e.Caret() == 2 && !e.HasSelection());
    e.SetText(L"one two three");
    e.Home(false);
    e.Delete(true); // Ctrl+Delete removes the word and the gap after it
    CHECK(e.Text() == L"two three");

    e.SetText(L"");
    e.Insert(L"a\r\nb"); // one line only
    CHECK(e.Text() == L"ab" && e.Caret() == 2);
}


// A scratch folder outside the repo, removed when the test ends.
struct Scratch {
    std::filesystem::path dir;
    Scratch() {
        dir = std::filesystem::temp_directory_path() / (L"bruma-explorer-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~Scratch() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

void Touch(const std::filesystem::path& p, const char* text = "") { std::ofstream(p) << text; }

void PlatformTests() {
    using namespace bruma::platform;

    Scratch scratch;
    std::filesystem::create_directories(scratch.dir / L"sub");
    Touch(scratch.dir / L"a.txt", "12345");
    Touch(scratch.dir / L"b.md");
    SetFileAttributesW((scratch.dir / L"b.md").c_str(), FILE_ATTRIBUTE_HIDDEN);

    DirListing list = ListDirectory(scratch.dir.wstring());
    CHECK(list.ok && list.entries.size() == 3); // no "." or ".."
    auto find = [&](const wchar_t* name) -> const bruma::core::FsEntry* {
        for (const auto& e : list.entries) {
            if (e.name == name) return &e;
        }
        return nullptr;
    };
    const auto* a = find(L"a.txt");
    const auto* b = find(L"b.md");
    const auto* sub = find(L"sub");
    CHECK(a && !a->dir && a->size == 5 && !a->hidden && a->modified > 0);
    CHECK(b && b->hidden);
    CHECK(sub && sub->dir && sub->size == 0);

    DirListing missing = ListDirectory((scratch.dir / L"nope").wstring());
    CHECK(!missing.ok && (missing.error == ERROR_FILE_NOT_FOUND || missing.error == ERROR_PATH_NOT_FOUND));
    std::atomic<bool> cancel{true};
    CHECK(!ListDirectory(scratch.dir.wstring(), &cancel).ok);

    // Watcher: a burst of changes is one callback, after things settle.
    DirWatcher watcher;
    std::atomic<int> calls{0};
    CHECK(watcher.Watch(scratch.dir.wstring(), [&] { ++calls; }, 100));
    for (int i = 0; i < 5; ++i) Touch(scratch.dir / (L"burst" + std::to_wstring(i)));
    for (int i = 0; i < 40 && calls == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(calls == 1);
    Touch(scratch.dir / L"later.txt");
    for (int i = 0; i < 40 && calls == 1; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(calls == 2);
    watcher.Stop();
    watcher.Stop(); // twice is fine
    CHECK(!watcher.Watch((scratch.dir / L"nope").wstring(), [] {}));

    // Places.
    std::vector<Place> places = KnownFolders();
    CHECK(!places.empty());
    CHECK(!HomeFolder().empty());
    std::vector<Drive> drives = Drives();
    CHECK(!drives.empty());
    CHECK(Environment(L"BRUMA_SURELY_UNSET_VARIABLE").empty());
    CHECK(!Environment(L"SystemRoot").empty());
}


void ListLayoutTests() {
    using namespace bruma::ui;

    ListMetrics m;
    m.count = 100;
    m.cellHeight = 20;
    m.viewportWidth = 300;
    m.viewportHeight = 100;
    CHECK_NEAR(ContentHeight(m), 2000.0f, 0.001f);
    CHECK_NEAR(MaxScroll(m), 1900.0f, 0.001f);
    CHECK_NEAR(ClampScroll(m, -5), 0.0f, 0.001f);
    CHECK_NEAR(ClampScroll(m, 99999), 1900.0f, 0.001f);

    Range r = VisibleRange(m, 0);
    CHECK(r.first == 0 && r.last == 5);
    r = VisibleRange(m, 30); // row 1 is cut at the top, row 6 at the bottom
    CHECK(r.first == 1 && r.last == 7);
    r = VisibleRange(m, 99999);
    CHECK(r.first == 95 && r.last == 100);
    ListMetrics empty = m;
    empty.count = 0;
    CHECK(VisibleRange(empty, 0).last == 0 && MaxScroll(empty) == 0);

    CHECK_NEAR(CellTop(m, 3, 30), 30.0f, 0.001f);
    CHECK(HitCell(m, 10, 5, 0) == 0);
    CHECK(HitCell(m, 10, 45, 30) == 3); // (45 + 30) / 20
    CHECK(HitCell(m, -1, 5, 0) == -1 && HitCell(m, 10, 100, 0) == -1);
    ListMetrics few = m;
    few.count = 2;
    CHECK(HitCell(few, 10, 50, 0) == -1); // past the last row

    CHECK_NEAR(ScrollToReveal(m, 2, 0), 0.0f, 0.001f);     // already in view
    CHECK_NEAR(ScrollToReveal(m, 10, 0), 120.0f, 0.001f);  // just enough to show it at the bottom
    CHECK_NEAR(ScrollToReveal(m, 1, 400), 20.0f, 0.001f);  // just enough to show it at the top
    CHECK_NEAR(ScrollToReveal(m, 5000, 40), 40.0f, 0.001f);
    CHECK(PageStep(m) == 5);

    Thumb t = ScrollThumb(m, 0);
    CHECK_NEAR(t.top, 0.0f, 0.001f);
    CHECK_NEAR(t.height, 24.0f, 0.001f); // 100*100/2000 = 5, held at the minimum
    t = ScrollThumb(m, MaxScroll(m));
    CHECK_NEAR(t.top + t.height, 100.0f, 0.001f);
    CHECK_NEAR(ScrollFromThumb(m, t.top), MaxScroll(m), 0.01f);
    CHECK_NEAR(ScrollFromThumb(m, 0), 0.0f, 0.001f);
    CHECK(ScrollThumb(few, 0).height == 0); // everything fits: no scrollbar

    // An icon grid: cells fill rows left to right.
    ListMetrics g;
    g.count = 10;
    g.cellWidth = 100;
    g.cellHeight = 80;
    g.viewportWidth = 350;
    g.viewportHeight = 160;
    g.columns = ColumnsFor(g.viewportWidth, g.cellWidth);
    CHECK(g.columns == 3 && RowCount(g) == 4);
    CHECK_NEAR(ContentHeight(g), 320.0f, 0.001f);
    CHECK_NEAR(CellLeft(g, 4), 100.0f, 0.001f);
    CHECK(HitCell(g, 150, 90, 0) == 4);
    CHECK(HitCell(g, 320, 10, 0) == -1); // the gap at the right
    CHECK(HitCell(g, 150, 100, 80) == 7); // row (100+80)/80 = 2, column 1
    CHECK(PageStep(g) == 6);
    r = VisibleRange(g, 0);
    CHECK(r.first == 0 && r.last == 6);
    CHECK(ColumnsFor(10, 100) == 1);

    // Sweep: whatever the size and scroll, the range stays inside the list and hits agree with it.
    for (std::size_t count : {0u, 1u, 7u, 1000u}) {
        for (int cols : {1, 3, 8}) {
            for (float height : {1.0f, 37.0f, 500.0f, 4096.0f}) {
                for (float scroll : {-10.0f, 0.0f, 123.0f, 1e6f}) {
                    ListMetrics s;
                    s.count = count;
                    s.columns = cols;
                    s.cellWidth = 64;
                    s.cellHeight = 22;
                    s.viewportWidth = 64.0f * cols;
                    s.viewportHeight = height;
                    const Range v = VisibleRange(s, scroll);
                    CHECK(v.first <= v.last && v.last <= count);
                    const float clamped = ClampScroll(s, scroll);
                    CHECK(clamped >= 0 && clamped <= MaxScroll(s) + 0.001f);
                    const long hit = HitCell(s, 1, 1, scroll);
                    CHECK(hit == -1 || (static_cast<std::size_t>(hit) >= v.first && static_cast<std::size_t>(hit) < v.last));
                }
            }
        }
    }
}


std::wstring TabPaths(const bruma::core::ExplorerTabs& t) {
    std::wstring out;
    for (std::size_t i = 0; i < t.Count(); ++i) out += t.At(i).history.Current() + L"|";
    return out;
}

void TabsAndCommandsTests() {
    using namespace bruma::core;

    ExplorerTabs t(L"A");
    CHECK(t.Count() == 1 && t.ActiveIndex() == 0);
    // A new tab starts in the view the settings chose; a duplicate keeps its source's; the first tab is untouched.
    t.SetOpenView(ViewMode::Grid);
    t.Open(L"V");
    CHECK(t.Active().view == ViewMode::Grid && t.At(0).view == ViewMode::Details);
    CHECK(t.Duplicate() == 2 && t.Active().view == ViewMode::Grid);
    t.Close(2);
    t.Close(1);
    t.SetOpenView(ViewMode::Details);
    CHECK(!t.Close(0)); // the last tab stays
    t.Open(L"B");
    t.Open(L"C");
    CHECK(TabPaths(t) == L"A|B|C|" && t.ActiveIndex() == 2);
    t.Activate(0);
    t.Open(L"D"); // opens next to the active one
    CHECK(TabPaths(t) == L"A|D|B|C|" && t.ActiveIndex() == 1);
    t.Activate(3);
    t.Next();
    CHECK(t.ActiveIndex() == 0);
    t.Previous();
    CHECK(t.ActiveIndex() == 3);

    t.Activate(1);
    t.Active().sort.key = SortKey::Size;
    t.Active().history.Visit(L"D2");
    t.Duplicate(); // keeps sort and history
    CHECK(t.ActiveIndex() == 2 && t.Active().sort.key == SortKey::Size && t.Active().history.CanBack());

    t.Activate(3);
    CHECK(t.Close(0)); // closing before the active one keeps the same tab active
    CHECK(t.ActiveIndex() == 2 && t.Active().history.Current() == L"B");
    CHECK(t.Close(t.ActiveIndex()) && t.ActiveIndex() < t.Count());
    CHECK(t.Reopen() && t.Active().history.Current() == L"B");
    while (t.Count() > 1) t.Close(0);
    CHECK(t.Reopen() && t.Reopen());
}

void MoveTabsTest() {
    using namespace bruma::core;
    ExplorerTabs t(L"A");
    t.Open(L"B");
    t.Open(L"C");
    t.Open(L"D");
    t.Activate(1); // B
    t.Move(0, 3);  // A to the end
    CHECK(TabPaths(t) == L"B|C|D|A|" && t.Active().history.Current() == L"B");
    t.Move(3, 0);
    CHECK(TabPaths(t) == L"A|B|C|D|" && t.Active().history.Current() == L"B");
    t.Move(1, 2); // the active tab itself moves
    CHECK(TabPaths(t) == L"A|C|B|D|" && t.Active().history.Current() == L"B");
    t.Move(1, 99); // clamped
    CHECK(TabPaths(t) == L"A|B|D|C|" && t.Active().history.Current() == L"B");

    using namespace bruma::core;
    CHECK(FindCommand(L"NEW_TAB") && FindCommand(L"new_tab")->id == ExplorerCommand::NewTab);
    CHECK(FindCommand(L"nope") == nullptr);
    CHECK(FindByKeys(L"ctrl + t") && FindByKeys(L"ctrl + t")->id == ExplorerCommand::NewTab);
    CHECK(FindByKeys(L"") == nullptr);
    CHECK(FindByKeys(L"ctrl+,") && FindByKeys(L"ctrl+,")->id == ExplorerCommand::ShowMenu);
    // Every command: in enum order, named, labelled, and no two share a name or a default key.
    for (int i = 0; i < kExplorerCommandCount; ++i) {
        const CommandInfo& a = Commands()[i];
        CHECK(static_cast<int>(a.id) == i && !a.name.empty() && !a.label.empty());
        for (int j = i + 1; j < kExplorerCommandCount; ++j) {
            const CommandInfo& b = Commands()[j];
            CHECK(a.name != b.name);
            CHECK(a.defaultKeys.empty() || a.defaultKeys != b.defaultKeys);
        }
    }
}

// The dialog hook writes, reads and removes its registry entries, and leaves another program's alone.
// Runs against a scratch key under HKCU, never the real CLSID keys.
void DialogHookTests() {
    const wchar_t* root = L"Software\\Bruma-test\\Classes";
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::wstring dll = self; // any file that exists
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Bruma-test");

    CHECK(!bruma::platform::DialogHookEnabled(dll, root));
    CHECK(!bruma::platform::EnableDialogHook(dll + L".missing", root)); // a dll that is not there is never registered
    CHECK(!bruma::platform::DialogHookEnabled(dll, root));
    CHECK(bruma::platform::EnableDialogHook(dll, root));
    CHECK(bruma::platform::DialogHookEnabled(dll, root));
    CHECK(!bruma::platform::DialogHookEnabled(dll + L".other", root));
    CHECK(!bruma::platform::DisableDialogHook(dll + L".other", root)); // somebody else's entry stays
    CHECK(bruma::platform::DialogHookEnabled(dll, root));
    CHECK(bruma::platform::DisableDialogHook(dll, root));
    CHECK(!bruma::platform::DialogHookEnabled(dll, root));
    CHECK(bruma::platform::DisableDialogHook(dll, root)); // nothing left: still fine

    // An entry whose dll is gone is removed; one whose dll is there stays.
    CHECK(bruma::platform::EnableDialogHook(dll, root));
    bruma::platform::RemoveStaleDialogHook(root);
    CHECK(bruma::platform::DialogHookEnabled(dll, root));
    const std::wstring gone = dll + L".copy";
    CHECK(CopyFileW(dll.c_str(), gone.c_str(), FALSE));
    CHECK(bruma::platform::EnableDialogHook(gone, root));
    DeleteFileW(gone.c_str());
    bruma::platform::RemoveStaleDialogHook(root);
    CHECK(!bruma::platform::DialogHookEnabled(gone, root));
    CHECK(!bruma::platform::DialogHookEnabled(dll, root));

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Bruma-test");
}

void ChooseTests() {
    using namespace bruma::core;
    // Patterns: ';' lists, * and ?, no case; empty and *.* match everything.
    CHECK(MatchesPatterns(L"photo.PNG", L"*.png;*.jpg") && MatchesPatterns(L"a.jpg", L"*.png; *.jpg"));
    CHECK(!MatchesPatterns(L"a.txt", L"*.png;*.jpg") && !MatchesPatterns(L"png", L"*.png"));
    CHECK(MatchesPatterns(L"anything", L"") && MatchesPatterns(L"a.b", L"*.*") && MatchesPatterns(L"noext", L"*.*"));
    CHECK(MatchesPatterns(L"data1.csv", L"data?.csv") && !MatchesPatterns(L"data12.csv", L"data?.csv"));
    CHECK(MatchesPatterns(L"report.final.docx", L"*.docx") && MatchesPatterns(L"x", L";;*;"));
    // File names.
    CHECK(ValidFileName(L"a.txt") && ValidFileName(L".gitignore") && ValidFileName(L"my file (1).md"));
    CHECK(!ValidFileName(L"") && !ValidFileName(L"a/b") && !ValidFileName(L"a:b") && !ValidFileName(L"a?") && !ValidFileName(L"x.") &&
          !ValidFileName(L"x ") && !ValidFileName(L"a|b") && !ValidFileName(L"q\"z"));
    // Default extension: only when the name has none.
    CHECK(WithDefaultExt(L"note", L"txt") == L"note.txt" && WithDefaultExt(L"note.md", L"txt") == L"note.md");
    CHECK(WithDefaultExt(L"note", L"") == L"note" && WithDefaultExt(L"", L"txt") == L"" && WithDefaultExt(L".env", L"txt") == L".env.txt");
    CHECK(WithDefaultExt(L"end.", L"txt") == L"end.txt");
    // The request survives the text round trip, tabs and new lines included.
    ChooseRequest in;
    in.kind = ChooseKind::Save;
    in.title = L"Save as\tnow";
    in.startDir = L"C:\\Users\\Ada";
    in.fileName = L"a\nb.txt";
    in.defaultExt = L"txt";
    in.filters = {{L"Text", L"*.txt"}, {L"All", L"*.*"}};
    in.filterIndex = 1;
    in.owner = 123456789012ULL;
    ChooseRequest out;
    CHECK(ParseRequest(SerializeRequest(in), out));
    CHECK(out.kind == ChooseKind::Save && out.title == in.title && out.startDir == in.startDir && out.fileName == in.fileName);
    CHECK(out.defaultExt == L"txt" && out.filters.size() == 2 && out.filters[1].patterns == L"*.*" && out.filterIndex == 1 &&
          out.owner == in.owner);
    CHECK(!ParseRequest(L"title\tx\n", out)); // no kind: not a request
    ChooseRequest odd;
    CHECK(ParseRequest(L"kind\topen\nindex\t9\nfilter\tA\t*.a\n", odd) && odd.filterIndex == 0);
    // The answer: one path per line, nothing when cancelled.
    const std::vector<std::wstring> paths = {L"C:\\a b.txt", L"D:\\x\\y.md"};
    {
        int filter = -1;
        CHECK(ParseResult(SerializeResult(paths, 2), &filter) == paths && filter == 2); // the picked file type travels with the paths
        CHECK(ParseResult(SerializeResult({}, 1)).empty());
    }
    CHECK(ParseResult(SerializeResult(paths)) == paths && ParseResult(L"").empty() && ParseResult(SerializeResult({})).empty());
    // The text file the DLL and Bruma hand each other: UTF-8, any script, and it can be rewritten.
    const std::wstring file = (std::filesystem::temp_directory_path() / L"bruma-choose-test.txt").wstring();
    std::wstring back;
    const std::wstring unicode = L"C:\\dir\\\u00e1\u00f1\u4e2d.txt";
    CHECK(bruma::platform::WriteTextFile(file, SerializeResult({unicode})));
    CHECK(bruma::platform::ReadTextFile(file, back) && ParseResult(back) == std::vector<std::wstring>{unicode});
    CHECK(bruma::platform::WriteTextFile(file, L"") && bruma::platform::ReadTextFile(file, back) && back.empty());
    CHECK(!bruma::platform::ReadTextFile(file + L".missing", back));
    std::filesystem::remove(file);
}

void TooltipPlaceTests() {
    using bruma::core::PlaceTooltip;
    using bruma::core::TipRect;
    const TipRect screen{0, 0, 1000, 800};
    // under the control, centred
    TipRect t = PlaceTooltip({100, 100, 140, 130}, 60, 20, screen, 6);
    CHECK(t.left == 90 && t.top == 136 && t.right == 150 && t.bottom == 156);
    // no room below: above it
    t = PlaceTooltip({100, 770, 140, 790}, 60, 20, screen, 6);
    CHECK(t.top == 744 && t.bottom == 764);
    // never past a side
    t = PlaceTooltip({0, 100, 10, 120}, 60, 20, screen, 6);
    CHECK(t.left == 0);
    t = PlaceTooltip({990, 100, 1000, 120}, 60, 20, screen, 6);
    CHECK(t.right == 1000);
}

void ExplorerLayoutTests() {
    using namespace bruma::ui;
    auto inside = [](const D2D1_RECT_F& r, float w, float h) {
        return r.left >= 0 && r.top >= 0 && r.right <= w && r.bottom <= h && r.right >= r.left && r.bottom >= r.top;
    };
    auto overlap = [](const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
        return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
    };
    // 320..4096 DIP wide (100%..300% DPI of common sizes), short and tall.
    for (float w = 320; w <= 4096; w += 97) {
        for (float h : {240.0f, 400.0f, 900.0f, 2160.0f}) {
            for (bool wanted : {true, false}) {
                const ExplorerLayout l = ComputeExplorerLayout(w, h, wanted);
                for (const D2D1_RECT_F* r : {&l.tabs, &l.back, &l.forward, &l.up, &l.view, &l.menu, &l.address, &l.filter, &l.info, &l.counts, &l.sidebar,
                                              &l.content, &l.header, &l.list, &l.status}) {
                    CHECK(inside(*r, w, h));
                }
                CHECK(l.address.right - l.address.left >= kExplorerAddressMinWDip);
                CHECK(!overlap(l.back, l.forward) && !overlap(l.forward, l.up) && !overlap(l.up, l.address));
                CHECK(!overlap(l.address, l.menu) && !overlap(l.tabs, l.menu));
                CHECK(!l.filterShown || !overlap(l.address, l.filter));
                CHECK(!overlap(l.address, l.view) && !overlap(l.address, l.filter));
                CHECK(!overlap(l.filter, l.info) && !overlap(l.info, l.counts) && !overlap(l.counts, l.view) && !overlap(l.info, l.view));
                CHECK(!overlap(l.filter, l.view) && !overlap(l.filter, l.counts));
                CHECK(l.filterShown == (l.status.right - l.status.left >= kExplorerStatusFullMinWDip));
                CHECK(!l.sidebarShown || !overlap(l.sidebar, l.content));
                CHECK(l.sidebarShown == (wanted && w >= kExplorerSidebarMinWindowDip));
                CHECK(!overlap(l.tabs, l.address) && !overlap(l.tabs, l.content));
                for (const D2D1_RECT_F* r : {&l.minimize, &l.maximize, &l.closeBtn}) {
                    CHECK(inside(*r, w, h) && !overlap(*r, l.tabs) && !overlap(*r, l.address) && !overlap(*r, l.filter));
                }
                CHECK(!overlap(l.minimize, l.maximize) && !overlap(l.maximize, l.closeBtn));
                CHECK(l.closeBtn.right == w && l.closeBtn.top == 0);
                CHECK(!overlap(l.header, l.list) && !overlap(l.list, l.status));
                if (h >= 240) CHECK(l.list.bottom <= l.status.top + 0.001f);
                ExplorerLayout c = l;
                AddCarouselCovers(c);
                CHECK(inside(c.cover, w, h) && inside(c.list, w, h) && inside(c.header, w, h));
                CHECK(!overlap(c.cover, c.status) && c.list.bottom == c.list.top && c.cover.bottom == c.status.top);
            }
        }
    }
    // The choose footer: everything inside the window and clear of the cards and of each other.
    for (float w = 320; w <= 4096; w += 97) {
        for (float h : {240.0f, 400.0f, 900.0f}) {
            const ExplorerLayout l = ComputeExplorerLayout(w, h, true, kExplorerFooterHDip);
            for (const D2D1_RECT_F* r : {&l.footer, &l.chooseName, &l.chooseOk, &l.chooseCancel}) CHECK(inside(*r, w, h));
            CHECK(!overlap(l.chooseName, l.chooseOk) && !overlap(l.chooseOk, l.chooseCancel) && !overlap(l.chooseName, l.chooseCancel));
            CHECK(l.chooseName.right - l.chooseName.left >= 100.0f);
            CHECK(!overlap(l.footer, l.content) && !overlap(l.footer, l.sidebar));
            if (l.chooseType.right > l.chooseType.left) {
                CHECK(inside(l.chooseType, w, h) && !overlap(l.chooseType, l.chooseName) && !overlap(l.chooseType, l.chooseOk));
            }
            CHECK((l.chooseType.right > l.chooseType.left) == (w >= kExplorerFooterTypeMinWindowDip));
            const ExplorerLayout plain = ComputeExplorerLayout(w, h, true);
            CHECK(plain.footer.bottom == plain.footer.top && plain.content.bottom > l.content.bottom - 0.001f);
        }
    }
    const DetailColumns wide = ComputeDetailColumns(900);
    CHECK(wide.size > 0 && wide.type > 0 && wide.modified > 0);
    CHECK_NEAR(wide.name + wide.size + wide.type + wide.modified, 900.0f, 0.001f);
    const DetailColumns narrow = ComputeDetailColumns(300);
    CHECK(narrow.size == 0 && narrow.type == 0 && narrow.modified == 0 && narrow.name == 300.0f);
    for (float w = 0; w < 2000; w += 13) {
        const DetailColumns c = ComputeDetailColumns(w);
        CHECK(c.name >= 0 && c.name + c.size + c.type + c.modified <= w + 0.001f + (w < 0 ? 0 : 0));
    }
}


void FileIconTests() {
    using namespace bruma::platform;

    // Keys: plain types share by extension, programs and thumbnails do not.
    CHECK(IconKey(L"C:\\a\\x.TXT", false, 20, false, 1) == IconKey(L"C:\\b\\y.txt", false, 20, false, 2));
    CHECK(IconKey(L"C:\\a\\x.txt", false, 20, false, 1) != IconKey(L"C:\\a\\x.md", false, 20, false, 1));
    CHECK(IconKey(L"C:\\a\\x.txt", false, 20, false, 1) != IconKey(L"C:\\a\\x.txt", false, 32, false, 1));
    CHECK(IconKey(L"C:\\a\\x.exe", false, 20, false, 1) != IconKey(L"C:\\b\\x.exe", false, 20, false, 1));
    CHECK(IconKey(L"C:\\a\\p.png", false, 20, true, 1) != IconKey(L"C:\\a\\p.png", false, 20, true, 2)); // changed file
    CHECK(IconKey(L"C:\\a\\p.png", false, 20, false, 1) == IconKey(L"C:\\b\\q.png", false, 20, false, 9)); // plain icon: shared
    CHECK(IconKey(L"C:\\a", true, 20, false, 1) == IconKey(L"C:\\b", true, 20, false, 2));
    CHECK(IconKey(L"C:\\", true, 20, false, 1) != IconKey(L"D:\\", true, 20, false, 1));
    CHECK(IconKey(L"C:\\a.b\\file", false, 20, false, 1) == IconKey(L"C:\\z\\other", false, 20, false, 1)); // no extension

    // A live fetch from the shell, through the worker threads.
    Scratch scratch;
    Touch(scratch.dir / L"note.txt", "hi");
    std::filesystem::create_directories(scratch.dir / L"folder");
    FileIcons icons;
    std::atomic<int> ready{0};
    icons.Start([&] { ++ready; }, 2);
    const std::wstring file = (scratch.dir / L"note.txt").wstring();
    const std::wstring folder = (scratch.dir / L"folder").wstring();
    CHECK(icons.Get(file, false, 32, false, 1) == nullptr); // first ask: queued, nothing yet
    icons.Get(folder, true, 32, false, 1);
    std::shared_ptr<const FileImage> a, b;
    for (int i = 0; i < 100 && !(a && b); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        a = icons.Get(file, false, 32, false, 1);
        b = icons.Get(folder, true, 32, false, 1);
    }
    CHECK(a != nullptr); // the file type icon
    CHECK(b != nullptr); // the folder icon
    CHECK(ready > 0);
    if (a && b) {
        CHECK(a->width >= 16 && a->width == a->height && a->bgra.size() == static_cast<std::size_t>(a->width * a->height * 4));
        CHECK(a->id != b->id && a->id != 0);
        CHECK(icons.Get(file, false, 32, false, 5) == a); // same type, same answer from the cache
    }
    // A big picture comes back no larger than asked for, and a network path is not sent to the shell.
    {
        const int w = 300, h = 150, stride = w * 3; // 24-bit rows are 4-byte aligned: 900 is already
        std::string bmp(54, '\0');
        const auto put = [&](std::size_t at, unsigned v, int n) { for (int i = 0; i < n; ++i) bmp[at + i] = static_cast<char>((v >> (8 * i)) & 0xFF); };
        bmp[0] = 'B'; bmp[1] = 'M';
        put(2, 54 + stride * h, 4); put(10, 54, 4); put(14, 40, 4); put(18, w, 4); put(22, h, 4); put(26, 1, 2); put(28, 24, 2);
        put(34, stride * h, 4);
        bmp.append(static_cast<std::size_t>(stride) * h, static_cast<char>(0x80));
        std::ofstream((scratch.dir / L"wide.bmp"), std::ios::binary) << bmp;
        const std::wstring picture = (scratch.dir / L"wide.bmp").wstring();
        std::shared_ptr<const FileImage> big;
        for (int i = 0; i < 100 && !big; ++i) {
            big = icons.Get(picture, false, 64, true, 1);
            if (!big) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        CHECK(big != nullptr);
        if (big) CHECK((std::max)(big->width, big->height) <= 64 && big->width > 0 && big->height > 0);
        icons.Get(L"\\\\no-such-host\\share\\a.zzqq", false, 32, false, 1);
        std::shared_ptr<const FileImage> net;
        for (int i = 0; i < 40; ++i) { // answered with "nothing" quickly, not after a network timeout
            net = icons.Get(L"\\\\no-such-host\\share\\a.zzqq", false, 32, false, 1);
            if (net) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        CHECK(net == nullptr);
    }
    icons.Cancel();
    icons.Stop();
    icons.Stop(); // twice is fine
}


void SessionTests() {
    using namespace bruma::core;

    SessionState s;
    s.active = 1;
    s.tabs.push_back({L"C:\\Users\\Ada", SortSpec{}, ViewMode::Details, false});
    SortSpec bySize;
    bySize.key = SortKey::Size;
    bySize.ascending = false;
    s.tabs.push_back({L"D:\\Photos", bySize, ViewMode::Grid, true});
    s.tabs.push_back({L"", SortSpec{}, ViewMode::Details, false}); // This PC

    const SessionState back = ParseSession(SerializeSession(s));
    CHECK(back.tabs.size() == 3 && back.active == 1);
    if (back.tabs.size() == 3) {
        CHECK(back.tabs[0].path == L"C:\\Users\\Ada" && back.tabs[0].view == ViewMode::Details && !back.tabs[0].showHidden);
        CHECK(back.tabs[1].path == L"D:\\Photos" && back.tabs[1].sort.key == SortKey::Size && !back.tabs[1].sort.ascending);
        CHECK(back.tabs[1].view == ViewMode::Grid && back.tabs[1].showHidden);
        CHECK(back.tabs[2].path.empty());
    }

    CHECK(ParseSession(L"").tabs.empty());
    CHECK(ParseSession(L"garbage\nnot a line\n=\n").tabs.empty());
    // Bad lines are skipped, the good ones kept; a missing field takes its default.
    SessionState mixed = ParseSession(L"active=0\ntab=C:\\a\nbogus=1\ntab=C:\\b\t99\t1\t0\t0\ntab\n");
    CHECK(mixed.tabs.size() == 2 && mixed.tabs[0].path == L"C:\\a" && mixed.tabs[0].sort.key == SortKey::Name);
    CHECK(mixed.tabs.size() == 2 && mixed.tabs[1].sort.key == SortKey::Name); // an unknown sort key falls back
    // active is brought inside the list.
    CHECK(ParseSession(L"active=7\ntab=C:\\a\ntab=C:\\b\n").active == 1);
    CHECK(ParseSession(L"active=-3\ntab=C:\\a\n").active == 0);
    // Line endings of either kind, and a cap on the number of tabs.
    CHECK(ParseSession(L"active=0\r\ntab=C:\\a\r\ntab=C:\\b\r\n").tabs.size() == 2);
    std::wstring many;
    for (int i = 0; i < 100; ++i) many += L"tab=C:\\" + std::to_wstring(i) + L"\n";
    CHECK(ParseSession(many).tabs.size() == kMaxSessionTabs);

    // From live tabs and back.
    ExplorerTabs tabs(L"C:\\one");
    tabs.Active().sort.key = SortKey::Modified;
    tabs.Active().showHidden = true;
    tabs.Open(L"C:\\two");
    tabs.Active().view = ViewMode::Grid;
    const SessionState captured = CaptureSession(tabs);
    CHECK(captured.tabs.size() == 2 && captured.active == 1 && captured.tabs[0].sort.key == SortKey::Modified);
    ExplorerTabs restored = RestoreSession(captured, L"C:\\home");
    CHECK(restored.Count() == 2 && restored.ActiveIndex() == 1);
    CHECK(restored.At(0).history.Current() == L"C:\\one" && restored.At(0).showHidden && restored.At(0).sort.key == SortKey::Modified);
    CHECK(restored.At(1).history.Current() == L"C:\\two" && restored.At(1).view == ViewMode::Grid);
    CHECK(!restored.At(1).history.CanBack()); // a restored tab starts with a clean history
    ExplorerTabs empty = RestoreSession(SessionState{}, L"C:\\home");
    CHECK(empty.Count() == 1 && empty.Active().history.Current() == L"C:\\home");
}

void BandTests() {
    using namespace bruma::ui;

    ListMetrics m;
    m.count = 100;
    m.cellHeight = 20;
    m.viewportWidth = 300;
    m.viewportHeight = 100;
    std::vector<std::size_t> hit = CellsInRect(m, 10, 25, 50, 65);
    CHECK(hit.size() == 3 && hit[0] == 1 && hit[2] == 3);
    CHECK(CellsInRect(m, 50, 65, 10, 25).size() == 3); // corners in any order
    CHECK(CellsInRect(m, 400, 0, 500, 100).empty());    // right of the list
    CHECK(CellsInRect(m, 0, 5000, 10, 6000).empty());   // below the last row
    CHECK(CellsInRect(m, -50, -50, 5, 5).size() == 1);  // dragged from outside the top-left

    ListMetrics g;
    g.count = 4;
    g.columns = 3;
    g.cellWidth = 100;
    g.cellHeight = 80;
    g.viewportWidth = 350;
    g.viewportHeight = 200;
    CHECK(CellsInRect(g, 90, 70, 210, 90).size() == 4); // cells 0..3: the grid has only four
    hit = CellsInRect(g, 110, 0, 190, 10);
    CHECK(hit.size() == 1 && hit[0] == 1);
    CHECK(CellsInRect(g, 310, 0, 340, 100).empty());    // the gap right of the columns
    hit = CellsInRect(g, 10, 90, 20, 100);
    CHECK(hit.size() == 1 && hit[0] == 3);

    bruma::core::Selection s;
    s.Reset(10);
    s.Click(1);
    s.BeginBand(true);
    s.BandRows({4, 6, 7});
    CHECK(s.SelectedCount() == 4 && s.IsSelected(1) && s.IsSelected(4) && s.IsSelected(7));
    s.BandRows({5});
    CHECK(s.SelectedCount() == 2 && s.IsSelected(1) && s.IsSelected(5) && !s.IsSelected(4));
    s.BeginBand(false);
    s.BandRows({2, 99}); // a row that does not exist is ignored
    CHECK(s.SelectedCount() == 1 && s.IsSelected(2) && !s.IsSelected(1));
}


void FilePlanTests() {
    using namespace bruma::core;
    // Same volume, and what a drop does with it.
    CHECK(SameVolume(L"C:\\a", L"c:\\b\\c") && !SameVolume(L"C:\\a", L"D:\\a"));
    CHECK(SameVolume(L"\\\\srv\\share\\a", L"\\\\SRV\\Share\\b\\c") && !SameVolume(L"\\\\srv\\share\\a", L"\\\\srv\\other\\a"));
    CHECK(!SameVolume(L"C:\\a", L"\\\\srv\\share\\a") && !SameVolume(L"", L"") && !SameVolume(L"relative", L"relative"));
    CHECK(ChooseDropOp(false, false, true, true, true) == DropOp::Move);   // same drive: move
    CHECK(ChooseDropOp(false, false, false, true, true) == DropOp::Copy);  // another drive: copy
    CHECK(ChooseDropOp(true, false, true, true, true) == DropOp::Copy);    // Ctrl forces a copy
    CHECK(ChooseDropOp(false, true, false, true, true) == DropOp::Move);   // Shift forces a move
    CHECK(ChooseDropOp(true, true, true, true, true) == DropOp::Copy);     // both: Ctrl wins
    CHECK(ChooseDropOp(false, false, true, true, false) == DropOp::Copy);  // the source allows only a copy
    CHECK(ChooseDropOp(false, false, false, false, true) == DropOp::Move); // the source allows only a move
    CHECK(ChooseDropOp(false, false, true, false, false) == DropOp::None);
    using namespace bruma::core;

    // Names Windows accepts and rejects.
    CHECK(NameProblem(L"report.txt").empty());
    CHECK(NameProblem(L".gitignore").empty());
    CHECK(NameProblem(L"a b (2).tar.gz").empty());
    CHECK(!NameProblem(L"").empty());
    CHECK(!NameProblem(L"   ").empty());
    for (const wchar_t* bad : {L"a<b", L"a>b", L"a:b", L"a\"b", L"a/b", L"a\\b", L"a|b", L"a?b", L"a*b", L"a\tb"}) {
        CHECK(!NameProblem(bad).empty());
    }
    CHECK(!NameProblem(L"name ").empty());  // trailing space
    CHECK(!NameProblem(L"name.").empty());  // trailing dot
    CHECK(!NameProblem(L".").empty() && !NameProblem(L"..").empty());
    for (const wchar_t* device : {L"CON", L"con", L"NUL", L"aux.txt", L"COM1", L"lpt9.log", L"PRN"}) {
        CHECK(!NameProblem(device).empty());
    }
    CHECK(NameProblem(L"console").empty() && NameProblem(L"com10").empty() && NameProblem(L"nulled.txt").empty());
    CHECK(NameProblem(std::wstring(255, L'a')).empty());
    CHECK(!NameProblem(std::wstring(256, L'a')).empty());

    // What an inline rename selects at first.
    CHECK(StemLength(L"report.final.txt", false) == 12);
    CHECK(StemLength(L"report.final.txt", true) == 16); // a folder: all of it
    CHECK(StemLength(L".gitignore", false) == 10);
    CHECK(StemLength(L"README", false) == 6);
    CHECK(StemLength(L"trailing.", false) == 9);
    CHECK(StemLength(L"", false) == 0);

    // Next free name.
    const auto taken = [](std::vector<std::wstring> names) {
        return [names](const std::wstring& n) {
            for (const std::wstring& t : names) {
                if (_wcsicmp(t.c_str(), n.c_str()) == 0) return true;
            }
            return false;
        };
    };
    CHECK(UniqueName(L"a.txt", false, taken({})) == L"a.txt");
    CHECK(UniqueName(L"a.txt", false, taken({L"a.txt"})) == L"a (2).txt");
    CHECK(UniqueName(L"a.txt", false, taken({L"A.TXT", L"a (2).txt"})) == L"a (3).txt"); // ignoring case
    CHECK(UniqueName(L"photos", true, taken({L"photos"})) == L"photos (2)");
    CHECK(UniqueName(L"v1.2", true, taken({L"v1.2"})) == L"v1.2 (2)");                   // a folder has no extension
    CHECK(UniqueName(L".env", false, taken({L".env"})) == L".env (2)");                  // a dot file is all stem
    CHECK(UniqueName(L"noext", false, taken({L"noext"})) == L"noext (2)");
    CHECK(UniqueName(L"a.tar.gz", false, taken({L"a.tar.gz"})) == L"a.tar (2).gz");

    // Folders the explorer refuses to delete, move or rename.
    const std::vector<std::wstring> keep = {L"C:\\Windows", L"C:\\Users\\Ada", L"C:\\Program Files"};
    CHECK(IsProtectedFolder(L"C:\\", keep) && IsProtectedFolder(L"d:", keep) && IsProtectedFolder(L"D:\\", keep));
    CHECK(IsProtectedFolder(L"c:\\windows\\", keep) && IsProtectedFolder(L"C:\\USERS\\ADA", keep));
    CHECK(!IsProtectedFolder(L"C:\\Windows\\Temp", keep) && !IsProtectedFolder(L"C:\\Users\\Ada\\Documents", keep));
    CHECK(!IsProtectedFolder(L"C:\\Windows2", keep) && !IsProtectedFolder(L"C:\\Users", keep) && !IsProtectedFolder(L"", keep));
    CHECK(IsProtectedFolder(L"\\\\srv\\share", keep) && IsProtectedFolder(L"\\\\srv\\share\\", keep));
    CHECK(!IsProtectedFolder(L"\\\\srv\\share\\docs", keep));
    CHECK(IsProtectedFolder(L"\\\\srv\\share\\docs", {L"\\\\srv\\share\\docs"})); // below a share root, but listed
    CHECK(IsInsideFolder(L"C:\\a\\b", L"c:\\A") && IsInsideFolder(L"C:\\a", L"C:\\a\\") && !IsInsideFolder(L"C:\\ab", L"C:\\a"));
    CHECK(!IsProtectedFolder(L"C:\\Windows", {})); // the list is what the platform says

    // Planning a transfer.
    const auto none =[](const std::wstring&) { return false; };
    const std::vector<TransferSource> two = {{L"C:\\src\\a.txt", false}, {L"C:\\src\\docs", true}};

    TransferPlan p = PlanTransfer(TransferKind::Copy, two, L"C:\\dest", Conflict::Ask, none);
    CHECK(p.error.empty() && p.items.size() == 2 && p.skipped.empty() && p.conflicts.empty());
    CHECK(p.items.size() == 2 && p.items[0].source == L"C:\\src\\a.txt" && p.items[0].destName == L"a.txt" && !p.items[0].replace);
    CHECK(p.items.size() == 2 && p.items[1].destName == L"docs");

    // A name that is taken, under each policy.
    const auto hasA = [](const std::wstring& path) { return _wcsicmp(path.c_str(), L"C:\\dest\\A.TXT") == 0; };
    p = PlanTransfer(TransferKind::Copy, two, L"C:\\dest", Conflict::Ask, hasA);
    CHECK(p.items.size() == 1 && p.items[0].destName == L"docs" && p.conflicts.size() == 1 && p.conflicts[0] == L"C:\\src\\a.txt");
    p = PlanTransfer(TransferKind::Copy, two, L"C:\\dest", Conflict::Replace, hasA);
    CHECK(p.items.size() == 2 && p.items[0].replace && p.items[0].destName == L"a.txt" && !p.items[1].replace && p.conflicts.empty());
    p = PlanTransfer(TransferKind::Move, two, L"C:\\dest", Conflict::KeepBoth, hasA);
    CHECK(p.items.size() == 2 && p.items[0].destName == L"a (2).txt" && !p.items[0].replace);
    p = PlanTransfer(TransferKind::Copy, two, L"C:\\dest", Conflict::Skip, hasA);
    CHECK(p.items.size() == 1 && p.items[0].destName == L"docs" && p.skipped.size() == 1 && p.skipped[0] == L"C:\\src\\a.txt");

    // A folder never goes into itself or below itself, whatever the policy.
    p = PlanTransfer(TransferKind::Move, {{L"C:\\src\\docs", true}}, L"C:\\src\\docs", Conflict::Replace, none);
    CHECK(!p.error.empty() && p.items.empty());
    p = PlanTransfer(TransferKind::Copy, {{L"C:\\src\\docs", true}}, L"C:\\src\\docs\\deep\\er", Conflict::KeepBoth, none);
    CHECK(!p.error.empty() && p.items.empty());
    p = PlanTransfer(TransferKind::Copy, {{L"C:\\src\\docs", true}}, L"c:\\SRC\\DOCS\\x", Conflict::Ask, none); // ignoring case
    CHECK(!p.error.empty());
    p = PlanTransfer(TransferKind::Copy, {{L"C:\\src\\docs", true}}, L"C:\\src\\docs2", Conflict::Ask, none); // a sibling that shares a prefix
    CHECK(p.error.empty() && p.items.size() == 1);
    p = PlanTransfer(TransferKind::Copy, {{L"C:\\src\\a.txt", false}}, L"C:\\src\\a.txt", Conflict::Ask, none); // a file is not a folder
    CHECK(p.error.empty());

    // The same folder: a move does nothing, a copy makes a duplicate under a free name.
    const auto inSrc = [](const std::wstring& path) { return _wcsicmp(path.c_str(), L"C:\\src\\a.txt") == 0; };
    p = PlanTransfer(TransferKind::Move, {{L"C:\\src\\a.txt", false}}, L"C:\\src", Conflict::Replace, inSrc);
    CHECK(p.items.empty() && p.skipped.size() == 1 && p.error.empty());
    p = PlanTransfer(TransferKind::Copy, {{L"C:\\src\\a.txt", false}}, L"C:\\src\\", Conflict::Replace, inSrc);
    CHECK(p.items.size() == 1 && p.items[0].destName == L"a (2).txt" && !p.items[0].replace && p.conflicts.empty());

    // Two sources with one name never land on each other.
    const std::vector<TransferSource> same = {{L"C:\\one\\n.txt", false}, {L"C:\\two\\n.txt", false}};
    p = PlanTransfer(TransferKind::Copy, same, L"C:\\dest", Conflict::KeepBoth, none);
    CHECK(p.items.size() == 2 && p.items[0].destName == L"n.txt" && p.items[1].destName == L"n (2).txt");
    p = PlanTransfer(TransferKind::Copy, same, L"C:\\dest", Conflict::Ask, none);
    CHECK(p.items.size() == 1 && p.conflicts.size() == 1 && p.conflicts[0] == L"C:\\two\\n.txt");
    p = PlanTransfer(TransferKind::Copy, same, L"C:\\dest", Conflict::Replace, none);
    CHECK(p.items.size() == 1 && p.skipped.size() == 1); // replacing one pick with the other would lose data: the second is left out

    // Nothing to do, and a drive root as destination.
    p = PlanTransfer(TransferKind::Copy, {}, L"C:\\dest", Conflict::Ask, none);
    CHECK(p.items.empty() && p.error.empty());
    p = PlanTransfer(TransferKind::Copy, {{L"D:\\x.txt", false}}, L"C:\\", Conflict::Ask, none);
    CHECK(p.items.size() == 1 && p.items[0].destName == L"x.txt");
    p = PlanTransfer(TransferKind::Copy, {{L"D:\\x.txt", false}}, L"", Conflict::Ask, none); // "This PC" is not a folder
    CHECK(!p.error.empty());
}


std::string Slurp(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// Real file operations, only ever inside a scratch folder of this process.
void FileOpsTests() {
    namespace fs = std::filesystem;
    using namespace bruma;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    {
        Scratch s;
        platform::OpOptions quiet;
        quiet.unattended = true;
        const fs::path src = s.dir / L"src", dst = s.dir / L"dst", other = s.dir / L"other";
        fs::create_directories(src / L"tree" / L"inner");
        fs::create_directories(dst);
        fs::create_directories(other);
        Touch(src / L"a.txt", "AAA");
        Touch(src / L"b.txt", "BBB");
        Touch(src / L"tree" / L"inner" / L"deep.txt", "DEEP");
        Touch(other / L"a.txt", "NEW");
        const auto item = [](const fs::path& source, const wchar_t* name, bool replace = false) {
            return core::PlannedItem{source.wstring(), name, replace};
        };

        // Copy: the original stays, the copy has the same content; a folder comes with what is in it.
        platform::OpResult r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"a.txt", L"a.txt")}, dst.wstring(), quiet);
        CHECK(r.ok && r.error.empty());
        CHECK(Slurp(dst / L"a.txt") == "AAA" && Slurp(src / L"a.txt") == "AAA");
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"tree", L"tree")}, dst.wstring(), quiet);
        CHECK(r.ok && Slurp(dst / L"tree" / L"inner" / L"deep.txt") == "DEEP" && fs::exists(src / L"tree" / L"inner"));
        // The destination name is the planned one, not the source's.
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"b.txt", L"b copy.txt")}, dst.wstring(), quiet);
        CHECK(r.ok && Slurp(dst / L"b copy.txt") == "BBB");

        // Move: the source is gone.
        r = platform::TransferItems(core::TransferKind::Move, {item(src / L"b.txt", L"b.txt")}, dst.wstring(), quiet);
        CHECK(r.ok && Slurp(dst / L"b.txt") == "BBB" && !fs::exists(src / L"b.txt"));

        // A name that was taken after the plan was made is never overwritten: both survive.
        r = platform::TransferItems(core::TransferKind::Copy, {item(other / L"a.txt", L"a.txt", false)}, dst.wstring(), quiet);
        CHECK(r.ok && Slurp(dst / L"a.txt") == "AAA"); // the existing one is intact
        std::size_t withA = 0;
        std::string newcomer;
        for (const auto& e : fs::directory_iterator(dst)) {
            const std::wstring n = e.path().filename().wstring();
            if (n != L"a.txt" && n.rfind(L"a", 0) == 0) {
                ++withA;
                newcomer = Slurp(e.path());
            }
        }
        CHECK(withA == 1 && newcomer == "NEW");

        // Replace overwrites, and only when the plan says so.
        r = platform::TransferItems(core::TransferKind::Copy, {item(other / L"a.txt", L"a.txt", true)}, dst.wstring(), quiet);
        CHECK(r.ok && Slurp(dst / L"a.txt") == "NEW" && Slurp(other / L"a.txt") == "NEW");

        // Things that are not there, and nothing to do.
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"ghost.txt", L"ghost.txt")}, dst.wstring(), quiet);
        CHECK(!r.ok && !r.error.empty() && !fs::exists(dst / L"ghost.txt"));
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"a.txt", L"a.txt")}, (s.dir / L"nowhere").wstring(), quiet);
        CHECK(!r.ok && !r.error.empty());
        CHECK(platform::TransferItems(core::TransferKind::Copy, {}, dst.wstring(), quiet).ok);

        // Rename.
        r = platform::RenameItem((dst / L"b copy.txt").wstring(), L"renamed.txt", quiet);
        CHECK(r.ok && Slurp(dst / L"renamed.txt") == "BBB" && !fs::exists(dst / L"b copy.txt"));
        r = platform::RenameItem((dst / L"renamed.txt").wstring(), L"RENAMED.txt", quiet); // only the case changes
        CHECK(r.ok);
        bool upper = false;
        for (const auto& e : fs::directory_iterator(dst)) upper = upper || e.path().filename() == L"RENAMED.txt";
        CHECK(upper);
        r = platform::RenameItem((dst / L"RENAMED.txt").wstring(), L"a.txt", quiet); // onto another item
        CHECK(!r.ok && !r.error.empty() && Slurp(dst / L"a.txt") == "NEW" && fs::exists(dst / L"RENAMED.txt"));
        r = platform::RenameItem((dst / L"RENAMED.txt").wstring(), L"bad|name.txt", quiet);
        CHECK(!r.ok && fs::exists(dst / L"RENAMED.txt"));
        r = platform::RenameItem((dst / L"ghost.txt").wstring(), L"x.txt", quiet);
        CHECK(!r.ok);

        // Create: a new item, never an existing one.
        r = platform::CreateFolder(dst.wstring(), L"New folder");
        CHECK(r.ok && fs::is_directory(dst / L"New folder"));
        CHECK(!platform::CreateFolder(dst.wstring(), L"New folder").ok);
        Touch(dst / L"keep.txt", "KEEP");
        CHECK(!platform::CreateEmptyFile(dst.wstring(), L"keep.txt").ok && Slurp(dst / L"keep.txt") == "KEEP");
        CHECK(platform::CreateEmptyFile(dst.wstring(), L"fresh.txt").ok && fs::exists(dst / L"fresh.txt") && fs::file_size(dst / L"fresh.txt") == 0);
        CHECK(!platform::CreateEmptyFile(dst.wstring(), L"con").ok && !platform::CreateFolder(dst.wstring(), L"a:b").ok);

        // The guard: a protected folder is refused by every destructive call, and still stands after.
        const fs::path guarded = s.dir / L"guarded";
        fs::create_directories(guarded);
        Touch(guarded / L"inside.txt", "IN");
        platform::AddProtectedFolder(guarded.wstring());
        const auto& keep = platform::ProtectedFolders();
        CHECK(std::find(keep.begin(), keep.end(), guarded.wstring()) != keep.end());
        CHECK(!platform::TrashItems({guarded.wstring()}, quiet).ok);
        CHECK(!platform::DeleteItemsPermanently({guarded.wstring()}, quiet).ok);
        CHECK(!platform::RenameItem(guarded.wstring(), L"moved", quiet).ok);
        r = platform::TransferItems(core::TransferKind::Move, {item(guarded, L"guarded")}, dst.wstring(), quiet);
        CHECK(!r.ok && r.hr == E_ACCESSDENIED);
        CHECK(Slurp(guarded / L"inside.txt") == "IN" && !fs::exists(dst / L"guarded") && !fs::exists(s.dir / L"moved"));
        // The same place spelled another way is the same place, for the planner and for the guard.
        const std::wstring base = platform::CanonicalPath(dst.wstring());
        const auto same = [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; };
        std::wstring slashed = dst.wstring();
        std::replace(slashed.begin(), slashed.end(), L'\\', L'/');
        CHECK(same(platform::CanonicalPath(dst.wstring() + L"\\.\\x\\..\\y"), base + L"\\y"));
        CHECK(same(platform::CanonicalPath(slashed + L"/sub/../z"), base + L"\\z"));
        CHECK(same(platform::CanonicalPath(L"\\\\?\\" + dst.wstring()), base));
        CHECK(same(platform::CanonicalPath(dst.wstring() + L"\\"), base));
        CHECK(platform::CanonicalPath(L"").empty());
        std::wstring guardedSlashed = guarded.wstring();
        std::replace(guardedSlashed.begin(), guardedSlashed.end(), L'\\', L'/');
        CHECK(!platform::RenameItem(guarded.wstring() + L"\\.", L"moved", quiet).ok);
        CHECK(!platform::TrashItems({guarded.wstring() + L"\\..\\guarded"}, quiet).ok);
        CHECK(!platform::DeleteItemsPermanently({guardedSlashed}, quiet).ok);
        CHECK(!platform::RenameItem(L"\\\\?\\" + guarded.wstring(), L"moved", quiet).ok);
        CHECK(Slurp(guarded / L"inside.txt") == "IN" && !fs::exists(s.dir / L"moved"));
        // A junction to a protected folder is that folder.
        const fs::path jnk = s.dir / L"jnk";
        const std::wstring mklink = L"cmd /c mklink /J \"" + jnk.wstring() + L"\" \"" + guarded.wstring() + L"\" >nul 2>&1";
        _wsystem(mklink.c_str());
        if (fs::exists(jnk)) {
            CHECK(!platform::RenameItem(jnk.wstring(), L"j2", quiet).ok);
            CHECK(!platform::TrashItems({jnk.wstring()}, quiet).ok);
            RemoveDirectoryW(jnk.c_str()); // only the link goes
            CHECK(!fs::exists(jnk) && Slurp(guarded / L"inside.txt") == "IN");
        }
        // Replacing into a protected folder is refused, whatever else is in the job.
        fs::create_directories(other / L"guarded");
        Touch(other / L"guarded" / L"payload.txt", "PAY");
        r = platform::TransferItems(core::TransferKind::Copy, {item(other / L"guarded", L"guarded", true)}, s.dir.wstring(), quiet);
        CHECK(!r.ok && r.hr == E_ACCESSDENIED && !fs::exists(guarded / L"payload.txt"));
        // An item never replaces itself, however its folder is spelled.
        r = platform::TransferItems(core::TransferKind::Move, {item(src / L"a.txt", L"a.txt", true)}, (src / L".").wstring(), quiet);
        CHECK(!r.ok && Slurp(src / L"a.txt") == "AAA");
        // Nor a folder that contains it: moving anc\mid over anc would delete mid with it.
        fs::create_directories(s.dir / L"anc" / L"mid");
        Touch(s.dir / L"anc" / L"mid" / L"keep.txt", "KEEP");
        r = platform::TransferItems(core::TransferKind::Move, {item(s.dir / L"anc" / L"mid", L"anc", true)}, s.dir.wstring(), quiet);
        CHECK(!r.ok && Slurp(s.dir / L"anc" / L"mid" / L"keep.txt") == "KEEP");
        // A folder never goes into itself, even through a ".." in the destination.
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"tree", L"tree2")}, (src / L"tree" / L"inner").wstring() + L"\\..\\inner", quiet);
        CHECK(!r.ok && !fs::exists(src / L"tree" / L"inner" / L"tree2"));
        // A job that cannot be done in full is refused before any of it is.
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"a.txt", L"extra.txt"), item(src / L"ghost", L"g", true)}, dst.wstring(), quiet);
        CHECK(!r.ok && !fs::exists(dst / L"extra.txt"));
        // A job reports how many items it did.
        r = platform::TransferItems(core::TransferKind::Copy, {item(src / L"a.txt", L"c1.txt"), item(src / L"a.txt", L"c2.txt")}, dst.wstring(), quiet);
        CHECK(r.ok && r.done == 2);
        // New items need a real folder to go in.
        CHECK(!platform::CreateFolder(L"", L"x").ok && !platform::CreateEmptyFile(L"", L"x.txt").ok);
        CHECK(!platform::CreateFolder((s.dir / L"nowhere").wstring(), L"x").ok);

        // What is inside a protected folder is the user's to change.
        CHECK(platform::DeleteItemsPermanently({(guarded / L"inside.txt").wstring()}, quiet).ok && !fs::exists(guarded / L"inside.txt"));

        // Delete: to the Recycle Bin, and for good.
        Touch(dst / L"bin.txt", "BIN");
        r = platform::TrashItems({(dst / L"bin.txt").wstring()}, quiet);
        CHECK(r.ok && !fs::exists(dst / L"bin.txt"));
        // The CI runner's scratch drive has no Recycle Bin to restore from; everywhere else this runs.
        if (GetEnvironmentVariableW(L"CI", nullptr, 0) == 0) {
            // Undoing a delete: it comes back from the Recycle Bin to the same place, with its content.
            r = platform::RestoreFromRecycleBin((dst / L"bin.txt").wstring(), nullptr);
            CHECK(r.ok && fs::exists(dst / L"bin.txt") && Slurp(dst / L"bin.txt") == "BIN");
            CHECK(!platform::RestoreFromRecycleBin((dst / L"never-deleted.txt").wstring(), nullptr).ok); // nothing from there in the bin
            CHECK(!platform::RestoreFromRecycleBin(L"no-folder", nullptr).ok);
            CHECK(platform::TrashItems({(dst / L"bin.txt").wstring()}, quiet).ok); // leave the scratch as it was
            { // the bin view lists it: original name, the folder it came from, and when it was deleted
                bool listed = false;
                for (const core::FsEntry& e : platform::ListRecycleBin()) {
                    if (e.name == L"bin.txt" && _wcsicmp(e.origin.c_str(), dst.wstring().c_str()) == 0 && e.modified > 0 && !e.dir) listed = true;
                }
                CHECK(listed);
            }
        }
        Touch(dst / L"gone.txt", "GONE");
        CHECK(platform::DeleteItemsPermanently({(dst / L"gone.txt").wstring()}, quiet).ok && !fs::exists(dst / L"gone.txt"));
        CHECK(!platform::TrashItems({(dst / L"gone.txt").wstring()}, quiet).ok); // already gone
        CHECK(platform::TrashItems({}, quiet).ok);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}


void UndoTests() {
    using namespace bruma::core;

    UndoStack stack(3);
    CHECK(!stack.CanUndo() && stack.Top() == nullptr && !stack.Pop().has_value());
    CHECK(stack.Size() == 0);

    stack.Push({UndoKind::Rename, {}, false, L"empty"}); // nothing was done: not kept
    CHECK(!stack.CanUndo());

    stack.Push({UndoKind::Rename, {{L"C:\\d\\a.txt", L"C:\\d\\b.txt"}}, false, L"Rename a.txt"});
    stack.Push({UndoKind::Move, {{L"C:\\s\\1", L"C:\\d\\1"}, {L"C:\\s\\2", L"C:\\d\\2"}}, false, L"Move 2 items"});
    CHECK(stack.Size() == 2 && stack.Top() && stack.Top()->label == L"Move 2 items");
    std::optional<UndoEntry> top = stack.Pop();
    CHECK(top && top->label == L"Move 2 items" && stack.Size() == 1);

    // The oldest goes when the stack is full.
    stack.Push({UndoKind::Create, {{L"", L"C:\\d\\n1"}}, false, L"n1"});
    stack.Push({UndoKind::Create, {{L"", L"C:\\d\\n2"}}, false, L"n2"});
    stack.Push({UndoKind::Create, {{L"", L"C:\\d\\n3"}}, false, L"n3"});
    CHECK(stack.Size() == 3 && stack.Pop()->label == L"n3" && stack.Pop()->label == L"n2" && stack.Pop()->label == L"n1");
    CHECK(!stack.CanUndo());
    stack.Push({UndoKind::Create, {{L"", L"x"}}, false, L"x"});
    stack.Clear();
    CHECK(!stack.CanUndo());
    UndoStack none(0);
    none.Push({UndoKind::Create, {{L"", L"x"}}, false, L"x"});
    CHECK(!none.CanUndo());

    // What undoing each kind means.
    std::vector<UndoAction> steps = PlanUndo({UndoKind::Rename, {{L"C:\\d\\a.txt", L"C:\\d\\b.txt"}}, false, L""});
    CHECK(steps.size() == 1 && steps[0].step == UndoStep::RenameBack && steps[0].path == L"C:\\d\\b.txt" && steps[0].target == L"C:\\d\\a.txt");

    // A move goes back, last item first.
    steps = PlanUndo({UndoKind::Move, {{L"C:\\s\\1", L"C:\\d\\1"}, {L"C:\\s\\2", L"C:\\d\\2"}}, false, L""});
    CHECK(steps.size() == 2 && steps[0].step == UndoStep::MoveBack && steps[0].path == L"C:\\d\\2" && steps[0].target == L"C:\\s\\2");
    CHECK(steps.size() == 2 && steps[1].path == L"C:\\d\\1" && steps[1].target == L"C:\\s\\1");

    // A copy or a new item is taken back by trashing it (recoverable), never by deleting it for good.
    steps = PlanUndo({UndoKind::Copy, {{L"C:\\s\\a", L"C:\\d\\a"}}, false, L""});
    CHECK(steps.size() == 1 && steps[0].step == UndoStep::Trash && steps[0].path == L"C:\\d\\a" && steps[0].target.empty());
    steps = PlanUndo({UndoKind::Create, {{L"", L"C:\\d\\New folder"}}, false, L""});
    CHECK(steps.size() == 1 && steps[0].step == UndoStep::Trash && steps[0].path == L"C:\\d\\New folder");

    // A trash is undone by restoring the original path from the bin.
    steps = PlanUndo({UndoKind::Trash, {{L"C:\\d\\gone.txt", L""}}, false, L""});
    CHECK(steps.size() == 1 && steps[0].step == UndoStep::Restore && steps[0].path == L"C:\\d\\gone.txt");

    // Pairs that miss a side are not turned into half-steps.
    CHECK(PlanUndo({UndoKind::Rename, {{L"", L"C:\\d\\b"}}, false, L""}).empty());
    CHECK(PlanUndo({UndoKind::Move, {{L"C:\\s\\1", L""}}, false, L""}).empty());
    CHECK(PlanUndo({UndoKind::Copy, {{L"C:\\s\\a", L""}}, false, L""}).empty());
    CHECK(PlanUndo({UndoKind::Trash, {{L"", L""}}, false, L""}).empty());
    CHECK(PlanUndo({}).empty());
}


void FileClipboardTests() {
    using namespace bruma::platform;

    // Round trip of the CF_HDROP bytes, without touching the user's clipboard.
    const std::vector<std::wstring> paths = {L"C:\\a\\one.txt", L"D:\\folder with spaces\\two", L"\\\\srv\\share\\\x00fcn\x00ef.txt"}; // with non-ASCII letters
    const std::vector<unsigned char> bytes = BuildDropFiles(paths);
    CHECK(bytes.size() == 20 + (paths[0].size() + paths[1].size() + paths[2].size() + 3 + 1) * sizeof(wchar_t));
    CHECK(bytes[0] == 20 && bytes[16] == 1); // pFiles = 20, fWide = TRUE
    CHECK(ParseDropFiles(bytes) == paths);
    CHECK(ParseDropFiles(BuildDropFiles({})).empty());
    CHECK(ParseDropFiles(BuildDropFiles({L"C:\\only"})) == std::vector<std::wstring>{L"C:\\only"});

    // Bytes that are not ours never make it read out of bounds or invent paths.
    CHECK(ParseDropFiles({}).empty());
    CHECK(ParseDropFiles(std::vector<unsigned char>(10, 0xFF)).empty());
    std::vector<unsigned char> ansi = bytes;
    ansi[16] = 0; // fWide = FALSE: a list of narrow characters is not read
    CHECK(ParseDropFiles(ansi).empty());
    std::vector<unsigned char> pointsOutside = bytes;
    pointsOutside[0] = 0xFF;
    pointsOutside[1] = 0xFF; // pFiles far past the end
    CHECK(ParseDropFiles(pointsOutside).empty());
    std::vector<unsigned char> pointsInside = bytes;
    pointsInside[0] = 4; // pFiles inside the header
    CHECK(ParseDropFiles(pointsInside).empty());
    std::vector<unsigned char> cutOff = bytes;
    cutOff.resize(cutOff.size() - 2 * sizeof(wchar_t) - 5); // the last path loses its end
    const std::vector<std::wstring> got = ParseDropFiles(cutOff);
    CHECK(got.size() == 2 && got[0] == paths[0] && got[1] == paths[1]); // the cut-off one is dropped
    std::vector<unsigned char> odd = bytes;
    odd.push_back(0x41); // a stray half character at the end
    CHECK(ParseDropFiles(odd) == paths);
}

} // namespace

void PinTests() {
    using namespace bruma::core;
    Pins pins;
    TogglePin(pins, L"C:\\Work");
    TogglePin(pins, L"C:\\Play\\");
    CHECK(pins.size() == 2 && pins[1] == L"C:\\Play"); // a trailing backslash is not part of the folder
    CHECK(IsPinned(pins, L"c:\\work\\"));              // case and a trailing backslash do not make another folder
    TogglePin(pins, L"c:\\WORK");
    CHECK(pins.size() == 1 && pins[0] == L"C:\\Play"); // pinning a pinned folder unpins it
    TogglePin(pins, L"");
    CHECK(pins.size() == 1);                           // nothing is not a folder
    TogglePin(pins, L"D:\\");
    CHECK(pins[1] == L"D:\\");                         // a drive root keeps its backslash

    Pins order = {L"C:\\a", L"C:\\b", L"C:\\c"};
    PinAt(order, {L"C:\\c", L"C:\\new"}, 0);
    CHECK((order == Pins{L"C:\\c", L"C:\\new", L"C:\\a", L"C:\\b"})); // a pinned one moves, a new one is added, both before the position
    PinAt(order, {L"C:\\x"}, 99);
    CHECK(order.back() == L"C:\\x");                   // past the end is the end

    Pins steps = {L"C:\\a", L"C:\\b", L"C:\\c"};
    MovePin(steps, 1, -1);
    CHECK((steps == Pins{L"C:\\b", L"C:\\a", L"C:\\c"}));
    MovePin(steps, 0, -1);
    MovePin(steps, 2, 1);
    CHECK((steps == Pins{L"C:\\b", L"C:\\a", L"C:\\c"})); // the ends stay put
    MovePin(steps, 7, 1);
    CHECK(steps.size() == 3);                          // an index out of range changes nothing

    Pins follow = {L"C:\\Work", L"C:\\Work\\sub", L"C:\\Workshop", L"C:\\Other"};
    CHECK(FollowMoved(follow, L"C:\\Work", L"C:\\Jobs"));
    CHECK((follow == Pins{L"C:\\Jobs", L"C:\\Jobs\\sub", L"C:\\Workshop", L"C:\\Other"})); // inside follows; a name that only starts the same does not
    CHECK(!FollowMoved(follow, L"C:\\Nothing", L"C:\\Else"));

    const Pins parsed = ParsePins(L"\xFEFF C:\\a \r\n\r\nc:\\A\\\nD:\\b\n");
    CHECK((parsed == Pins{L"C:\\a", L"D:\\b"}));       // a BOM, blanks, a repeat in another case and spaces are dropped
    CHECK(ParsePins(SerializePins(parsed)) == parsed);
    CHECK(ParsePins(L"").empty());
}

void RunExplorerTests() {
    SortAndFilterTests();
    NavigationTests();
    SelectionTests();
    TypeAheadTests();
    TextEditTests();
    PlatformTests();
    ListLayoutTests();
    TabsAndCommandsTests();
    MoveTabsTest();
    ExplorerLayoutTests();
    TooltipPlaceTests();
    ChooseTests();
    DialogHookTests();
    PinTests();
    FileIconTests();
    SessionTests();
    BandTests();
    FilePlanTests();
    FileOpsTests();
    UndoTests();
    FileClipboardTests();
}
