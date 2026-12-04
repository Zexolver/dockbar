// ==WindhawkMod==
// @id              dockbar
// @name            Dockbar
// @description     GNOME-style floating dock: the taskbar becomes a transparent-surround pill and windows maximize over the full screen (no gap, no wallpaper strip).
// @version         0.1.0
// @author          Zexolver
// @github          https://github.com/Zexolver/dockbar
// @include         explorer.exe
// @architecture    x86-64
// @architecture    arm64
// @compilerOptions -lgdi32 -luser32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Dockbar
Turns the Windows 11 taskbar into a floating pill, like a GNOME dock:

* Everything outside the pill is **truly transparent** (the taskbar window is
  clipped to a rounded rectangle, so you see windows/wallpaper through it and
  clicks pass through).
* The taskbar **no longer reserves screen space**, so maximized windows cover
  the whole monitor. The dock floats on top of them. No gap, no desktop strip.

Pair with a taskbar styler mod if you want to tweak the pill's own material.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- pillWidthPercent: 40
  $name: Pill width (% of screen width)
  $description: Centered pill width. 100 = full width.
- pillMargin: 6
  $name: Margin around pill (px, inside the taskbar height)
- cornerRadius: 16
  $name: Corner radius (px)
- fullWorkArea: true
  $name: Maximized windows ignore the taskbar (use full screen)
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>
#include <windows.h>

static struct {
    int widthPct;
    int margin;
    int radius;
    bool fullWork;
} g;

static bool g_unloading = false;

static void LoadSettings() {
    g.widthPct = Wh_GetIntSetting(L"pillWidthPercent");
    if (g.widthPct < 10) g.widthPct = 10;
    if (g.widthPct > 100) g.widthPct = 100;
    g.margin = Wh_GetIntSetting(L"pillMargin");
    if (g.margin < 0) g.margin = 0;
    g.radius = Wh_GetIntSetting(L"cornerRadius");
    if (g.radius < 0) g.radius = 0;
    g.fullWork = Wh_GetIntSetting(L"fullWorkArea") != 0;
}

// ---- Taskbar windows -----------------------------------------------------

static bool IsTaskbarClass(HWND hwnd, bool* primary) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return false;
    WCHAR cls[64];
    if (!GetClassNameW(hwnd, cls, 64)) return false;
    if (!wcscmp(cls, L"Shell_TrayWnd")) { *primary = true; return true; }
    if (!wcscmp(cls, L"Shell_SecondaryTrayWnd")) { *primary = false; return true; }
    return false;
}

// ---- Pill: clip the taskbar window to a rounded rect ---------------------

static void ApplyRegion(HWND hwnd, bool remove) {
    if (remove) {
        SetWindowRgn(hwnd, nullptr, TRUE);
        return;
    }
    RECT rc;
    if (!GetClientRect(hwnd, &rc)) return;
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;
    int pw = w * g.widthPct / 100;
    int left = (w - pw) / 2;
    int top = g.margin, bottom = h - g.margin;
    if (bottom <= top) { top = 0; bottom = h; }
    HRGN rgn = CreateRoundRectRgn(left, top, left + pw + 1, bottom + 1,
                                  g.radius * 2, g.radius * 2);
    if (!SetWindowRgn(hwnd, rgn, TRUE)) DeleteObject(rgn);
}

static BOOL CALLBACK EnumTaskbars(HWND hwnd, LPARAM lp) {
    bool primary;
    if (IsTaskbarClass(hwnd, &primary)) ApplyRegion(hwnd, lp == 0);
    return TRUE;
}

// ---- Full-screen work area: keep Windows' auto-hide state, never hide ----
// With auto-hide on, Windows reserves no work area, so windows maximize over
// the whole monitor. We stop the taskbar from actually hiding, so it stays
// pinned on screen as a dock above the windows.

constexpr UINT kTraySettingMessage = WM_USER + 0x1CA;  // TrayUI private setting msg
constexpr WPARAM kAutoHideGet = 3;
constexpr WPARAM kAutoHideSet = 4;

using TrayUI_Hide_t = void(WINAPI*)(void*);
static TrayUI_Hide_t TrayUI_Hide_Orig;
using CSecondaryTray_AutoHide_t = void(WINAPI*)(void*, bool);
static CSecondaryTray_AutoHide_t CSecondaryTray_AutoHide_Orig;

static bool KeepShown() {
    return !g_unloading && g.fullWork && TrayUI_Hide_Orig;
}

static void WINAPI TrayUI_Hide_Hook(void* self) {
    if (!KeepShown()) return TrayUI_Hide_Orig(self);
}

static void WINAPI CSecondaryTray_AutoHide_Hook(void* self, bool b) {
    if (!KeepShown()) return CSecondaryTray_AutoHide_Orig(self, b);
}

static bool g_managing = false;
static bool g_before = false;

static void ApplyAutoHide() {
    HWND tb = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tb) return;
    if (KeepShown()) {
        if (!g_managing) {
            g_before = SendMessageW(tb, kTraySettingMessage, kAutoHideGet, 0) != 0;
            g_managing = true;
            Wh_SetIntValue(L"autoHideBefore", g_before);
        }
        SendMessageW(tb, kTraySettingMessage, kAutoHideSet, TRUE);
    } else if (g_managing) {
        SendMessageW(tb, kTraySettingMessage, kAutoHideSet, g_before);
        g_managing = false;
    }
}

static bool HookTaskbarDll() {
    HMODULE module = LoadLibraryExW(L"taskbar.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {{LR"(public: void __cdecl TrayUI::_Hide(void))"},
         &TrayUI_Hide_Orig, TrayUI_Hide_Hook, true},
        {{LR"(private: void __cdecl CSecondaryTray::_AutoHide(bool))"},
         &CSecondaryTray_AutoHide_Orig, CSecondaryTray_AutoHide_Hook, true},
    };
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

// ---- Housekeeping --------------------------------------------------------

static HANDLE g_thread, g_stop;

static DWORD WINAPI Worker(LPVOID) {
    while (WaitForSingleObject(g_stop, 500) == WAIT_TIMEOUT)
        EnumWindows(EnumTaskbars, 1);
    return 0;
}

BOOL Wh_ModInit() {
    LoadSettings();
    if (!HookTaskbarDll())
        Wh_Log(L"taskbar.dll symbols not found; full work area unavailable");
    return TRUE;
}

void Wh_ModAfterInit() {
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    EnumWindows(EnumTaskbars, 1);
    ApplyAutoHide();
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    EnumWindows(EnumTaskbars, 1);
    ApplyAutoHide();
}

void Wh_ModUninit() {
    g_unloading = true;
    if (g_thread) {
        SetEvent(g_stop);
        WaitForSingleObject(g_thread, 3000);
        CloseHandle(g_thread);
        CloseHandle(g_stop);
    }
    ApplyAutoHide();  // restores the user's auto-hide setting
    EnumWindows(EnumTaskbars, 0);
}
