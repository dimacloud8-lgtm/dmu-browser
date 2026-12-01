#pragma once
#include "include/cef_app.h"

namespace dmu {

// Процесний обробник: налаштування командного рядка Chromium для старих систем.
class DmuApp : public CefApp {
 public:
  explicit DmuApp(bool gpuOff) : gpuOff_(gpuOff) {}
  void OnBeforeCommandLineProcessing(const CefString& processType, CefRefPtr<CefCommandLine> cmd) override {
    if (gpuOff_) {
      cmd->AppendSwitch("disable-gpu");
      cmd->AppendSwitch("disable-gpu-compositing");
    }
    (void)processType;
  }

 private:
  bool gpuOff_;
  IMPLEMENT_REFCOUNTING(DmuApp);
};

}  // namespace dmu
