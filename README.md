# Dockbar

A [Windhawk](https://windhawk.net) mod that turns the Windows 11 taskbar into a
floating, GNOME-style dock pill.

- **Transparent surround**: the taskbar window is clipped to a rounded pill, so
  everything outside it is genuinely see-through and click-through.
- **No lost screen space**: the taskbar stops reserving a work area, so
  maximized windows cover the whole monitor (no wallpaper strip). The dock
  floats on top.

## Install
Windhawk → *Create a new mod* → paste `dockbar.wh.cpp` → *Compile* → enable.

## Settings
Pill width %, margin, corner radius, and a toggle for the full-screen work area.

## Status
v0.1.0 is **untested on real Windows** (written on Linux). Work-area override
hooks `SystemParametersInfoW(SPI_SETWORKAREA)` in explorer.exe; if maximized
windows still leave a gap, restart explorer once after enabling.
The pill is fixed-width for now; auto-sizing to the icons is planned.

MIT licensed.
