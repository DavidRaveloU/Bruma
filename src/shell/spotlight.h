#pragma once
#include <windows.h>

#include <functional>
#include <memory>

namespace bruma::platform {
class UpdateChecker;
}

namespace bruma::shell {

// Spotlight: a search field that opens apps, does arithmetic and searches the web, opened by a
// tap of the Win key. Typing narrows the list at once; Enter opens the selected result, Up and
// Down choose, Esc clears and then closes.
//
// It runs on a thread of its own (ADR 0017). While it is closed it holds an index of the
// installed apps and a small usage table, nothing else; the window and what it draws with
// are created when it opens and released when it closes.
class Spotlight {
public:
    Spotlight();
    ~Spotlight();
    Spotlight(const Spotlight&) = delete;
    Spotlight& operator=(const Spotlight&) = delete;

    // The update checker whose answer Spotlight offers ("Update Bruma"); call before Start.
    void SetUpdates(platform::UpdateChecker* updates);
    // What the "Files" result does: opens Bruma's file explorer. Call before Start.
    void SetOpenFiles(std::function<void()> openFiles);
    // Which extra answers Spotlight offers besides the apps (the settings); safe from any thread.
    void SetSources(bool calculator, bool web);

    bool Start(HINSTANCE instance);
    void Stop();

    // Opens Spotlight, or closes it when it is already open. Safe from any thread.
    void Trigger();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
