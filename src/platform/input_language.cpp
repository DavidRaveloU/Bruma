#include "platform/input_language.h"

namespace bruma::platform {

std::vector<InputLayout> InputLayouts(HWND target) {
    std::vector<InputLayout> out;
    const int count = GetKeyboardLayoutList(0, nullptr);
    if (count <= 0) return out;
    std::vector<HKL> layouts(static_cast<size_t>(count));
    GetKeyboardLayoutList(count, layouts.data());

    const DWORD thread = target ? GetWindowThreadProcessId(target, nullptr) : 0;
    const HKL current = GetKeyboardLayout(thread);
    for (const HKL layout : layouts) {
        InputLayout entry;
        entry.handle = reinterpret_cast<std::uintptr_t>(layout);
        entry.active = layout == current;
        wchar_t name[96] = {};
        const LANGID language = LOWORD(reinterpret_cast<UINT_PTR>(layout));
        if (GetLocaleInfoW(MAKELCID(language, SORT_DEFAULT), LOCALE_SLOCALIZEDDISPLAYNAME, name, 96) > 0) {
            entry.name = name;
        }
        out.push_back(std::move(entry));
    }
    return out;
}

void SwitchInputLayout(HWND target, std::uintptr_t handle) {
    if (target) PostMessageW(target, WM_INPUTLANGCHANGEREQUEST, 0, static_cast<LPARAM>(handle));
}

} // namespace bruma::platform
