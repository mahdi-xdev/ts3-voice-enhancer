#include "ui/UiThread.h"

#include "common/Logger.h"

namespace ts3ve {

UiThread::UiThread(ClientRegistry& registry) : registry_(registry) {}

UiThread::~UiThread() {
    Stop();
}

bool UiThread::Start(HINSTANCE moduleInstance) {
    if (running_) {
        return true;
    }
    moduleInstance_ = moduleInstance;
    startDone_ = false;
    startOk_ = false;
    refreshPending_.store(false, std::memory_order_relaxed);

    thread_ = std::thread(&UiThread::ThreadMain, this);

    std::unique_lock<std::mutex> lock(mutex_);
    readyCv_.wait(lock, [&]() { return startDone_; });
    running_ = startOk_;
    if (!startOk_ && thread_.joinable()) {
        lock.unlock();
        thread_.join();
    }
    return running_;
}

void UiThread::Stop() {
    HWND hwnd = nullptr;
    DWORD tid = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        hwnd = windowHwnd_;
        tid = threadId_;
        windowHwnd_ = nullptr;
        running_ = false;
    }

    if (hwnd) {
        PostMessageW(hwnd, SettingsWindow::kMsgQuitLoop, 0, 0);
    } else if (tid != 0) {
        PostThreadMessageW(tid, WM_QUIT, 0, 0);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
}

void UiThread::PostOpenSettings(const std::string& focusUid) {
    HWND hwnd = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || !windowHwnd_) {
            return;
        }
        pendingFocusUid_ = focusUid;
        hwnd = windowHwnd_;
    }
    PostMessageW(hwnd, SettingsWindow::kMsgOpenSettings, 0, 0);
}

void UiThread::PostNotifyStateChanged() {
    HWND hwnd = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || !windowHwnd_) {
            return;
        }
        hwnd = windowHwnd_;
    }
    if (!refreshPending_.exchange(true, std::memory_order_acq_rel)) {
        PostMessageW(hwnd, SettingsWindow::kMsgRefreshState, 0, 0);
    }
}

void UiThread::ThreadMain() {
    // Ensure thread message queue exists before signaling readiness.
    MSG initMsg{};
    PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    SettingsWindow window(registry_);
    window.SetThreadCallbacks(
        [this]() -> std::string {
            std::lock_guard<std::mutex> lock(mutex_);
            std::string uid = std::move(pendingFocusUid_);
            pendingFocusUid_.clear();
            return uid;
        },
        [this]() {
            refreshPending_.store(false, std::memory_order_release);
        });

    const bool created = window.Create(moduleInstance_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        threadId_ = GetCurrentThreadId();
        windowHwnd_ = created ? window.Handle() : nullptr;
        startOk_ = created;
        startDone_ = true;
    }
    readyCv_.notify_all();

    if (!created) {
        Logger::Instance().Error("UI", "Failed to create native Win32 SettingsWindow.");
        return;
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    window.Destroy();
}

} // namespace ts3ve
