# xMenuForge

**xMenuForge is a native Windows 11 right-click context menu platform that lets you design custom menus, nested flyouts, and one-click developer tools directly inside File Explorer.**

Built as the modern Windows 11 successor to xToolsMenu, xMenuForge pairs a lightweight C++20 COM shell extension with an isolated command host and a dark-themed WPF Menu Designer so your most-used scripts, terminals, and file utilities are always one right-click away.

---

## Why xMenuForge?

- **Windows 11 hid custom tools behind "Show more options"** — legacy shell extensions require extra clicks and feel out of place in the modern Explorer menu.
- **Registry hacking is fragile and tedious** — manually editing `HKCR` keys makes organizing nested commands, icons, and context rules error-prone.
- **Heavy shell extensions slow down Explorer** — running scripts or dialogs directly inside `explorer.exe` risks UI freezes and shell crashes.
- **xMenuForge brings full control back to right-click** — registering natively in the Windows 11 modern context menu while executing every command cleanly out-of-process.

---

## Key Features

- **Native Windows 11 Modern & Classic Menus** — Integrates directly into the top-level Windows 11 File Explorer context menu via `IExplorerCommand` and a Sparse Package, with optional Classic (`IContextMenu`) recursive cascading submenus.
- **Visual Menu Designer & Live Preview** — Arrange items with drag-and-drop, build nested Category Flyouts or flattened separator groups, and preview your context menu live inside the dark-themed WPF Settings app.
- **Isolated Command Execution Host** — Hands off every invocation from Explorer to `xMenuForge.Host.exe`, supporting GUI executables, PowerShell (`pwsh` / `powershell`), CMD, and Windows Terminal (`wt.exe`) with token expansion (`{path}`, `{paths}`, `{dir}`, `{name}`, `{stem}`, `{ext}`), elevation, custom working directories, and console visibility control.
- **Built-In Power-User Utilities** — Ships ready to use with dark-themed **Attributes** (timestamps and Explorer visibility toggles), **Take Ownership** (auto-elevating progress dialog), **Open Terminal / PowerShell / CMD** (normal & Admin), **Edit With**, **System Folders**, **Paste to File**, **Copy Name**, and **Copy Path**.
- **Context Rules & Execution Diagnostics** — Target commands by file, folder, background, or extension rules, inspect structured JSONL execution logs with captured stdout/stderr, and import existing layouts from xToolsMenu in one click.

---

## How It Works

1. **Design Your Menu** — Open `xMenuForge.Settings.exe` to drag, group, and customize built-in tools or your own PowerShell, CMD, terminal, and executable commands.
2. **Right-Click Anywhere in Explorer** — `xMenuForge.Shell.dll` renders your menu natively in Windows 11's modern context menu (or classic menu) with zero heavy work inside Explorer.
3. **Execute Safely Out-of-Process** — Clicking an item passes the target paths to `xMenuForge.Host.exe`, which expands tokens, applies elevation or hidden console rules, and runs the command cleanly.
4. **Inspect & Iterate** — Review structured execution logs in `%LOCALAPPDATA%\xMenuForge\logs\executions.jsonl` and refine rules anytime without restarting your workflow.

---

## Privacy & Security

- **100% Local & Offline** — All menu configurations, rules, and execution logs stay strictly on your machine under `%LOCALAPPDATA%\xMenuForge\`.
- **Isolated Execution Boundary** — Explorer never runs user scripts in-process; all commands and dialogs execute in the dedicated `xMenuForge.Host.exe` process.
- **Explicit Elevation Control** — Administrator elevation (`runas`) is configured per command so standard actions stay unprivileged by default.
- **Zero Telemetry & Open Source** — No analytics, background network calls, or accounts; licensed under GPL-3.0.

---

## How It Compares

| Capability | Default Windows 11 / Registry Edits | xMenuForge |
|---|---|---|
| **Windows 11 Modern Menu** | Hidden under "Show more options" | Native top-level `IExplorerCommand` integration |
| **Menu Organization** | Manual registry keys, no visual preview | Drag-and-drop WPF Menu Designer + live preview |
| **Nested Categories** | Limited to 1 level in modern menu | Dark Category Flyouts or flattened separators |
| **Command Safety & Logging** | No capture or diagnostics | Isolated native host + structured JSONL logs |

---

## Architecture

- **`xMenuForge.Shell.dll` (C++20 COM In-Process Server)** — Windows 11 Modern Context Menu (`IExplorerCommand`, `IObjectWithSite`, `IEnumExplorerCommand`) via Sparse Package (`AppxManifest.xml`) plus optional Classic Context Menu (`IContextMenu`, `IShellExtInit`).
- **`xMenuForge.Host.exe` (C++20 Command Runner & Native Dialogs)** — Isolated execution engine with token expansion, environment variables, timeouts, stdout/stderr capture, and built-in dark dialogs.
- **`xMenuForge.Settings.exe` (WPF .NET 10, Dark Theme)** — 9 navigation sections: **Overview**, **Menu Designer**, **Commands**, **Custom Commands**, **Execution**, **Appearance**, **Context Rules**, **Integrations**, and **Diagnostics**, backed by atomic versioned JSON at `%LOCALAPPDATA%\xMenuForge\config.json`.

## Build & Install (Release | x64)

Prerequisites: Visual Studio 2022/2026 C++ Desktop toolchain + Windows 11 SDK + CMake + .NET 10 SDK (optional: Inno Setup 6 for `xMenuForge-Setup.exe`).

```powershell
# Build Release | x64 and stage to dist\xMenuForge
.\.build.ps1

# Build, install to %LOCALAPPDATA%\Programs\xMenuForge, and register with Explorer
.\.build.ps1 -Install -RestartExplorer

# Build including Inno Setup installer
.\.build.ps1 -BuildInstaller
```

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)**. See [LICENSE](LICENSE) for details.
