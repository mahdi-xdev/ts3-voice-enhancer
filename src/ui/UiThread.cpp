#include "ui/UiThread.h"

#include "common/Logger.h"

namespace ts3ve {

namespace {
constexpr UINT kMsgOpenSettings = WM_APP + 1;
constexpr UINT kMsgRefreshState = WM_APP + 2;
constexpr UINT kMsgQuitLoop     = WM_APP + 3;
} // namespace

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
    DWORD tid = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        tid = threadId_;
        windowHwnd_ = nullptr;
        running_ = false;
    }

    if (tid != 0) {
        PostThreadMessageW(tid, kMsgQuitLoop, 0, 0);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
}

void UiThread::PostOpenSettings(const std::string& focusUid) {
    DWORD tid = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        pendingFocusUid_ = focusUid;
        tid = threadId_;
    }
    if (tid != 0) {
        PostThreadMessageW(tid, kMsgOpenSettings, 0, 0);
    }
}

void UiThread::PostNotifyStateChanged() {
    DWORD tid = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        tid = threadId_;
    }
    if (tid != 0) {
        PostThreadMessageW(tid, kMsgRefreshState, 0, 0);
    }
}

void UiThread::ThreadMain() {
    // Ensure thread message queue exists before signaling readiness.
    MSG initMsg{};
    PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    SettingsWindow window(registry_);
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
        if (msg.hwnd == nullptr) {
            if (msg.message == kMsgQuitLoop) {
                break;
            }
            if (msg.message == kMsgOpenSettings) {
                std::string uid;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    uid = std::move(pendingFocusUid_);
                    pendingFocusUid_.clear();
                }
                window.ShowAndFocus(uid);
                continue;
            }
            if (msg.message == kMsgRefreshState) {
                if (IsWindowVisible(window.Handle())) {
                    window.RefreshFromRegistry();
                }
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    window.Destroy();
}

} // namespace ts3ve
