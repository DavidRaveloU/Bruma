#include "platform/user_account.h"

#include <windows.h>

#include <lmcons.h>
#define SECURITY_WIN32
#include <security.h>

#include <mutex>
#include <thread>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>

#include "core/log.h"

namespace bruma::platform {

namespace wsys = winrt::Windows::System;
namespace wgi = winrt::Windows::Graphics::Imaging;

namespace {

// The name Windows shows for the account ("David Ravelo"), or the sign-in name when
// the account has none.
std::wstring ReadName() {
    wchar_t name[256] = {};
    ULONG size = static_cast<ULONG>(std::size(name));
    if (GetUserNameExW(NameDisplay, name, &size) && name[0] != L'\0') return name;

    wchar_t login[UNLEN + 1] = {};
    DWORD loginSize = static_cast<DWORD>(std::size(login));
    if (GetUserNameW(login, &loginSize)) return login;
    return L"";
}

std::wstring ReadPrincipal() {
    wchar_t name[256] = {};
    ULONG size = static_cast<ULONG>(std::size(name));
    // Fails for a local account: there is no principal name to report.
    return GetUserNameExW(NameUserPrincipal, name, &size) ? name : L"";
}

} // namespace

struct UserAccount::Impl {
    std::mutex mutex;
    std::vector<uint8_t> pixels;
    int px = 0;
    bool ready = false;
    std::thread worker;

    void Read(int size) {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment {
            ~Apartment() { winrt::uninit_apartment(); }
        } apartment;
        try {
            const auto users = wsys::User::FindAllAsync(wsys::UserType::LocalUser,
                                                        wsys::UserAuthenticationStatus::LocallyAuthenticated)
                                   .get();
            if (users.Size() == 0) return;

            const auto reference =
                users.GetAt(0).GetPictureAsync(wsys::UserPictureSize::Size208x208).get();
            if (!reference) return;
            const auto stream = reference.OpenReadAsync().get();
            const auto decoder = wgi::BitmapDecoder::CreateAsync(stream).get();

            wgi::BitmapTransform transform;
            transform.ScaledWidth(static_cast<uint32_t>(size));
            transform.ScaledHeight(static_cast<uint32_t>(size));
            transform.InterpolationMode(wgi::BitmapInterpolationMode::Fant);
            const auto data = decoder
                                  .GetPixelDataAsync(wgi::BitmapPixelFormat::Bgra8,
                                                     wgi::BitmapAlphaMode::Premultiplied, transform,
                                                     wgi::ExifOrientationMode::IgnoreExifOrientation,
                                                     wgi::ColorManagementMode::DoNotColorManage)
                                  .get();
            const winrt::com_array<uint8_t> bytes = data.DetachPixelData();
            if (bytes.size() != static_cast<size_t>(size) * static_cast<size_t>(size) * 4) return;

            std::lock_guard<std::mutex> lock(mutex);
            pixels.assign(bytes.begin(), bytes.end());
            px = size;
            ready = true;
        } catch (const winrt::hresult_error& error) {
            core::Log(L"account: no picture (0x%08X)", static_cast<unsigned>(error.code()));
        } catch (...) {
            core::Log(L"account: no picture");
        }
    }
};

UserAccount::UserAccount() : impl_(std::make_unique<Impl>()) {}

UserAccount::~UserAccount() {
    if (impl_->worker.joinable()) impl_->worker.join();
}

void UserAccount::Start(int px) {
    name_ = ReadName();
    wchar_t login[UNLEN + 1] = {};
    DWORD loginSize = static_cast<DWORD>(std::size(login));
    login_ = GetUserNameW(login, &loginSize) ? login : L"";
    principal_ = ReadPrincipal();
    wchar_t device[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD deviceSize = static_cast<DWORD>(std::size(device));
    device_ = GetComputerNameW(device, &deviceSize) ? device : L"";
    if (impl_->worker.joinable()) return;
    impl_->worker = std::thread([this, px] { impl_->Read(px); });
}

bool UserAccount::TakePicture(std::vector<uint8_t>& bgra, int& px) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready) return false;
    bgra = std::move(impl_->pixels);
    px = impl_->px;
    impl_->ready = false;
    held_ = bgra;
    heldPx_ = px;
    return true;
}

} // namespace bruma::platform
