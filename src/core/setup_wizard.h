#pragma once
#include <vector>

// The pages and flows of the installer wizard, apart from how they are drawn.
namespace bruma::core::setup {

enum class Flow { Install, Update, Uninstall };
// Home is the chooser shown when Bruma is already installed; it belongs to no flow.
enum class Page { Home, Welcome, Options, Confirm, Working, Done };

struct Start {
    Flow flow;
    Page page;
    bool chooser; // the user can go back to Home from the first page of the flow
};

// Where the wizard opens: a fresh install starts at the welcome page, an install that already exists
// asks what to do, and an explicit update or uninstall goes straight into its flow.
Start StartFor(bool installed, bool wantUpdate, bool wantUninstall);

std::vector<Page> Sequence(Flow flow);

// Moves to the next page of the flow; false (and `page` untouched) at the end.
bool Next(Flow flow, Page& page);
// Moves back one page; false from Working and Done, where the files are changing or changed.
bool Back(Flow flow, bool chooser, Page& page);

// Position in the sidebar, or -1 for a page that is not one of the flow's steps.
int StepIndex(Flow flow, Page page);
const wchar_t* StepLabel(Flow flow, Page page);

} // namespace bruma::core::setup
