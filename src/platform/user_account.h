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

    // True once, when a picture arrived since the last call. `bgra` is premultiplied
    // BGRA, `px` x `px`. A user without a picture never produces one.
    bool TakePicture(std::vector<uint8_t>& bgra, int& px);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::wstring name_;
};

} // namespace bruma::platform
