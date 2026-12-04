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
// @compilerOptions -lgdi32 -luser32 -lcomctl32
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
#include <commctrl.h>

static struct {
    int widthPct;
    int margin;
    int radius;
    bool fullWork;
} g;

static bool g_hooksActive = true;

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

// ---- Pill: clip the taskbar window to a rounded rect --------------------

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
    // System owns rgn after a successful SetWindowRgn.
    if (!SetWindowRgn(hwnd, rgn, TRUE)) DeleteObject(rgn);
}

static LRESULT CALLBACK TaskbarSubclass(HWND hwnd, UINT msg, WPARAM wp,
                                        LPARAM lp, DWORD_PTR) {
    LRESULT r = DefSubclassProc(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_SIZE:
        case WM_WINDOWPOSCHANGED:
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            ApplyRegion(hwnd, false);
            break;
    }
    return r;
}

static BOOL CALLBACK EnumTaskbars(HWND hwnd, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    WCHAR cls[64];
    if (!GetClassNameW(hwnd, cls, 64)) return TRUE;
    if (wcscmp(cls, L"Shell_TrayWnd") && wcscmp(cls, L"Shell_SecondaryTrayWnd"))
        return TRUE;
    bool attach = lp != 0;
    if (attach) {
        WindhawkUtils::SetWindowSubclassFromAnyThread(hwnd, TaskbarSubclass, 0);
        ApplyRegion(hwnd, false);
    } else {
        WindhawkUtils::RemoveWindowSubclassFromAnyThread(hwnd, TaskbarSubclass);
        ApplyRegion(hwnd, true);
    }
    return TRUE;
}

// ---- Work area: stop the taskbar reserving space -------------------------

using SystemParametersInfoW_t = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT);
static SystemParametersInfoW_t SystemParametersInfoW_Orig;

static BOOL WINAPI SystemParametersInfoW_Hook(UINT action, UINT param,
                                              PVOID pv, UINT flags) {
    if (g_hooksActive && g.fullWork && action == SPI_SETWORKAREA && pv) {
        RECT want = *(RECT*)pv;
        HMONITOR mon = MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            RECT full = mi.rcMonitor;
            return SystemParametersInfoW_Orig(action, param, &full, flags);
        }
    }
    return SystemParametersInfoW_Orig(action, param, pv, flags);
}

// Ask explorer to recompute its work area.
static void NudgeWorkArea() {
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (tray) SendNotifyMessageW(tray, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
}

BOOL Wh_ModInit() {
    LoadSettings();
    Wh_SetFunctionHook((void*)SystemParametersInfoW, (void*)SystemParametersInfoW_Hook,
                       (void**)&SystemParametersInfoW_Orig);
    return TRUE;
}

void Wh_ModAfterInit() {
    EnumWindows(EnumTaskbars, 1);
    NudgeWorkArea();
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    EnumWindows(EnumTaskbars, 1);
    NudgeWorkArea();
}

void Wh_ModUninit() {
    g_hooksActive = false;
    EnumWindows(EnumTaskbars, 0);
    NudgeWorkArea();
}
