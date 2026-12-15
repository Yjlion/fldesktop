# fldesktop roadmap

Open improvements and features, checked against the tree in December 2026 (about 115k lines of C/C++: the
fl-wm compositor, the shell, libfld and 45 apps). Nothing here is scheduled. Each item is meant to be picked
up on its own. What the first version of this list (v0.1.4) asked for and has since been done is under
[Done](#done) at the end; move an item there when it lands.

### 1. Foundations
1. **Translations.** gettext is in place (`po/`, `_()`/`N_()` through libfld), but only German has a catalog,
   and most of its 953 strings are not translated yet.
   - Mark the remaining labels for translation: roughly 490 string literals are still passed straight to
     `new Fl_…(…, "Label")` constructors. Add a check to CI that finds new ones.
   - More languages; see `doc/TRANSLATING.md`.
   - Check RTL and long-string layouts.
2. **CI.**
   - Fuzz targets for the parsers that still have none: `libfld/mime.cpp`, the fl-docs EPUB and ODT readers
     and the `.ovpn` import.
   - Fuzzers run 60 seconds each per CI run. Add a nightly run that keeps its corpus (or OSS-Fuzz).
   - A coverage report and a clang-tidy job, not blocking at first.
   - A Fedora or Ubuntu leg (Arch and Debian trixie are built today).
   - Track startup time and memory (`tools/memstat.sh`) from run to run.
3. **Large source files.** Split each into view, model and actions units, following the `fl-settings/pages/`
   pattern: `compositor/view.c` (1.8k lines), `shell/panel.cpp` (1.5k), `fl-ai-chat/main.cpp` (1.5k),
   `fl-term/main.cpp` (1.5k), `fl-media-player/main.cpp` (1.4k).
4. **Clean-up.** `apps/fl-polkit/` holds only a `# TODO` CMakeLists.txt that is never built; the agent is
   `apps/fl-polkit-agent/`. Delete the folder.

### 2. fl-settings
- Consider merging **Drives** into a "Removable Media" section of Power or Devices.
- Add **Reset to defaults** to the remaining pages. Keyboard, Mouse, Panel and Power have it
  (`reset_page_button()` in `settings_common.cpp`).
- Make apply behavior consistent. Most pages apply at once, Displays reverts after a timeout, and Login
  Screen saves through polkit. Show the same status bar and messages on every page.
- Load the external "More" settings programs lazily, and show a hint when a page is left out at build time
  because a library is missing.

### 3. Compositor (fl-wm)
- `xdg-toplevel-drag-v1`.
- A UI in Displays for color management and HDR. fl-wm already offers `color-management-v1` on wlroots 0.20.
- Rounded corners as an option.

### 4. Shell & session
- **Layer-shell for the rest of the shell.** fl-panel and fl-desktop are layer surfaces through `fld-layer`
  (`fld/layer_shell.h`). Move the launcher, OSD, notifications and on-screen keyboard too, so fl-wm's name
  roles can go and they also work under other compositors.
- Notifications grouped by app (inline reply is done).
- Running notifications inside fl-panel would save about 12 MB per session (see
  `doc/evaluations-0.1.4.md`). A design decision, not a quick win.

### 5. Per-app improvements
- **fl-files:** a duplicate finder and a search index.
- **fl-edit:** a split editor, a folder sidebar, a terminal pane (reusing fl-term's widget), and LSP code
  actions (rename and formatting are done).
- **fl-term:** session restore and kitty images (Sixel is done).
- **fl-docs:** annotations and highlights saved to the PDF, form filling.
  *Needs poppler-glib (November 2026):* fl-docs reads PDF through poppler-cpp, which has no API for
  annotations or form fields. poppler-glib has both (`poppler_page_add_annot`, `PopplerFormField`,
  `poppler_document_save`), so this means a second PDF dependency, or moving the PDF backend to it.
- **Optional browsers** (`extras/`, packages `fldesktop-dillo` and `fldesktop-netsurf`, not installed by
  default): fl-netsurf's front end still lacks history and bookmarks windows, page info (certificates),
  the local history and a cookie manager, which NetSurf's core offers through its corewindow API; fl-dillo
  could draw its toolbar with the desktop's icon theme.
- **fl-ai-chat and fl-youtube** (optional packages): tests on recorded responses for each AI backend and
  for yt-dlp's output, so a change on the services' side shows up as a failing test, not a broken app.

### 6. Live image and boot
From `doc/evaluations-0.1.4.md`:
- arm64 images.
- Try a BIOS (legacy boot) install; only UEFI has been tried.
- Secure Boot: the installed system uses unsigned GRUB (no shim).
- Build the ISO from the packages of the same CI run. `packaging/live/build.sh` already takes `.deb` files
  placed in `config/packages.chroot/`.
- The black second between the splash and the login screen while cage starts.

### 7. Later (needs research or large infrastructure)
- **Online accounts layer** (OAuth, credentials in the Secret Service) and its settings page. Design it
  separately before starting; the three apps below depend on it.
- **fl-calendar + contacts (CalDAV/ICS).**
- **fl-mail (IMAP/SMTP).** A very large app (MIME, HTML rendering, offline store, auth).
- **fl-backup (rsync/restic, Btrfs/Snapper snapshots).** Needs research on which backends to support, how to
  schedule and restore, and how to handle root and user data.

### 8. Suggested order
1. Translations and the remaining CI work.
2. Splitting the large files.
3. Layer-shell for the rest of the shell.
4. The per-app improvements and the live image items.
5. The "Later" items, once the accounts layer and the backup research are done.

### Done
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
