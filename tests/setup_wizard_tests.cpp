#include "check.h"

#include "core/setup_wizard.h"

#include <string>
#include <vector>

using namespace bruma::core::setup;

void RunSetupWizardTests() {
    // Where the wizard opens depends on what is installed and what was asked for.
    Start start = StartFor(false, false, false);
    CHECK(start.flow == Flow::Install && start.page == Page::Welcome && !start.chooser);
    start = StartFor(true, false, false);
    CHECK(start.page == Page::Home && start.chooser);
    start = StartFor(true, false, true);
    CHECK(start.flow == Flow::Uninstall && start.page == Page::Confirm && !start.chooser);
    start = StartFor(true, true, false);
    CHECK(start.flow == Flow::Update && start.page == Page::Working && !start.chooser);

    // The pages of each flow.
    CHECK((Sequence(Flow::Install) == std::vector<Page>{Page::Welcome, Page::Options, Page::Working, Page::Done}));
    CHECK((Sequence(Flow::Update) == std::vector<Page>{Page::Working, Page::Done}));
    CHECK((Sequence(Flow::Uninstall) == std::vector<Page>{Page::Confirm, Page::Working, Page::Done}));

    // Next walks a flow to its end and stops there.
    Page page = Page::Welcome;
    CHECK(Next(Flow::Install, page) && page == Page::Options);
    CHECK(Next(Flow::Install, page) && page == Page::Working);
    CHECK(Next(Flow::Install, page) && page == Page::Done);
    CHECK(!Next(Flow::Install, page) && page == Page::Done);

    // Once the files are being replaced there is no way back.
    for (const Flow flow : {Flow::Install, Flow::Update, Flow::Uninstall}) {
        page = Page::Working;
        CHECK(!Back(flow, true, page) && page == Page::Working);
        page = Page::Done;
        CHECK(!Back(flow, true, page) && page == Page::Done);
    }
    // Back from the first page leads to Home only when the user came from it.
    page = Page::Confirm;
    CHECK(!Back(Flow::Uninstall, false, page) && page == Page::Confirm);
    CHECK(Back(Flow::Uninstall, true, page) && page == Page::Home);
    page = Page::Options;
    CHECK(Back(Flow::Install, false, page) && page == Page::Welcome);

    // The sidebar.
    CHECK(StepIndex(Flow::Install, Page::Options) == 1);
    CHECK(StepIndex(Flow::Install, Page::Home) == -1);
    CHECK(std::wstring(StepLabel(Flow::Uninstall, Page::Working)) == L"Removing");
    CHECK(std::wstring(StepLabel(Flow::Install, Page::Working)) == L"Installing");
}
