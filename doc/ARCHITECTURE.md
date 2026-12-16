# fldesktop architecture

## Source tree

| Directory | What it holds |
|-----------|---------------|
| `compositor/` | **fl-wm**, the wlroots compositor (C11). Windows: `view.c` (roles, focus, stacking, move and resize), `view_state.c`, `view_place.c`, `view_xdg.c`, `view_protocols.c`; rounded corners: `round.c` (scene-graph clipping) and `round_geom.c` |
| `shell/` | fl-panel (`panel.cpp` plus `panel_*.cpp` for tasks, clock, volume, the notification server and the other parts; applet plugins: `fld_applet.h`, doc/APPLETS.md), fl-launcher, fl-desktop, fl-cliphist, fl-nightlight, fl-autostart, the `fl-session` script |
| `greeter/` | fl-greet, the greetd greeter |
| `apps/` | the applications (one directory each; testable logic in a `*-util` static library). The larger ones keep a private header (`files_app.h`, `edit_app.h`, `term_app.h`, …) that says what each unit holds |
| `extras/` | optional browsers built from upstream sources: fl-netsurf (an FLTK front end, with NetSurf's corewindow windows in `fltk/corewindow.cpp`) and fl-dillo (a theme and patches) |
| `portal/` | xdg-desktop-portal-fl |
| `common/libfld` | the shared FLTK library: theme and styles, widgets, menus, INI, JSON, desktop entries, MIME, processes, file operations, AT-SPI, translations (`fld/i18n.h`), the notification server (`fld/notify_server.h`) |
| `po/` | the gettext template and the German, French and Spanish catalogs (doc/TRANSLATING.md) |
| `common/*` | client libraries shared by an app, the panel and Settings: `audio` (PipeWire), `nm` (NetworkManager), `bt` (BlueZ), `printers` (CUPS), `firewall`, `power` (UPower), `udisks`, `gvfs`, `mpris`, `backlight`, `fprint`, `secret`, `mdns`, `spell`, `gst`, `displays` (wlr-output-management, for Settings and fl-displays) |
| `protocols/` | Wayland protocol XML not shipped by wayland-protocols |
| `data/` | desktop entries, icons, wallpapers, D-Bus services, the session file, example configs |
| `tests/` | unit tests, headless smoke tests, fuzz targets (`tests/fuzz`) |
| `packaging/` | Arch, Debian, live image and package repository |

A page of fl-settings that also exists as an app (Network, Bluetooth, Printers, Firewall, Sound) is a thin
wrapper around that app's `*-ui` library in `common/`.

## Processes in a session

```
greetd ─ fl-greet ─(login)─ fl-session (sh)
                              └ dbus-run-session (if no session bus)
                                  └ fl-wm ──────────────── Wayland socket
                                      ├ fl-panel          (role: panel, OSD, popups, notifications)
                                      ├ fl-desktop        (role: desktop)
                                      ├ fl-autostart      (~/.config/autostart, XDG autostart)
                                      ├ fl-lock --locker  (started by fl-wm when locking)
                                      └ xdg-desktop-portal-fl (activated by D-Bus)
              D-Bus activated: fl-notifyd (only while no panel runs), fl-polkit-agent (autostart), apps
```

`fl-session` sets the session environment (`~/.config/fldesktop/environment`, Flatpak data dirs, libdecor)
and runs fl-wm. fl-wm starts the programs listed in `wm.ini [autostart]` (fl-panel and fl-autostart by default)
and exports its environment to D-Bus activation and systemd.

## Configuration

- `~/.config/fldesktop/wm.ini`: fl-wm (keys, outputs, workspaces, snapping, hot corners, environment,
  autostart). fl-wm reloads it on `SIGHUP` (`fld::reload_wm()`).
- `~/.config/fldesktop/*.ini`: the shell and apps (panel, theme, launcher, …), read with `fld::Ini` and
  watched with `fld::ConfigWatch` so changes in Settings apply at once.
- `/etc/fldesktop/greeter.ini`: the greeter, written by `fl-settings-helper` through pkexec.

## Communication

| Channel | Who | What |
|---------|-----|------|
| Wayland, standard protocols | all clients | xdg-shell, layer-shell, foreign-toplevel, ext-workspace, screencopy, data-control, virtual keyboard, … |
| `fldesktop-window-v1` | FLTK apps | start a window move from the app's own widgets; v2: follow the pointer anywhere (fldesktop's own programs only, for fl-eyes) |
| wlr-layer-shell through `fld-layer` | fl-panel, fl-desktop | FLTK windows as layer surfaces (`fld/layer_shell.h`), so the shell also runs under other compositors |
| Signals to `$FLWM_PID` | shell, Settings | `SIGHUP` reload wm.ini, `SIGUSR1` lock, `SIGUSR2` dump windows to the log |
| `org.freedesktop.Notifications` | fl-panel (fl-notifyd as fallback) | notifications; `org.fldesktop.Notifications` adds history and Do Not Disturb. fl-panel takes the name with REPLACE; fl-notifyd, started by D-Bus when no panel runs, exits when it loses the name. The history is kept in `$XDG_RUNTIME_DIR/fldesktop/notify-history.json` |
| `org.freedesktop.impl.portal.desktop.fl` | xdg-desktop-portal-fl | portals; `org.fldesktop.GlobalShortcuts` passes shortcuts from fl-wm |
| `org.fldesktop.LockDaemon` | fl-lock daemon | lock before suspend, idle locking |
| `org.fldesktop.Password` | fl-keyring | password prompts for other apps |
| `org.fldesktop.Web.Login` | fl-web | saved logins |
| system services | apps | NetworkManager, BlueZ, UPower, UDisks2, logind, PackageKit, firewalld, CUPS, PipeWire |

## Trust model (summary)

fl-wm gives special roles (panel, desktop, launcher, OSD, notifications, OSK, snipping, lock) to clients
that ask for them by app id or title (or, for the panel and desktop, by layer-shell namespace) **and** whose executable is the fldesktop program of that name in fl-wm's
own directory or the install `bindir`. The lock role also needs the process to be the locker fl-wm started
itself. Clients sandboxed with security-context-v1 (Flatpak) do not see the privileged globals.
Root actions go through pkexec helpers with polkit actions. Details and open issues: `doc/THREAT-MODEL.md`.
