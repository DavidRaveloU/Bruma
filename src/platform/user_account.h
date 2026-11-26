#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bruma::platform {

// The signed-in user: the name Windows shows for them and their account picture.
// The name is read at once; the picture comes from WinRT and can take a moment, so
// it is read on a worker and handed over when ready. UI thread owns the object.
class UserAccount {
public:
    UserAccount();
    ~UserAccount();
    UserAccount(const UserAccount&) = delete;
    UserAccount& operator=(const UserAccount&) = delete;

    // Reads the name and starts reading the picture at `px` x `px`.
    void Start(int px);

    const std::wstring& Name() const { return name_; }
    // The sign-in name, the principal name ("user@domain", empty for a local
    // account) and this computer's name.
    const std::wstring& Login() const { return login_; }
    const std::wstring& Principal() const { return principal_; }
    const std::wstring& Device() const { return device_; }

    // The picture last handed over by TakePicture, kept for panels that draw it
    // larger. Empty until one arrived.
    const std::vector<uint8_t>& Pixels() const { return held_; }
    int PicturePx() const { return heldPx_; }

    // True once, when a picture arrived since the last call. `bgra` is premultiplied
    // BGRA, `px` x `px`. A user without a picture never produces one.
    bool TakePicture(std::vector<uint8_t>& bgra, int& px);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::wstring name_, login_, principal_, device_;
    std::vector<uint8_t> held_;
    int heldPx_ = 0;
};

} // namespace bruma::platform
