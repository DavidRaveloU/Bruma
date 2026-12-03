#pragma once
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>

#include "core/setup_wizard.h"

// What the installer wizard shows, and how it is drawn. The window and the worker thread are in main.cpp;
// this file turns a View into pixels, on a window or into a PNG (--preview), and knows nothing of installing.
namespace bruma::setup {

using core::setup::Flow;
using core::setup::Page;

inline constexpr float kWidth = 760.0f; // the client area, in DIPs
inline constexpr float kHeight = 500.0f;

struct Choices {
    bool startWithWindows = true;
    bool useExplorer = true;
    bool openWhenDone = true;
};

struct View {
    Flow flow = Flow::Install;
    Page page = Page::Welcome;
    bool chooser = false; // Bruma was already installed and the wizard opened on Home
    std::wstring version;          // the version about to be installed
    std::wstring installedVersion; // the one on this computer, when there is one
    std::wstring dir;
    std::wstring status;           // what the worker is doing
    std::wstring error;
    std::wstring logPath;
    int percent = 0;
    bool ok = true; // how the work ended, read on the Done page
    Choices choices;
    int homeSelection = 0; // 0: update, 1: uninstall
};

struct Hit {
    D2D1_RECT_F rect;
    int id;
};
// Hit ids: the two buttons, the three option rows (kOptionBase + 0..2) and the two Home cards (kHomeBase + 0..1).
inline constexpr int kBack = 1;
inline constexpr int kContinue = 2;
inline constexpr int kOptionBase = 100;
inline constexpr int kHomeBase = 200;

struct Gfx {
    Microsoft::WRL::ComPtr<ID2D1Factory> d2d;
    Microsoft::WRL::ComPtr<IDWriteFactory> write;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
};
bool CreateGfx(Gfx& gfx);

// True when Windows is on its light theme for apps.
bool SystemIsLight();

// Draws one frame on `target` (coordinates in DIPs, 760x500) in the theme currently applied, and returns the
// places that react to the mouse. `hover` and `focus` are hit ids, or 0.
void Paint(const Gfx& gfx, ID2D1RenderTarget* target, const View& view, std::vector<Hit>& hits, int hover, int focus);

// Runs `flow` with the user's choices on a worker thread; returns whether it worked, and the reason when not.
using Job = std::function<bool(Flow flow, const Choices& choices, std::wstring& error)>;

struct RunInfo {
    core::setup::Start start;
    std::wstring version;          // what is about to be installed, "" when it is not known yet (an update still to be downloaded)
    std::wstring installedVersion; // what is on this computer, "" when nothing is
    std::wstring dir;
    std::wstring logPath;
};
// Shows the wizard and runs it until its window closes. Returns 0 when the work succeeded, 1 when it failed and
// 3 when the window was closed before any work started.
int RunWizard(HINSTANCE instance, const RunInfo& info, Job job);
// Progress from the worker thread: what it is doing and how far along, 0 to 100. Ignored when no wizard is open.
void PostProgress(const std::wstring& text, int percent);

// Draws every page, light and dark, as PNGs in `dir`, without installing anything.
bool RenderPreview(const std::wstring& dir);

} // namespace bruma::setup
