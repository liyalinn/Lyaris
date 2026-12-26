<div align="center">

# Lyaris

A minimal native application and file launcher for Windows 11 written in pure CRT-free C.

<img src="assets/preview.png" width="820" alt="Lyaris">

Single `~157 KB` executable · `~0.1–0.4 MB` idle RAM · zero runtime dependencies

</div>

## Size & RAM

- **Binary:** `157.0 KB` single portable executable (5 core Win32 DLLs, zero CRT)
- **Config:** `%LOCALAPPDATA%\Lyaris\config.ini` (editable in-app via **Configure**)

| Setup | Idle RAM | Background Processes |
|---|---|---|
| **Lyaris** (Disabled Windows Start) | **~0.1–0.4 MB** (~1.3–2 MB commit) | `lyaris.exe` |
| **Windows Start only** | **~80–150+ MB** (~150–300+ MB commit) | `StartMenuExperienceHost.exe`, `SearchHost.exe`, `WSearch` |

## Usage

- Run `lyaris.exe` and press `Alt+Space` to toggle the launcher.
- Type to search installed apps, indexed files/folders, and built-in commands.
- Prefix with `>` to run a shell command (e.g. `> whoami`), or type a URL/path (`github.com`, `localhost:3000`, `C:\Windows`, `%appdata%`).
- Type `Configure` to edit settings, hotkeys, extra folders, custom commands, and hidden items in-app.
- Press `Ctrl+N` on any hotkey in Settings to add another binding, `Ctrl+X` to remove the last one, or `Ctrl+D` to reset.
- Run `lyaris.exe --quit` to exit, or `lyaris.exe --uninstall` to uninstall.

## Configure

Open **Configure** directly inside Lyaris.

<div align="center">
  <img src="assets/settings.png" width="820" alt="Lyaris Settings">
</div>

<br>

| Option | Default | Values |
|---|---|---|
| `Start at Login` | `Off` | `On`, `Off` |
| `Disable Windows Start` | `Off` | `On`, `Off` |
| `Trim Memory` | `On` | `On`, `Off` |
| `Show Taskbar` | `On` | `On`, `Off` |
| `Theme` | `Auto` | `Auto`, `Dark`, `Light` |
| `Backdrop` | `Glass` | `Glass`, `Acrylic`, `Mica`, `Solid` |
| `Opacity` | `16%` | `0%` – `90%` |
| `Width` | `28%` | `15%` – `100%` |
| `Height` | `50%` | `15%` – `100%` |
| `Position X` | `0` | `-100` – `100` |
| `Position Y` | `-56` | `-100` – `100` |
| `Font` | `Bahnschrift` | 8 presets (or any installed font in `config.ini`) |
| `Placeholder` | *(blank)* | Custom text |
| `Web Search URL` | `https://www.google.com/search?q=` | Custom URL |
| `Index User Folders` | `On` | `On`, `Off` |
| `Max Files` | `60000` | `1000` – `2000000` |
| `Open` | `Alt+Space` | `Win`, `LWin`, `RWin`, or key combo |
| `Favorite` | `Ctrl+F` | Key combo or `None` |
| `Hide` | `Ctrl+H` | Key combo or `None` |
| `Open Explorer` | `Ctrl+E` | Key combo or `None` |
| `Web Search` | `Ctrl+S` | Key combo or `None` |
| `Run as Admin` | `Ctrl+Shift+Enter` | Key combo or `None` |
| `Quick Launch` | `Alt` | Modifier (`Alt`, `Ctrl`, `Shift`, combo, or `None`) + `1`–`9` |
| `New Item` | `Ctrl+N` | Key combo or `None` |
| `Delete Item` | `Ctrl+X` | Key combo or `None` |
| `Back` | `Ctrl+B` | Key combo or `None` |
| `Reset Default` | `Ctrl+D` | Key combo or `None` |
| `Extra Folders` | `0` | Folder picker list |
| `Custom Commands` | `40` | `Name \| aliases = command` (`@` hides console) |
| `Hidden Items` | `0` | File picker list |
| `Quit` | — | Exit Lyaris |

> **`Disable Windows Start`:** Disables `WSearch`, sets registry policies to prevent `StartMenuExperienceHost.exe` and `SearchHost.exe` from launching, and injects `lyaris_tb.dll` into `explorer.exe` to hide the Start button.

> **`Start at Login`:** Runs at highest privileges via Task Scheduler so Windows UIPI doesn't block the hotkey over elevated windows.

## Build

Requires MinGW-w64 GCC (`gcc`, `windres`, `objdump`).

```powershell
.\build.ps1            # native CPU build
.\build.ps1 -Portable  # universal x86-64 build
```

Output: `build\lyaris.exe`.

## License

[MIT License](LICENSE)
