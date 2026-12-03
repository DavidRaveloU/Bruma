#include "core/setup_wizard.h"

#include <algorithm>

#include "core/i18n.h"

namespace bruma::core::setup {

using i18n::TrMark;

Start StartFor(bool installed, bool wantUpdate, bool wantUninstall) {
    if (wantUninstall) return {Flow::Uninstall, Page::Confirm, false};
    if (wantUpdate) return {Flow::Update, Page::Working, false};
    if (installed) return {Flow::Update, Page::Home, true};
    return {Flow::Install, Page::Welcome, false};
}

std::vector<Page> Sequence(Flow flow) {
    switch (flow) {
    case Flow::Install: return {Page::Welcome, Page::Options, Page::Working, Page::Done};
    case Flow::Update: return {Page::Working, Page::Done};
    case Flow::Uninstall: return {Page::Confirm, Page::Working, Page::Done};
    }
    return {};
}

int StepIndex(Flow flow, Page page) {
    const std::vector<Page> pages = Sequence(flow);
    const auto found = std::find(pages.begin(), pages.end(), page);
    return found == pages.end() ? -1 : static_cast<int>(found - pages.begin());
}

bool Next(Flow flow, Page& page) {
    const std::vector<Page> pages = Sequence(flow);
    const int index = StepIndex(flow, page);
    if (index < 0 || index + 1 >= static_cast<int>(pages.size())) return false;
    page = pages[index + 1];
    return true;
}

bool Back(Flow flow, bool chooser, Page& page) {
    if (page == Page::Working || page == Page::Done) return false;
    const std::vector<Page> pages = Sequence(flow);
    const int index = StepIndex(flow, page);
    if (index > 0) {
        page = pages[index - 1];
        return true;
    }
    if (index == 0 && chooser) {
        page = Page::Home;
        return true;
    }
    return false;
}

const wchar_t* StepLabel(Flow flow, Page page) {
    switch (page) {
    case Page::Welcome: return TrMark(L"Welcome");
    case Page::Options: return L"Options";
    case Page::Confirm: return TrMark(L"Confirm");
    case Page::Working: return flow == Flow::Uninstall ? TrMark(L"Removing") : TrMark(L"Installing");
    case Page::Done: return TrMark(L"Done");
    case Page::Home: return L"";
    }
    return L"";
}

} // namespace bruma::core::setup
