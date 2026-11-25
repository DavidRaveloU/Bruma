#include "platform/brightness.h"

#include <windows.h>

#include <oleauto.h>

#include <highlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <wbemidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#include "core/brightness.h"
#include "core/log.h"

namespace bruma::platform {

using Microsoft::WRL::ComPtr;

namespace {

constexpr long kWmiTimeoutMs = 3000;
constexpr float kLevelEpsilon = 0.004f;

// A BSTR that frees itself, for the few strings WMI wants.
class Bstr {
public:
    explicit Bstr(const wchar_t* text) : value_(SysAllocString(text)) {}
    ~Bstr() { SysFreeString(value_); }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    operator BSTR() const { return value_; }

private:
    BSTR value_;
};

// The WMI side, used on the worker thread only (it joins an MTA of its own).
class Wmi {
public:
    // Percent 0..100 of the active internal panel, or false when there is none.
    bool Read(int& percent) {
        if (!Connect()) return false;
        ComPtr<IEnumWbemClassObject> rows;
        if (FAILED(services_->ExecQuery(
                Bstr(L"WQL"),
                Bstr(L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE"),
                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                rows.GetAddressOf()))) {
            return false;
        }
        ComPtr<IWbemClassObject> row;
        ULONG returned = 0;
        if (FAILED(rows->Next(kWmiTimeoutMs, 1, row.GetAddressOf(), &returned)) || returned == 0) {
            return false;
        }
        VARIANT value;
        VariantInit(&value);
        const bool ok = SUCCEEDED(row->Get(L"CurrentBrightness", 0, &value, nullptr, nullptr)) &&
                        value.vt == VT_UI1;
        if (ok) percent = value.bVal;
        VariantClear(&value);
        return ok;
    }

    bool Write(int percent) {
        if (!Connect()) return false;

        // The method lives on an instance, so its path is needed first.
        ComPtr<IEnumWbemClassObject> rows;
        if (FAILED(services_->ExecQuery(
                Bstr(L"WQL"),
                Bstr(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE"),
                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                rows.GetAddressOf()))) {
            return false;
        }
        ComPtr<IWbemClassObject> instance;
        ULONG returned = 0;
        if (FAILED(rows->Next(kWmiTimeoutMs, 1, instance.GetAddressOf(), &returned)) ||
            returned == 0) {
            return false;
        }
        VARIANT path;
        VariantInit(&path);
        if (FAILED(instance->Get(L"__PATH", 0, &path, nullptr, nullptr)) || path.vt != VT_BSTR) {
            VariantClear(&path);
            return false;
        }

        ComPtr<IWbemClassObject> methodClass;
        ComPtr<IWbemClassObject> inSignature;
        ComPtr<IWbemClassObject> in;
        bool ok = SUCCEEDED(services_->GetObject(Bstr(L"WmiMonitorBrightnessMethods"), 0, nullptr,
                                                 methodClass.GetAddressOf(), nullptr)) &&
                  SUCCEEDED(methodClass->GetMethod(L"WmiSetBrightness", 0,
                                                   inSignature.GetAddressOf(), nullptr)) &&
                  SUCCEEDED(inSignature->SpawnInstance(0, in.GetAddressOf()));
        if (ok) {
            VARIANT timeout;
            VariantInit(&timeout);
            timeout.vt = VT_I4;
            timeout.lVal = 0;
            VARIANT level;
            VariantInit(&level);
            level.vt = VT_UI1;
            level.bVal = static_cast<BYTE>(std::clamp(percent, 0, 100));
            ok = SUCCEEDED(in->Put(L"Timeout", 0, &timeout, 0)) &&
                 SUCCEEDED(in->Put(L"Brightness", 0, &level, 0)) &&
                 SUCCEEDED(services_->ExecMethod(path.bstrVal, Bstr(L"WmiSetBrightness"), 0,
                                                 nullptr, in.Get(), nullptr, nullptr));
        }
        VariantClear(&path);
        return ok;
    }

private:
    bool Connect() {
        if (services_) return true;
        ComPtr<IWbemLocator> locator;
        if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&locator)))) {
            return false;
        }
        ComPtr<IWbemServices> services;
        if (FAILED(locator->ConnectServer(Bstr(L"ROOT\\WMI"), nullptr, nullptr, nullptr, 0, nullptr,
                                          nullptr, services.GetAddressOf()))) {
            return false;
        }
        if (FAILED(CoSetProxyBlanket(services.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                     RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                                     EOAC_NONE))) {
            return false;
        }
        services_ = std::move(services);
        return true;
    }

    ComPtr<IWbemServices> services_;
};

// The DDC/CI side: the first physical monitor of the primary display.
struct Ddc {
    DWORD low = 0;
    DWORD high = 100;

    // Runs `fn` with the monitor handle, and releases the handles afterwards.
    template <class Fn>
    bool WithMonitor(Fn&& fn) {
        const HMONITOR monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0) return false;
        std::vector<PHYSICAL_MONITOR> monitors(count);
        if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, monitors.data())) return false;
        const bool ok = fn(monitors[0].hPhysicalMonitor);
        DestroyPhysicalMonitors(count, monitors.data());
        return ok;
    }

    bool Read(float& level) {
        return WithMonitor([&](HANDLE handle) {
            DWORD lo = 0, current = 0, hi = 0;
            if (!GetMonitorBrightness(handle, &lo, &current, &hi) || hi <= lo) return false;
            low = lo;
            high = hi;
            level = core::BrightnessFromRaw(current, lo, hi);
            return true;
        });
    }

    bool Write(float level) {
        return WithMonitor([&](HANDLE handle) {
            return SetMonitorBrightness(handle, core::BrightnessToRaw(level, low, high)) != FALSE;
        });
    }
};

enum class Backend { None, Wmi, Ddc };

} // namespace

struct Brightness::Impl {
    mutable std::mutex mutex;
    bool available = false;
    float level = 0.0f;
    std::atomic<unsigned> revision{0};

    // -1 when no write is waiting. The worker takes the latest and drops the rest.
    std::atomic<float> want{-1.0f};
    std::atomic<bool> refresh{false};

    HANDLE stop = nullptr;
    HANDLE wake = nullptr;
    std::thread worker;

    Backend backend = Backend::None;
    Wmi wmi;
    Ddc ddc;

    void Publish(bool nowAvailable, float nowLevel) {
        std::lock_guard<std::mutex> lock(mutex);
        if (nowAvailable == available && std::fabs(nowLevel - level) < kLevelEpsilon) return;
        available = nowAvailable;
        level = nowLevel;
        revision.fetch_add(1);
    }

    void ReadNow() {
        int percent = 0;
        float ddcLevel = 0.0f;
        if (wmi.Read(percent)) {
            if (backend != Backend::Wmi) core::Log(L"brightness: internal panel through WMI");
            backend = Backend::Wmi;
            Publish(true, static_cast<float>(percent) / 100.0f);
        } else if (ddc.Read(ddcLevel)) {
            if (backend != Backend::Ddc) {
                core::Log(L"brightness: monitor through DDC/CI, raw range %lu-%lu", ddc.low,
                          ddc.high);
            }
            backend = Backend::Ddc;
            Publish(true, ddcLevel);
        } else {
            if (backend != Backend::None) core::Log(L"brightness: no display answers");
            backend = Backend::None;
            Publish(false, 0.0f);
        }
    }

    void WriteNow(float target) {
        bool ok = false;
        if (backend == Backend::Wmi) {
            ok = wmi.Write(static_cast<int>(std::lround(target * 100.0f)));
        } else if (backend == Backend::Ddc) {
            ok = ddc.Write(target);
        }
        if (ok) {
            Publish(true, target);
        } else {
            core::Log(L"brightness: write failed");
        }
    }

    void Run() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ReadNow();

        const HANDLE handles[] = {stop, wake};
        while (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            for (;;) {
                const float next = want.exchange(-1.0f);
                if (next < 0.0f) break;
                WriteNow(next);
            }
            if (refresh.exchange(false)) ReadNow();
        }
        CoUninitialize();
    }
};

Brightness::Brightness() : impl_(std::make_unique<Impl>()) {}

Brightness::~Brightness() { Shutdown(); }

bool Brightness::Init() {
    if (impl_->worker.joinable()) return true;
    impl_->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!impl_->stop || !impl_->wake) return false;
    impl_->worker = std::thread([this] { impl_->Run(); });
    return true;
}

void Brightness::Shutdown() {
    if (!impl_->worker.joinable()) return;
    SetEvent(impl_->stop);
    impl_->worker.join();
    CloseHandle(impl_->stop);
    CloseHandle(impl_->wake);
    impl_->stop = nullptr;
    impl_->wake = nullptr;
}

bool Brightness::Available() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->available;
}

float Brightness::Level() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->level;
}

unsigned Brightness::Revision() const { return impl_->revision.load(); }

void Brightness::SetLevel(float level) {
    const float clamped = core::ClampBrightness(level);
    // Shown at once; the worker catches up, and a failed write is corrected by the
    // next read.
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->level = clamped;
    }
    impl_->want.store(clamped);
    if (impl_->wake) SetEvent(impl_->wake);
}

void Brightness::Refresh() {
    impl_->refresh.store(true);
    if (impl_->wake) SetEvent(impl_->wake);
}

} // namespace bruma::platform
