#include "ui/UiThread.h"

#include "common/Logger.h"

namespace ts3ve {

UiThread::UiThread(ClientRegistry& registry) : registry_(registry) {}

UiThread::~UiThread() {
    Stop();
}

bool UiThread::Start(HINSTANCE moduleInstance) {
    moduleInstance_ = moduleInstance;
    running_ = true;
    return true;
}

void UiThread::Stop() {
    running_ = false;
}

void UiThread::PostOpenSettings(const std::string& focusUid) {
    (void)focusUid;
    Logger::Instance().Info("UI", "Open settings requested.");
}

void UiThread::PostNotifyStateChanged() {
    (void)registry_;
}

} // namespace ts3ve
