#pragma once

#include "ui/SettingsWindow.h"

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace ts3ve {

// Runs the native Win32 SettingsWindow on a dedicated message-loop thread
// so TeamSpeak's Qt UI thread is never blocked.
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
    void ThreadMain();

    ClientRegistry& registry_;
    HINSTANCE moduleInstance_ = nullptr;

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable readyCv_;
    bool startDone_ = false;
    bool startOk_ = false;
    bool running_ = false;

    DWORD threadId_ = 0;
    HWND windowHwnd_ = nullptr;
    std::string pendingFocusUid_;
    std::atomic<bool> refreshPending_{false};
};

} // namespace ts3ve
