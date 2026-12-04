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

#include <windows.h>
#include <utility>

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

static BOOL CALLBACK EnumTaskbars(HWND hwnd, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    WCHAR cls[64];
    if (!GetClassNameW(hwnd, cls, 64)) return TRUE;
    if (wcscmp(cls, L"Shell_TrayWnd") && wcscmp(cls, L"Shell_SecondaryTrayWnd"))
        return TRUE;
    ApplyRegion(hwnd, lp == 0);
    return TRUE;
}

// Re-apply the region periodically (covers resize, DPI, monitor changes,
// new secondary taskbars) without needing window subclassing.
static void SetWorkAreas(bool full);
static HANDLE g_thread, g_stop;

static DWORD WINAPI Worker(LPVOID) {
    while (WaitForSingleObject(g_stop, 500) == WAIT_TIMEOUT)
    {
        EnumWindows(EnumTaskbars, 1);
        if (g.fullWork) SetWorkAreas(true);
    }
    return 0;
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

// Set each monitor's work area ourselves (explorer may not call SPI itself).
static BOOL CALLBACK FindTray(HWND hwnd, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    WCHAR cls[64];
    if (!GetClassNameW(hwnd, cls, 64)) return TRUE;
    if (wcscmp(cls, L"Shell_TrayWnd") && wcscmp(cls, L"Shell_SecondaryTrayWnd"))
        return TRUE;
    auto* p = (std::pair<HMONITOR, RECT>*)lp;
    RECT r;
    if (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != p->first ||
        !GetWindowRect(hwnd, &r))
        return TRUE;
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(p->first, &mi);
    RECT& w = p->second;
    int midY = (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2;
    int midX = (mi.rcMonitor.left + mi.rcMonitor.right) / 2;
    if (r.right - r.left >= r.bottom - r.top) {
        if (r.top >= midY) w.bottom = r.top; else w.top = r.bottom;
    } else {
        if (r.left >= midX) w.right = r.left; else w.left = r.right;
    }
    return TRUE;
}

static BOOL CALLBACK MonitorProc(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
    bool full = lp != 0;
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(mon, &mi)) return TRUE;
    std::pair<HMONITOR, RECT> p(mon, mi.rcMonitor);
    if (!full) EnumWindows(FindTray, (LPARAM)&p);
    if (!EqualRect(&mi.rcWork, &p.second))
        SystemParametersInfoW_Orig(SPI_SETWORKAREA, 0, &p.second,
                                   SPIF_SENDCHANGE);
    return TRUE;
}

static void SetWorkAreas(bool full) {
    if (SystemParametersInfoW_Orig)
        EnumDisplayMonitors(nullptr, nullptr, MonitorProc, full ? 1 : 0);
}

BOOL Wh_ModInit() {
    LoadSettings();
    Wh_SetFunctionHook((void*)SystemParametersInfoW, (void*)SystemParametersInfoW_Hook,
                       (void**)&SystemParametersInfoW_Orig);
    return TRUE;
}

void Wh_ModAfterInit() {
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    EnumWindows(EnumTaskbars, 1);
    SetWorkAreas(g.fullWork);
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    EnumWindows(EnumTaskbars, 1);
    SetWorkAreas(g.fullWork);
}

void Wh_ModUninit() {
    g_hooksActive = false;
    if (g_thread) {
        SetEvent(g_stop);
        WaitForSingleObject(g_thread, 3000);
        CloseHandle(g_thread);
        CloseHandle(g_stop);
    }
    EnumWindows(EnumTaskbars, 0);
    SetWorkAreas(false);
}
