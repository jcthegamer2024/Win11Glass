#include <windows.h>
#include <dwmapi.h>

#include <unordered_map>

namespace {
constexpr UINT kRefresh = WM_APP + 15;

struct Change {
    DWORD original{};
    DWORD value{};
    bool applied{};
};

struct WindowState {
    Change corner, backdrop, dark;
};

// Accessed only by the thread that owns the WinEvent registration.
std::unordered_map<HWND, WindowState> windows;
HANDLE quitEvent;
HANDLE worker;
DWORD workerId;

bool Eligible(HWND window) {
    DWORD process;
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId() || GetAncestor(window, GA_ROOT) != window ||
        GetWindow(window, GW_OWNER) || !IsWindowVisible(window)) {
        return false;
    }
    wchar_t name[128];
    if (!GetClassNameW(window, name, ARRAYSIZE(name))) return false;
#if WIN11GLASS_EXPLORER
    return wcscmp(name, L"CabinetWClass") == 0;
#else
    return (Wh_GetIntSetting(L"notepad") && wcscmp(name, L"Notepad") == 0) ||
           (Wh_GetIntSetting(L"paint") && wcscmp(name, L"MSPaintApp") == 0);
#endif
}

void Restore(HWND window, DWMWINDOWATTRIBUTE property, Change& change) {
    DWORD current;
    if (change.applied &&
        SUCCEEDED(DwmGetWindowAttribute(window, property, &current, sizeof(current))) &&
        current == change.value) {
        DwmSetWindowAttribute(window, property, &change.original, sizeof(change.original));
    }
    change = {};
}

void Set(HWND window, DWMWINDOWATTRIBUTE property, Change& change, DWORD value) {
    DWORD current;
    const HRESULT status = DwmGetWindowAttribute(window, property, &current, sizeof(current));
    if (FAILED(status)) {
        Wh_Log(L"DWM attribute %d cannot be read (0x%08X); keeping native styling", property,
               static_cast<unsigned>(status));
        return;
    }
    if (change.applied && change.value != current) change = {};
    if (value == current) return;
    if (SUCCEEDED(DwmSetWindowAttribute(window, property, &value, sizeof(value)))) {
        if (!change.applied) change.original = current;
        change.value = value;
        change.applied = true;
    }
}

void RestoreWindow(HWND window, WindowState& state) {
    Restore(window, DWMWA_WINDOW_CORNER_PREFERENCE, state.corner);
    Restore(window, DWMWA_SYSTEMBACKDROP_TYPE, state.backdrop);
    Restore(window, DWMWA_USE_IMMERSIVE_DARK_MODE, state.dark);
}

void Update(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId()) return;
#if WIN11GLASS_EXPLORER
    ExplorerChrome::InspectWindow(window);
#endif
    HIGHCONTRASTW contrast{sizeof(contrast)};
    const bool accessible = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                            (contrast.dwFlags & HCF_HIGHCONTRASTON);
    if (!Eligible(window) || accessible) {
        const auto found = windows.find(window);
        if (found != windows.end()) {
            RestoreWindow(window, found->second);
            windows.erase(found);
        }
        return;
    }

    auto& state = windows[window];
    if (Wh_GetIntSetting(L"rounded")) {
        Set(window, DWMWA_WINDOW_CORNER_PREFERENCE, state.corner, DWMWCP_ROUND);
    } else {
        Restore(window, DWMWA_WINDOW_CORNER_PREFERENCE, state.corner);
    }
    if (Wh_GetIntSetting(L"mica")) {
        Set(window, DWMWA_SYSTEMBACKDROP_TYPE, state.backdrop, DWMSBT_MAINWINDOW);
    } else {
        Restore(window, DWMWA_SYSTEMBACKDROP_TYPE, state.backdrop);
    }
    if (Wh_GetIntSetting(L"darkFrame")) {
        Set(window, DWMWA_USE_IMMERSIVE_DARK_MODE, state.dark, TRUE);
    } else {
        Restore(window, DWMWA_USE_IMMERSIVE_DARK_MODE, state.dark);
    }
}

void CALLBACK OnWindow(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!window || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (event == EVENT_OBJECT_DESTROY) {
        windows.erase(window);
#if WIN11GLASS_EXPLORER
        ExplorerChrome::Forget(window);
#endif
    } else if (event == EVENT_OBJECT_SHOW) {
        try { Update(window); } catch (...) { Wh_Log(L"Could not track a window"); }
    }
}

void Refresh() {
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        try { Update(window); } catch (...) { Wh_Log(L"Could not track a window"); }
        return TRUE;
    }, 0);
}

DWORD WINAPI WatchWindows(void*) {
    MSG message{};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    const auto hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, nullptr, OnWindow,
                                      GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    if (!hook) {
        Wh_Log(L"WinEvent tracking unavailable (%lu)", GetLastError());
        return 1;
    }
    Refresh();
    while (MsgWaitForMultipleObjects(1, &quitEvent, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
#if WIN11GLASS_EXPLORER
            if (message.message == ExplorerChrome::kThemeRefresh) {
                Refresh();
                continue;
            }
#endif
            if (message.message == kRefresh) Refresh();
            else DispatchMessageW(&message);
        }
    }
    UnhookWinEvent(hook);
#if WIN11GLASS_EXPLORER
    ExplorerChrome::RestoreTrees();
#endif
    for (auto& [window, state] : windows) {
        if (IsWindow(window)) RestoreWindow(window, state);
    }
    windows.clear();
    return 0;
}
}  // namespace

BOOL Wh_ModInit() {
    quitEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
#if WIN11GLASS_EXPLORER
    if (quitEvent && !ExplorerChrome::Initialize()) {
        CloseHandle(quitEvent);
        return FALSE;
    }
#endif
    return quitEvent != nullptr;
}

void Wh_ModAfterInit() {
    worker = CreateThread(nullptr, 0, WatchWindows, nullptr, 0, &workerId);
    if (!worker) Wh_Log(L"Could not start window discovery (%lu)", GetLastError());
}

void Wh_ModSettingsChanged() {
#if WIN11GLASS_EXPLORER
    ExplorerChrome::Reload();
#endif
    if (worker) PostThreadMessageW(workerId, kRefresh, 0, 0);
}

void Wh_ModUninit() {
    SetEvent(quitEvent);
    if (worker) {
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
    }
#if WIN11GLASS_EXPLORER
    ExplorerChrome::Shutdown();
#endif
    CloseHandle(quitEvent);
}
