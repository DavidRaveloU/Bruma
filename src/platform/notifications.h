#pragma once
#include <memory>
#include <vector>

#include "core/notification.h"

namespace bruma::platform {

enum class NotificationAccess { Unknown, Allowed, Denied };

// The toasts Windows keeps for the user, read through UserNotificationListener.
// Reading goes through the notification centre, so a toast Windows shows reaches
// the list a moment later, and dismissing one here removes it there too.
//
// Windows answers these calls slowly enough to stall the bar, so a worker thread
// owns every one of them. The UI thread only copies what the worker published.
// Probed on an unpackaged exe with tools/notif_probe.
class Notifications {
public:
    Notifications();
    ~Notifications();
    Notifications(const Notifications&) = delete;
    Notifications& operator=(const Notifications&) = delete;

    // Starts the worker.
    bool Init();

    // Stops the worker; call it before the process tears COM down.
    void Shutdown();

    // Bumped whenever the list or the access state changed, so a caller can tell
    // that a repaint is due without comparing lists.
    unsigned Revision() const;

    NotificationAccess Access() const;

    // How many are listed, without copying them.
    size_t Count() const;
    std::vector<core::NotificationEntry> Items() const;

    // Asked of the worker, which removes them from Windows on its next pass.
    void Dismiss(unsigned id);
    void DismissAll();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
