# fldesktop roadmap

Open improvements and features, checked against the tree in December 2026 (about 115k lines of C/C++: the
fl-wm compositor, the shell, libfld and 45 apps). Nothing here is scheduled. Each item is meant to be picked
up on its own. What the first version of this list (v0.1.4) asked for and has since been done is under
[Done](#done) at the end; move an item there when it lands.

### 1. Foundations
1. **Translations.** Every program is marked, and German, French and Spanish are complete.
   - Application names and comments in the `.desktop` files (the launcher, Settings' "More" section) are
     not translated: merge them from the catalogs at build time (`msgfmt --desktop`).
   - Right-to-left languages: FLTK 1.4 has no bidirectional text and does not mirror layouts
     (`doc/TRANSLATING.md`). This needs work in FLTK or in libfld's widgets first.
   - More languages.
2. **CI.**
   - Fuzz targets for the parsers that still have none: `libfld/mime.cpp`, the fl-docs EPUB and ODT readers
     and the `.ovpn` import.
   - Fuzzers run 60 seconds each per CI run. Add a nightly run that keeps its corpus (or OSS-Fuzz).
   - A coverage report and a clang-tidy job, not blocking at first.
   - A Fedora or Ubuntu leg (Arch and Debian trixie are built today).
   - Track startup time and memory (`tools/memstat.sh`) from run to run.

### 2. Compositor (fl-wm)
- `xdg-toplevel-drag-v1`.
- A UI in Displays for color management and HDR. fl-wm already offers `color-management-v1` on wlroots 0.20.

### 3. Shell & session
- **Layer-shell for the rest of the shell.** fl-panel and fl-desktop are layer surfaces through `fld-layer`
  (`fld/layer_shell.h`). Move the launcher, OSD, notifications and on-screen keyboard too, so fl-wm's name
  roles can go and they also work under other compositors.
- Notifications grouped by app (inline reply is done).

### 4. Per-app improvements
- **fl-files:** a duplicate finder and a search index.
- **fl-edit:** a split editor, a folder sidebar, a terminal pane (reusing fl-term's widget), and LSP code
  actions (rename and formatting are done).
- **fl-term:** session restore and kitty images (Sixel is done).
- **fl-docs:** annotations and highlights saved to the PDF, form filling.
  *Needs poppler-glib (November 2026):* fl-docs reads PDF through poppler-cpp, which has no API for
  annotations or form fields. poppler-glib has both (`poppler_page_add_annot`, `PopplerFormField`,
  `poppler_document_save`), so this means a second PDF dependency, or moving the PDF backend to it.
- **fl-ai-chat and fl-youtube** (optional packages): tests on recorded responses for each AI backend and
  for yt-dlp's output, so a change on the services' side shows up as a failing test, not a broken app.

### 5. Live image and boot
From `doc/evaluations-0.1.4.md`:
- arm64 images.
- Try a BIOS (legacy boot) install; only UEFI has been tried.
- Secure Boot: the installed system uses unsigned GRUB (no shim).
- Build the ISO from the packages of the same CI run. `packaging/live/build.sh` already takes `.deb` files
  placed in `config/packages.chroot/`.
- The black second between the splash and the login screen while cage starts.

### 6. Later (needs research or large infrastructure)
- **Online accounts layer** (OAuth, credentials in the Secret Service) and its settings page. Design it
  separately before starting; the three apps below depend on it.
- **fl-calendar + contacts (CalDAV/ICS).**
- **fl-mail (IMAP/SMTP).** A very large app (MIME, HTML rendering, offline store, auth).
- **fl-backup (rsync/restic, Btrfs/Snapper snapshots).** Needs research on which backends to support, how to
  schedule and restore, and how to handle root and user data.

### 7. Suggested order
1. The remaining CI work.
2. Layer-shell for the rest of the shell.
3. The per-app improvements and the live image items.
4. The "Later" items, once the accounts layer and the backup research are done.

### Done
Done in December 2026:
- **Translations:** every program marked, with a CI check for unmarked text (`translation-unmarked`,
  `i18n-mark.py --check`); complete German, French and Spanish catalogs; fl-settings pages adapt to long
  translations (wrapped labels, buttons that grow).
- **Large source files split:** `compositor/view.c`, `shell/panel.cpp`, and the main files of fl-ai-chat,
  fl-term and fl-media-player; the empty `apps/fl-polkit/` removed.
- **fl-settings:** a Devices page with Removable Media (was Drives), Printers and Bluetooth as tabs; Reset to
  Defaults on every page that holds user settings; one status bar under every page (`fld::status()`,
  `status_busy()`, `status_error()`); "More" read on a thread, and pages this build left out listed with
  what they need.
- **Notifications in fl-panel:** the server is in libfld (`fld/notify_server.h`) and the panel runs it;
  fl-notifyd is only started by D-Bus when no panel runs. The history survives a panel restart.
- **Rounded corners in fl-wm:** `[appearance] corner_radius`, with the client's corners clipped through the
  scene graph (`round.c`), so it works with every renderer; a "Window corners" choice in Settings.
- **Optional browsers:** fl-netsurf has bookmarks, history, cookies, the back and forward list and page
  information with certificates; fl-dillo draws its toolbar with the desktop's icon theme.

Items from the v0.1.4 list that are in the tree now:
- **Foundations:** gettext with `po/` and a `.pot` check; an ASan/UBSan leg with libFuzzer targets (ini,
  json, desktop entries, Markdown, playlists, wg-quick, RFB, Sixel, wm.ini, git, character cards, chat
  import); `FLD_HARDENING` (`_FORTIFY_SOURCE=3`, stack protector, RELRO, PIE); `doc/THREAT-MODEL.md` covering
  the lock screen, the pkexec helpers and the shell's trust check; the `popen()` in fl-sysinfo removed;
  fl-files, fl-web, fl-edit and fl-snip split into smaller units.
- **fl-settings:** Windows & Workspaces, Startup Applications, Wallpaper, Tablet & Pen and Advanced pages;
  Night Light as a tab of Displays; Proxy as a tab of Network; Input with Keyboard, Shortcuts, Mouse &
  Touchpad and Tablet & Pen as tabs; the users dialogs, the picture picker (`libfld/avatar.cpp`) and the
  displays model (`common/displays`) split out; standalone fl-displays and fl-users; a shared Reset button;
  one polkit helper with an argument allowlist (`helper_args.cpp`); `fl-settings --get/--set/--unset` and
  `--export/--import`.
- **Compositor:** window rules (`rules.c`), optional tiling (`tile.c`), animations with a reduce-motion
  switch, workspaces for each output, session restore (`restore_session`), `color-management-v1`.
- **Shell:** a quick settings popup; launcher providers (calculator, unit conversion, `>command`, file
  search); notifications with inline reply; a plugin API for panel applets (`doc/APPLETS.md`).
- **New apps:** fl-diskusage (with a treemap), fl-recorder, a color picker and screen ruler in fl-snip.
- **Per app:** fl-files quick look on Space and git marks; fl-edit git gutter, LSP rename and formatting;
  fl-term broadcast input, OSC 8, OSC 52 (write only) and Sixel; fl-web password CSV import, per-site zoom
  and userscripts; fl-media-player equalizer, gapless playback, ReplayGain and chapters; fl-paint OpenRaster
  (ORA) and pen pressure.
- **Project:** `doc/ARCHITECTURE.md`, `CONTRIBUTING.md`, `.clang-format`, issue templates; cached
  dependency installs and `reuse lint` in CI; Fedora spec, Nix flake and Alpine APKBUILD; local crash
  reports with a "Report on GitHub" button in fl-logs.
