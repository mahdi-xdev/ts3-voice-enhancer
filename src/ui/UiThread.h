#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>

namespace ts3ve {

class ClientRegistry;

// Lightweight native Win32 UI thread interface (full window implemented in Commit 5).
class UiThread {
public:
    explicit UiThread(ClientRegistry& registry);
    ~UiThread();

    UiThread(const UiThread&) = delete;
    UiThread& operator=(const UiThread&) = delete;

    bool Start(HINSTANCE moduleInstance);
    void Stop();

    void PostOpenSettings(const std::string& focusUid = {});
    void PostNotifyStateChanged();

private:
    ClientRegistry& registry_;
    HINSTANCE moduleInstance_ = nullptr;
    bool running_ = false;
};

} // namespace ts3ve
