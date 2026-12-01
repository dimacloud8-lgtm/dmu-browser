#include <windows.h>
#include <string>
#include <vector>
#include "include/cef_app.h"
#include "include/cef_command_line.h"
#include "win/app_state.h"
#include "win/compat.h"
#include "win/dmu_app.h"
#include "win/dmu_client.h"
#include "win/main_window.h"
#include "win/util.h"

#ifndef DMU_DEFAULT_GPU_OFF
#define DMU_DEFAULT_GPU_OFF 0
#endif

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int showCmd) {
  using namespace dmu;

  CefMainArgs mainArgs(inst);
  CefRefPtr<CefCommandLine> cmd = CefCommandLine::CreateCommandLine();
  cmd->InitFromString(::GetCommandLineW());
  bool privateMode = cmd->HasSwitch("private");

  // Параметри GPU читаємо до створення CefApp; render/gpu-процеси отримують ті самі перемикачі через батьківський.
  bool gpuOff = DMU_DEFAULT_GPU_OFF != 0 || cmd->HasSwitch("disable-gpu");
  if (cmd->GetSwitchValue("type").empty()) {
    if (!InitState(privateMode)) {
      MessageBoxW(NULL, L"Не вдалося створити папку даних (поруч із програмою та в %APPDATA%).",
                  L"DMU Legacy", MB_OK | MB_ICONERROR);
      return 1;
    }
    std::string gpu = State().config.Get("gpu", DMU_DEFAULT_GPU_OFF ? "off" : "auto");
    gpuOff = gpuOff || gpu == "off";
  }

  CefRefPtr<DmuApp> app(new DmuApp(gpuOff));
  int exitCode = CefExecuteProcess(mainArgs, app, nullptr);
  if (exitCode >= 0) return exitCode;  // допоміжний процес (render/gpu/utility) завершено

  CefSettings settings;
  settings.no_sandbox = true;  // пісочниця CEF потребує cef_sandbox.lib; див. docs/LEGACY.md
  settings.multi_threaded_message_loop = false;
  settings.log_severity = LOGSEVERITY_ERROR;
  settings.persist_session_cookies = !privateMode;
  CefString(&settings.locale).FromASCII("uk");
  CefString(&settings.accept_language_list).FromASCII("uk,en-US,en");
  CefString(&settings.log_file) = State().dataDir + L"\\cef.log";
  if (!privateMode) {
    std::wstring cache = State().dataDir + L"\\cache";
    EnsureDirectory(cache);
    CefString(&settings.cache_path) = cache;
#if DMU_CEF_MODERN
    CefString(&settings.root_cache_path) = cache;
#endif
  }

  if (!CefInitialize(mainArgs, settings, app, nullptr)) {
    MessageBoxW(NULL, L"Не вдалося ініціалізувати рушій Chromium (CEF). Перевірте, що libcef.dll та папка locales "
                      L"лежать поруч із DMU-Legacy.exe, а Windows має останні оновлення.",
                L"DMU Legacy", MB_OK | MB_ICONERROR);
    return 2;
  }

  std::vector<CefString> args;
  cmd->GetArguments(args);
  std::vector<std::string> extra;
  for (size_t i = 0; i < args.size(); ++i) extra.push_back(args[i].ToString());

  CefRefPtr<DmuClient> client(new DmuClient());
  if (!MainWindow::Create(inst, showCmd, client, extra)) {
    CefShutdown();
    return 3;
  }
  CefRunMessageLoop();
  CefShutdown();
  return 0;
}
