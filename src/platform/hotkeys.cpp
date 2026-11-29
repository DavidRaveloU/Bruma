#include "platform/hotkeys.h"

#include <atomic>
#include <thread>

#include "core/log.h"

namespace bruma::platform {

namespace {

// Marks the keys the hook types itself, so it does not look at them.
constexpr ULONG_PTR kOwnKey = 0x42525348; // "BRSH"
// A virtual key no keyboard has: typing it while Win is held makes Windows count the press
// as a combination, so letting go of Win does not open the Start menu.
constexpr WORD kMuteKey = 0xE8;

bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

void TypeMuteKey() {
    INPUT keys[2] = {};
    for (int i = 0; i < 2; ++i) {
        keys[i].type = INPUT_KEYBOARD;
        keys[i].ki.wVk = kMuteKey;
        keys[i].ki.dwFlags = i == 0 ? 0 : KEYEVENTF_KEYUP;
        keys[i].ki.dwExtraInfo = kOwnKey;
    }
    SendInput(2, keys, sizeof(INPUT));
}

} // namespace

struct Hotkeys::Impl {
    core::HotkeyMachine machine;
    HWND notify = nullptr;
    UINT message = 0;
    std::thread thread;
    std::atomic<DWORD> threadId{0};
    HHOOK hook = nullptr;

    static Impl* active;

    static LRESULT CALLBACK Proc(int code, WPARAM wParam, LPARAM lParam) {
        Impl* self = active;
        if (code != HC_ACTION || !self) return CallNextHookEx(nullptr, code, wParam, lParam);
        const auto* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        if (key->dwExtraInfo == kOwnKey) return CallNextHookEx(nullptr, code, wParam, lParam);

        const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        // The modifiers as they are now, not as the hook last saw them: a Win release that
        // never arrived (UAC, the secure desktop) must not leave a shortcut stuck on.
        core::Modifiers mods;
        mods.win = Down(VK_LWIN) || Down(VK_RWIN);
        mods.shift = Down(VK_SHIFT);
        mods.ctrl = Down(VK_CONTROL);
        mods.alt = Down(VK_MENU);
        mods.mouse = Down(VK_LBUTTON) || Down(VK_RBUTTON) || Down(VK_MBUTTON) || Down(VK_XBUTTON1) || Down(VK_XBUTTON2);

        const core::KeyOutcome out = self->machine.OnKey(key->vkCode, down, mods, key->time);
        if (out.maskWin) TypeMuteKey();
        if (out.fired != 0) PostMessageW(self->notify, self->message, static_cast<WPARAM>(out.fired), 0);
        if (out.swallow) return 1;
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    void Run(std::atomic<bool>& ready) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        hook = SetWindowsHookExW(WH_KEYBOARD_LL, Proc, GetModuleHandleW(nullptr), 0);
        threadId = GetCurrentThreadId();
        ready = true;
        if (!hook) {
            core::Log(L"hotkeys: the keyboard hook was refused (%lu)", GetLastError());
            return;
        }
        MSG pump;
        while (GetMessageW(&pump, nullptr, 0, 0) > 0) {
        }
        UnhookWindowsHookEx(hook);
        hook = nullptr;
    }
};

Hotkeys::Impl* Hotkeys::Impl::active = nullptr;

Hotkeys::Hotkeys() : impl_(std::make_unique<Impl>()) {}

Hotkeys::~Hotkeys() { Stop(); }

void Hotkeys::Add(const core::Chord& chord) { impl_->machine.Add(chord); }

void Hotkeys::AddWinTap(int id) { impl_->machine.AddWinTap(id); }

void Hotkeys::Clear() { impl_->machine.Clear(); }

bool Hotkeys::Start(HWND notify, UINT message) {
    if (impl_->thread.joinable()) return true;
    impl_->notify = notify;
    impl_->message = message;
    impl_->active = impl_.get();
    std::atomic<bool> ready{false};
    impl_->thread = std::thread([this, &ready] { impl_->Run(ready); });
    while (!ready) std::this_thread::yield();
    return impl_->hook != nullptr;
}

void Hotkeys::Stop() {
    if (!impl_->thread.joinable()) return;
    const DWORD id = impl_->threadId;
    if (id != 0) PostThreadMessageW(id, WM_QUIT, 0, 0);
    impl_->thread.join();
    impl_->active = nullptr;
}

} // namespace bruma::platform
