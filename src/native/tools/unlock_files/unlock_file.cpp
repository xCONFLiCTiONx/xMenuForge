#define _CRT_SECURE_NO_WARNINGS
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <winternl.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <restartmanager.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <winsvc.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "ntdll.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "rstrtmgr.lib")
#pragma comment(lib, "version.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace fs = std::filesystem;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// NTAPI definitions
#define XMF_SystemExtendedHandleInformation 0x40
#define XMF_ObjectNameInformation 1
#define XMF_ProcessCommandLineInformation 60
#ifndef STATUS_INFO_LENGTH_MISMATCH
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004L)
#endif

typedef struct _XMF_SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX {
    PVOID Object;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR HandleValue;
    ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex;
    USHORT ObjectTypeIndex;
    ULONG HandleAttributes;
    ULONG Reserved;
} XMF_SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX, *PXMF_SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX;

typedef struct _XMF_SYSTEM_HANDLE_INFORMATION_EX {
    ULONG_PTR NumberOfHandles;
    ULONG_PTR Reserved;
    XMF_SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX Handles[1];
} XMF_SYSTEM_HANDLE_INFORMATION_EX, *PXMF_SYSTEM_HANDLE_INFORMATION_EX;

using PFN_NtQuerySystemInformation = NTSTATUS(NTAPI*)(
    ULONG SystemInformationClass,
    PVOID SystemInformation,
    ULONG SystemInformationLength,
    PULONG ReturnLength);

using PFN_NtQueryObject = NTSTATUS(NTAPI*)(
    HANDLE Handle,
    ULONG ObjectInformationClass,
    PVOID ObjectInformation,
    ULONG ObjectInformationLength,
    PULONG ReturnLength);

using PFN_NtQueryInformationProcess = NTSTATUS(NTAPI*)(
    HANDLE ProcessHandle,
    ULONG ProcessInformationClass,
    PVOID ProcessInformation,
    ULONG ProcessInformationLength,
    PULONG ReturnLength);

// Theme Colors (Dark Gray + Warm Orange Design System)
constexpr COLORREF COL_BG_APP        = RGB(18, 18, 20);    // #121214
constexpr COLORREF COL_BG_DRAWER     = RGB(21, 21, 24);    // #151518
constexpr COLORREF COL_BG_CARD       = RGB(26, 26, 30);    // #1A1A1E
constexpr COLORREF COL_BG_RAISED     = RGB(34, 34, 39);    // #222227
constexpr COLORREF COL_BG_RAISED_HOV = RGB(46, 46, 54);
constexpr COLORREF COL_BORDER        = RGB(44, 44, 51);    // #2C2C33
constexpr COLORREF COL_BORDER_HOV    = RGB(82, 82, 91);    // #52525B
constexpr COLORREF COL_ORANGE        = RGB(243, 128, 32);  // #F38020
constexpr COLORREF COL_ORANGE_BRIGHT = RGB(250, 173, 63);  // #FAAD3F
constexpr COLORREF COL_ORANGE_PRESS  = RGB(217, 110, 20);
constexpr COLORREF COL_ORANGE_TINT   = RGB(43, 27, 14);    // #2B1B0E
constexpr COLORREF COL_DANGER_BG     = RGB(51, 20, 23);    // #331417
constexpr COLORREF COL_DANGER_HOV    = RGB(74, 26, 31);
constexpr COLORREF COL_DANGER_PRESS  = RGB(105, 30, 36);
constexpr COLORREF COL_DANGER_BORDER = RGB(239, 68, 68);   // #EF4444
constexpr COLORREF COL_DANGER_TEXT   = RGB(252, 165, 165); // #FCA5A5
constexpr COLORREF COL_SUCCESS       = RGB(34, 197, 94);   // #22C55E
constexpr COLORREF COL_SUCCESS_BG    = RGB(14, 41, 24);    // #0E2918
constexpr COLORREF COL_TEXT_PRIMARY  = RGB(244, 244, 245); // #F4F4F5
constexpr COLORREF COL_TEXT_MUTED    = RGB(161, 161, 170); // #A1A1AA
constexpr COLORREF COL_TEXT_SUBTLE   = RGB(113, 113, 122); // #71717A

// Control IDs
enum ControlId : int {
    ID_EDIT_PATH = 101,
    ID_BTN_BROWSE_FILE = 102,
    ID_BTN_BROWSE_FOLDER = 103,
    ID_CHK_RECURSIVE = 104,
    ID_BTN_SCAN = 105,
    ID_PROGRESS = 106,
    ID_LIST_LOCKS = 107,
    ID_EDIT_DETAILS = 108,
    ID_BTN_KILL_PROC = 109,
    ID_BTN_CLOSE_HANDLE = 110,
    ID_BTN_CLOSE_ALL = 111,
    ID_BTN_OPEN_LOC = 112,
    ID_BTN_COPY_INFO = 113,
    ID_BTN_RESCAN = 114,
};

#define WM_SCAN_PROGRESS (WM_APP + 1)
#define WM_SCAN_COMPLETE (WM_APP + 2)

// Data Structures
struct ProcessInfo {
    DWORD pid = 0;
    DWORD parentPid = 0;
    std::wstring name;
    std::wstring parentName;
    std::wstring exePath;
    std::wstring fileDescription;
    std::wstring productName;
    std::wstring companyName;
    std::wstring fileVersion;
    std::wstring commandLine;
    std::wstring userName;
    std::wstring isElevatedText;
    DWORD sessionId = 0;
    std::wstring startTime;
    double memoryMB = 0.0;
    std::wstring windowTitle;
    std::vector<std::wstring> services;
    std::wstring rmAppName;
    std::wstring rmServiceShortName;
    bool isSystemCritical = false;
    bool accessDenied = false;
};

struct LockEntry {
    DWORD pid = 0;
    ULONG_PTR handleValue = 0;
    ULONG grantedAccess = 0;
    std::wstring accessText;
    std::wstring lockType;       // "File Handle", "Mapped Module", "Mapped File", "Restart Manager"
    std::wstring ntPath;
    std::wstring win32Path;
    bool canCloseHandle = false;
};

struct ScanResult {
    std::wstring targetInput;
    std::wstring targetFull;
    std::wstring targetNt;
    bool isDirectory = false;
    bool recursive = false;
    DWORD totalHandlesScanned = 0;
    ULONGLONG elapsedMs = 0;
    std::wstring errorMsg;
    std::vector<LockEntry> locks;
    std::map<DWORD, ProcessInfo> processes;
};

struct ScanThreadParams {
    HWND hwnd = nullptr;
    std::wstring targetPath;
    bool recursive = false;
};

struct DriveMapping {
    std::wstring driveLetter; // e.g. L"C:"
    std::wstring ntDevice;    // e.g. L"\\Device\\HarddiskVolume3"
};

// Globals for UI state
struct AppState {
    HINSTANCE hInst = nullptr;
    bool isAdmin = false;
    bool isScanning = false;
    bool recursiveChecked = true;
    int selectedIndex = -1;
    std::wstring statusText = L"Ready";
    std::wstring summaryText = L"Select a file or folder and click Scan to inspect locks.";
    ScanResult lastResult;

    // Controls
    HWND hwndMain = nullptr;
    HWND hEditPath = nullptr;
    HWND hBtnFile = nullptr;
    HWND hBtnFolder = nullptr;
    HWND hChkRecursive = nullptr;
    HWND hBtnScan = nullptr;
    HWND hProgress = nullptr;
    HWND hListLocks = nullptr;
    HWND hHeader = nullptr;
    HWND hEditDetails = nullptr;
    HWND hBtnKill = nullptr;
    HWND hBtnCloseHandle = nullptr;
    HWND hBtnCloseAll = nullptr;
    HWND hBtnOpenLoc = nullptr;
    HWND hBtnCopyInfo = nullptr;
    HWND hBtnRescan = nullptr;

    // GDI resources
    HBRUSH hBrApp = nullptr;
    HBRUSH hBrCard = nullptr;
    HBRUSH hBrDrawer = nullptr;
    HFONT hFontTitle = nullptr;
    HFONT hFontSub = nullptr;
    HFONT hFontUi = nullptr;
    HFONT hFontUiBold = nullptr;
    HFONT hFontMono = nullptr;

    // Placement tracking
    RECT lastNormalRect{0, 0, 0, 0};
    bool hasValidNormalRect = false;
};

static AppState g_app;

// Utility Helpers
static int ScaleDpi(UINT dpi, int px) {
    return MulDiv(px, static_cast<int>(dpi ? dpi : 96), 96);
}

static int ScaleHwnd(HWND hwnd, int px) {
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96;
    return ScaleDpi(dpi, px);
}

static std::wstring ToLower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

static std::wstring Trim(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n')) s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\r' || s.front() == L'\n')) s.erase(s.begin());
    return s;
}

static bool StartsWithInsensitive(const std::wstring& s, const std::wstring& prefix) {
    if (s.size() < prefix.size()) return false;
    return _wcsnicmp(s.c_str(), prefix.c_str(), prefix.size()) == 0;
}

static std::wstring FormatHexPtr(ULONG_PTR val) {
    std::wostringstream oss;
    oss << L"0x" << std::uppercase << std::hex << val;
    return oss.str();
}

static std::wstring FormatHex32(ULONG val) {
    std::wostringstream oss;
    oss << L"0x" << std::uppercase << std::hex << std::setw(8) << std::setfill(L'0') << val;
    return oss.str();
}

static std::wstring JoinVec(const std::vector<std::wstring>& items, const wchar_t* sep) {
    std::wstring out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += sep;
        out += items[i];
    }
    return out;
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring w(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

static void CopyToClipboard(HWND hwnd, const std::wstring& text) {
    if (text.empty()) return;
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        if (void* p = GlobalLock(hMem)) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        }
    }
    CloseClipboard();
}

static void ApplyDarkThemeToWindow(HWND hwnd) {
    if (!hwnd) return;
    BOOL useDark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark, sizeof(useDark));

    DWORD cornerPref = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    COLORREF caption = COL_BG_DRAWER;
    COLORREF border = COL_BORDER;
    COLORREF text = COL_TEXT_PRIMARY;
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
    DwmSetWindowAttribute(hwnd, DWMWA_TEXT_COLOR, &text, sizeof(text));
}

static void EnableUxThemeDarkMode() {
    using fnSetPreferredAppMode = int(WINAPI*)(int);
    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (!hUx) hUx = LoadLibraryW(L"uxtheme.dll");
    if (hUx) {
        auto fn = reinterpret_cast<fnSetPreferredAppMode>(GetProcAddress(hUx, MAKEINTRESOURCEA(135)));
        if (fn) fn(2); // ForceDark
    }
}

static void ApplyAppIcons(HWND hwnd, HINSTANCE hInst) {
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96;
    int bigSz = ScaleDpi(dpi, 32);
    int smSz = ScaleDpi(dpi, 16);
    HICON hBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, bigSz, bigSz, LR_DEFAULTCOLOR));
    HICON hSm = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, smSz, smSz, LR_DEFAULTCOLOR));
    if (hBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBig));
    if (hSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hSm));
}

static bool IsCurrentProcessAdmin() {
    BOOL isAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    return isAdmin == TRUE;
}

static BOOL SetPrivilege(HANDLE hToken, LPCWSTR privilege, BOOL enable) {
    TOKEN_PRIVILEGES tp{};
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, privilege, &luid)) return FALSE;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = enable ? SE_PRIVILEGE_ENABLED : 0;
    if (!AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), nullptr, nullptr)) return FALSE;
    return GetLastError() == ERROR_SUCCESS;
}

// ============================================================================
// Window Placement Persistence & WorkArea Clamping
// ============================================================================

static std::wstring GetPlacementPath() {
    PWSTR localAppData = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        base = localAppData;
        CoTaskMemFree(localAppData);
    } else {
        WCHAR buf[MAX_PATH] = {};
        GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        base = buf;
    }
    if (base.empty()) return {};
    std::wstring dir = base + L"\\xMenuForge";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir + L"\\unlockfiles_window.json";
}

static void ClampRectToMonitor(RECT& rc, HMONITOR hMon, UINT dpi) {
    if (!hMon) {
        hMon = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(hMon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }
    const RECT& wa = mi.rcWork;
    int waW = wa.right - wa.left;
    int waH = wa.bottom - wa.top;
    int margin = ScaleDpi(dpi, 16);
    int maxW = std::max(320, waW - margin);
    int maxH = std::max(240, waH - margin);

    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w > maxW) w = maxW;
    if (h > maxH) h = maxH;
    if (w < 320) w = std::min(maxW, 320);
    if (h < 240) h = std::min(maxH, 240);

    if (rc.left < wa.left) rc.left = wa.left;
    if (rc.top < wa.top) rc.top = wa.top;
    if (rc.left + w > wa.right) rc.left = std::max(wa.left, wa.right - w);
    if (rc.top + h > wa.bottom) rc.top = std::max(wa.top, wa.bottom - h);

    rc.right = rc.left + w;
    rc.bottom = rc.top + h;
}

static bool ExtractJsonInt(const std::string& json, const char* key, int& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size()) return false;
    char* endPtr = nullptr;
    long val = strtol(json.c_str() + pos, &endPtr, 10);
    if (endPtr == json.c_str() + pos) return false;
    outVal = static_cast<int>(val);
    return true;
}

static bool ExtractJsonBool(const std::string& json, const char* key, bool& outVal) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (json.compare(pos, 4, "true") == 0) { outVal = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { outVal = false; return true; }
    return false;
}

static void LoadWindowPlacement(RECT& outRect, bool& outMaximized) {
    outMaximized = false;
    POINT ptCursor{};
    GetCursorPos(&ptCursor);
    HMONITOR hMon = MonitorFromPoint(ptCursor, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(hMon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }

    // Default size <= 1120x640 DIPs (940x610 DIPs)
    HDC hdc = GetDC(nullptr);
    UINT sysDpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);

    int defW = ScaleDpi(sysDpi, 940);
    int defH = ScaleDpi(sysDpi, 610);
    outRect.left = mi.rcWork.left + std::max(0L, ((mi.rcWork.right - mi.rcWork.left) - defW) / 2);
    outRect.top = mi.rcWork.top + std::max(0L, ((mi.rcWork.bottom - mi.rcWork.top) - defH) / 2);
    outRect.right = outRect.left + defW;
    outRect.bottom = outRect.top + defH;
    ClampRectToMonitor(outRect, hMon, sysDpi);

    std::wstring path = GetPlacementPath();
    if (path.empty()) return;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string content = oss.str();

    int l = 0, t = 0, w = 0, h = 0;
    if (ExtractJsonInt(content, "left", l) &&
        ExtractJsonInt(content, "top", t) &&
        ExtractJsonInt(content, "width", w) &&
        ExtractJsonInt(content, "height", h) &&
        w >= 400 && h >= 300) {
        RECT loaded{l, t, l + w, t + h};
        HMONITOR mon = MonitorFromRect(&loaded, MONITOR_DEFAULTTONEAREST);
        ClampRectToMonitor(loaded, mon, sysDpi);
        outRect = loaded;
        ExtractJsonBool(content, "maximized", outMaximized);
    }
}

static void SaveWindowPlacement(HWND hwnd) {
    if (!hwnd) return;
    std::wstring path = GetPlacementPath();
    if (path.empty()) return;

    bool isMax = (IsZoomed(hwnd) != FALSE);
    RECT rc = g_app.hasValidNormalRect ? g_app.lastNormalRect : RECT{};
    if (!isMax && !IsIconic(hwnd)) {
        GetWindowRect(hwnd, &rc);
    }
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        WINDOWPLACEMENT wp{sizeof(wp)};
        if (GetWindowPlacement(hwnd, &wp)) {
            rc = wp.rcNormalPosition;
        }
    }
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;

    std::ostringstream oss;
    oss << "{\n"
        << "  \"left\": " << rc.left << ",\n"
        << "  \"top\": " << rc.top << ",\n"
        << "  \"width\": " << (rc.right - rc.left) << ",\n"
        << "  \"height\": " << (rc.bottom - rc.top) << ",\n"
        << "  \"maximized\": " << (isMax ? "true" : "false") << "\n"
        << "}\n";

    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        std::string s = oss.str();
        ofs.write(s.data(), static_cast<std::streamsize>(s.size()));
    }
}

// ============================================================================
// Dark Modal Dialogs (Confirmation & Notice — Never white Win32 MessageBox)
// ============================================================================

struct ModalButtonSpec {
    std::wstring text;
    int id = 0;
    int style = 0; // 0 = secondary, 1 = primary orange, 2 = danger red
    bool hovered = false;
};

static int ShowDarkModalDialog(HWND owner, const std::wstring& title, const std::wstring& header,
                               const std::wstring& bodyText,
                               const std::vector<ModalButtonSpec>& buttons,
                               int defaultBtnId, bool dangerBanner = false) {
    struct DlgState {
        std::wstring header;
        std::wstring body;
        std::vector<ModalButtonSpec> btns;
        int defaultId = IDCANCEL;
        int resultId = IDCANCEL;
        bool danger = false;
        HFONT hFontHeader = nullptr;
        HFONT hFontBody = nullptr;
        HFONT hFontBtn = nullptr;
        HBRUSH hBrBody = nullptr;
        HBRUSH hBrEdit = nullptr;
        HBRUSH hBrDanger = nullptr;
        HWND hEditBody = nullptr;
        std::vector<HWND> btnHwnds;
    };

    DlgState st;
    st.header = header;
    st.body = bodyText;
    st.btns = buttons;
    st.defaultId = defaultBtnId;
    st.danger = dangerBanner;

    static const wchar_t* kCls = L"xMenuForgeUnlockModalDlg";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            auto* s = reinterpret_cast<DlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            switch (msg) {
            case WM_CREATE: {
                auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
                s = static_cast<DlgState*>(cs->lpCreateParams);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
                ApplyDarkThemeToWindow(hwnd);
                ApplyAppIcons(hwnd, cs->hInstance);

                UINT dpi = GetDpiForWindow(hwnd);
                s->hBrBody = CreateSolidBrush(COL_BG_APP);
                s->hBrEdit = CreateSolidBrush(COL_BG_CARD);
                s->hBrDanger = CreateSolidBrush(COL_DANGER_BG);
                s->hFontHeader = CreateFontW(-MulDiv(11, dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                             DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
                s->hFontBody = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                           FIXED_PITCH | FF_MODERN, L"Consolas");
                s->hFontBtn = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                          DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

                RECT rc{};
                GetClientRect(hwnd, &rc);
                int pad = ScaleDpi(dpi, 16);
                int headerH = ScaleDpi(dpi, 32);
                int footerH = ScaleDpi(dpi, 54);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;

                HWND hLbl = CreateWindowW(L"STATIC", s->header.c_str(),
                                          WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                          pad, ScaleDpi(dpi, 14), w - pad * 2, headerH,
                                          hwnd, nullptr, cs->hInstance, nullptr);
                SendMessageW(hLbl, WM_SETFONT, reinterpret_cast<WPARAM>(s->hFontHeader), TRUE);

                int editTop = ScaleDpi(dpi, 50);
                int editH = std::max(ScaleDpi(dpi, 80), h - editTop - footerH - ScaleDpi(dpi, 10));
                s->hEditBody = CreateWindowW(L"EDIT", s->body.c_str(),
                                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                             pad + 1, editTop + 1, w - pad * 2 - 2, editH - 2,
                                             hwnd, nullptr, cs->hInstance, nullptr);
                SendMessageW(s->hEditBody, WM_SETFONT, reinterpret_cast<WPARAM>(s->hFontBody), TRUE);
                SetWindowTheme(s->hEditBody, L"DarkMode_Explorer", nullptr);

                int btnW = ScaleDpi(dpi, 128);
                int btnH = ScaleDpi(dpi, 32);
                int gap = ScaleDpi(dpi, 10);
                int curX = w - pad;
                int btnY = h - footerH + (footerH - btnH) / 2;
                for (int i = static_cast<int>(s->btns.size()) - 1; i >= 0; --i) {
                    int thisW = (s->btns[i].text.size() > 14) ? ScaleDpi(dpi, 152) : btnW;
                    curX -= thisW;
                    HWND hBtn = CreateWindowW(L"BUTTON", s->btns[i].text.c_str(),
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                              curX, btnY, thisW, btnH,
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(s->btns[i].id)),
                                              cs->hInstance, nullptr);
                    SendMessageW(hBtn, WM_SETFONT, reinterpret_cast<WPARAM>(s->hFontBtn), TRUE);
                    s->btnHwnds.push_back(hBtn);
                    curX -= gap;
                }
                return 0;
            }
            case WM_ERASEBKGND: {
                if (!s) break;
                RECT rc{};
                GetClientRect(hwnd, &rc);
                HDC hdc = reinterpret_cast<HDC>(wp);
                UINT dpi = GetDpiForWindow(hwnd);
                int footerH = ScaleDpi(dpi, 54);

                RECT rcBody = rc;
                rcBody.bottom -= footerH;
                FillRect(hdc, &rcBody, s->hBrBody);

                RECT rcFoot = rc;
                rcFoot.top = rc.bottom - footerH;
                HBRUSH hBrFoot = CreateSolidBrush(COL_BG_DRAWER);
                FillRect(hdc, &rcFoot, hBrFoot);
                DeleteObject(hBrFoot);

                HPEN hPen = CreatePen(PS_SOLID, 1, COL_BORDER);
                HGDIOBJ oldP = SelectObject(hdc, hPen);
                MoveToEx(hdc, 0, rcFoot.top, nullptr);
                LineTo(hdc, rc.right, rcFoot.top);
                SelectObject(hdc, oldP);
                DeleteObject(hPen);

                if (s->hEditBody) {
                    RECT er{};
                    GetWindowRect(s->hEditBody, &er);
                    MapWindowPoints(HWND_DESKTOP, hwnd, reinterpret_cast<LPPOINT>(&er), 2);
                    InflateRect(&er, 1, 1);
                    HPEN hEP = CreatePen(PS_SOLID, 1, s->danger ? COL_DANGER_BORDER : COL_BORDER);
                    HGDIOBJ op = SelectObject(hdc, hEP);
                    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
                    Rectangle(hdc, er.left, er.top, er.right, er.bottom);
                    SelectObject(hdc, ob);
                    SelectObject(hdc, op);
                    DeleteObject(hEP);
                }
                return 1;
            }
            case WM_CTLCOLORSTATIC: {
                if (!s) break;
                HDC hdc = reinterpret_cast<HDC>(wp);
                HWND ctrl = reinterpret_cast<HWND>(lp);
                if (ctrl == s->hEditBody) {
                    SetTextColor(hdc, COL_TEXT_PRIMARY);
                    SetBkColor(hdc, COL_BG_CARD);
                    return reinterpret_cast<LRESULT>(s->hBrEdit);
                }
                SetTextColor(hdc, s->danger ? COL_DANGER_TEXT : COL_ORANGE_BRIGHT);
                SetBkColor(hdc, COL_BG_APP);
                return reinterpret_cast<LRESULT>(s->hBrBody);
            }
            case WM_DRAWITEM: {
                if (!s) break;
                auto* dis = reinterpret_cast<LPDRAWITEMSTRUCT>(lp);
                for (const auto& b : s->btns) {
                    if (static_cast<UINT>(b.id) == dis->CtlID) {
                        bool pressed = (dis->itemState & ODS_SELECTED) != 0;
                        COLORREF bg = COL_BG_RAISED;
                        COLORREF border = COL_BORDER;
                        COLORREF fg = COL_TEXT_PRIMARY;
                        if (b.style == 1) {
                            bg = pressed ? COL_ORANGE_PRESS : COL_ORANGE;
                            border = COL_ORANGE_BRIGHT;
                            fg = COL_BG_APP;
                        } else if (b.style == 2) {
                            bg = pressed ? COL_DANGER_PRESS : COL_DANGER_BG;
                            border = COL_DANGER_BORDER;
                            fg = COL_DANGER_TEXT;
                        } else {
                            bg = pressed ? COL_BG_RAISED_HOV : COL_BG_RAISED;
                        }
                        HBRUSH hBr = CreateSolidBrush(bg);
                        FillRect(dis->hDC, &dis->rcItem, hBr);
                        DeleteObject(hBr);

                        HPEN hPen = CreatePen(PS_SOLID, 1, border);
                        HGDIOBJ op = SelectObject(dis->hDC, hPen);
                        HGDIOBJ ob = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                        Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                        SelectObject(dis->hDC, ob);
                        SelectObject(dis->hDC, op);
                        DeleteObject(hPen);

                        SetTextColor(dis->hDC, fg);
                        SetBkMode(dis->hDC, TRANSPARENT);
                        DrawTextW(dis->hDC, b.text.c_str(), -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        return TRUE;
                    }
                }
                break;
            }
            case WM_COMMAND: {
                if (!s) break;
                int id = LOWORD(wp);
                if (id == IDOK) id = s->defaultId;
                for (const auto& b : s->btns) {
                    if (b.id == id || id == IDCANCEL) {
                        s->resultId = id;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                }
                break;
            }
            case WM_CLOSE:
                if (s) s->resultId = IDCANCEL;
                DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY:
                if (s) {
                    if (s->hFontHeader) DeleteObject(s->hFontHeader);
                    if (s->hFontBody) DeleteObject(s->hFontBody);
                    if (s->hFontBtn) DeleteObject(s->hFontBtn);
                    if (s->hBrBody) DeleteObject(s->hBrBody);
                    if (s->hBrEdit) DeleteObject(s->hBrEdit);
                    if (s->hBrDanger) DeleteObject(s->hBrDanger);
                }
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };
        wc.hInstance = g_app.hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(COL_BG_APP);
        wc.lpszClassName = kCls;
        RegisterClassExW(&wc);
        registered = true;
    }

    HMONITOR hMon = owner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(hMon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    int w = ScaleDpi(dpi, 580);
    int h = ScaleDpi(dpi, 360);
    RECT rc{0, 0, w, h};
    if (owner) {
        RECT orc{};
        GetWindowRect(owner, &orc);
        rc.left = orc.left + ((orc.right - orc.left) - w) / 2;
        rc.top = orc.top + ((orc.bottom - orc.top) - h) / 2;
    } else {
        rc.left = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
        rc.top = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;
    }
    rc.right = rc.left + w;
    rc.bottom = rc.top + h;
    ClampRectToMonitor(rc, hMon, dpi);

    if (owner) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kCls, title.c_str(),
                               WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                               rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                               owner, nullptr, g_app.hInst, &st);
    if (!dlg) {
        if (owner) EnableWindow(owner, TRUE);
        return IDCANCEL;
    }

    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg{};
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                st.resultId = IDCANCEL;
                DestroyWindow(dlg);
                continue;
            }
            if (msg.wParam == VK_RETURN && st.defaultId != 0) {
                st.resultId = st.defaultId;
                DestroyWindow(dlg);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
    }
    return st.resultId;
}

static void ShowDarkNotice(HWND owner, const std::wstring& title, const std::wstring& header, const std::wstring& body) {
    ShowDarkModalDialog(owner, title, header, body, {{L"OK", IDOK, 1}}, IDOK, false);
}

// ============================================================================
// Drive / NT Device Path Normalization & Matching
// ============================================================================

static std::vector<DriveMapping> BuildDriveMappings() {
    std::vector<DriveMapping> map;
    for (wchar_t ch = L'A'; ch <= L'Z'; ++ch) {
        wchar_t drive[3] = {ch, L':', L'\0'};
        wchar_t target[1024] = {};
        if (QueryDosDeviceW(drive, target, 1024) > 0) {
            std::wstring dev = target;
            // Resolve subst drives like \??\C:\Folder recursively
            for (int depth = 0; depth < 4; ++depth) {
                if (dev.rfind(L"\\??\\", 0) == 0 && dev.size() >= 6 && dev[5] == L':') {
                    wchar_t subDrive[3] = {dev[4], L':', L'\0'};
                    wchar_t subTarget[1024] = {};
                    if (QueryDosDeviceW(subDrive, subTarget, 1024) > 0) {
                        dev = std::wstring(subTarget) + dev.substr(6);
                        continue;
                    }
                }
                break;
            }
            map.push_back({drive, dev});
        }
    }
    // Sort longer device prefixes first so subst paths match before root volume paths
    std::sort(map.begin(), map.end(), [](const DriveMapping& a, const DriveMapping& b) {
        return a.ntDevice.size() > b.ntDevice.size();
    });
    return map;
}

static std::wstring StripExtendedPrefix(std::wstring p) {
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        return L"\\\\" + p.substr(8);
    }
    if (p.rfind(L"\\\\?\\", 0) == 0) {
        return p.substr(4);
    }
    if (p.rfind(L"\\??\\", 0) == 0) {
        return p.substr(4);
    }
    return p;
}

static std::wstring TrimTrailingSlashExceptRoot(std::wstring p) {
    while (p.size() > 1 && (p.back() == L'\\' || p.back() == L'/')) {
        if (p.size() == 3 && p[1] == L':') break; // keep "C:\"
        p.pop_back();
    }
    return p;
}

static std::wstring NtPathToWin32Path(const std::wstring& ntPath, const std::vector<DriveMapping>& drives) {
    std::wstring p = StripExtendedPrefix(ntPath);
    for (const auto& d : drives) {
        if (StartsWithInsensitive(p, d.ntDevice)) {
            if (p.size() == d.ntDevice.size() || p[d.ntDevice.size()] == L'\\') {
                return d.driveLetter + p.substr(d.ntDevice.size());
            }
        }
    }
    if (StartsWithInsensitive(p, L"\\Device\\Mup\\")) {
        return L"\\\\" + p.substr(12);
    }
    return p;
}

static std::wstring DosPathToNtPath(const std::wstring& dosPath, const std::vector<DriveMapping>& drives) {
    std::wstring clean = StripExtendedPrefix(dosPath);
    if (clean.size() >= 2 && clean[1] == L':') {
        wchar_t drive[3] = {static_cast<wchar_t>(towupper(clean[0])), L':', L'\0'};
        for (const auto& d : drives) {
            if (_wcsicmp(d.driveLetter.c_str(), drive) == 0) {
                return d.ntDevice + clean.substr(2);
            }
        }
    }
    if (clean.rfind(L"\\\\", 0) == 0) {
        return L"\\Device\\Mup\\" + clean.substr(2);
    }
    return clean;
}

static void CollectCanonicalTargets(const std::wstring& inputPath,
                                    const std::vector<DriveMapping>& drives,
                                    std::wstring& outFullDos,
                                    std::vector<std::wstring>& outTargetNtList,
                                    bool& outIsDir) {
    outTargetNtList.clear();
    outIsDir = false;

    std::vector<wchar_t> fullBuf(4096, L'\0');
    DWORD len = GetFullPathNameW(inputPath.c_str(), static_cast<DWORD>(fullBuf.size()), fullBuf.data(), nullptr);
    outFullDos = (len > 0 && len < fullBuf.size()) ? std::wstring(fullBuf.data(), len) : inputPath;
    outFullDos = TrimTrailingSlashExceptRoot(StripExtendedPrefix(outFullDos));

    DWORD attrs = GetFileAttributesW(outFullDos.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        outIsDir = true;
    }

    auto addUniqueNt = [&](std::wstring candidate) {
        candidate = TrimTrailingSlashExceptRoot(candidate);
        if (candidate.empty()) return;
        for (const auto& existing : outTargetNtList) {
            if (_wcsicmp(existing.c_str(), candidate.c_str()) == 0) return;
        }
        outTargetNtList.push_back(std::move(candidate));
    };

    // Always include QueryDosDevice mapping of the input full path
    addUniqueNt(DosPathToNtPath(outFullDos, drives));

    // Also open metadata-only handle (dwDesiredAccess = 0 works even on exclusively locked files!)
    HANDLE hMeta = CreateFileW(outFullDos.c_str(), 0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (hMeta != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION bhfi{};
        if (GetFileInformationByHandle(hMeta, &bhfi)) {
            outIsDir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        }
        std::vector<wchar_t> ntBuf(4096, L'\0');
        DWORD nLen = GetFinalPathNameByHandleW(hMeta, ntBuf.data(), static_cast<DWORD>(ntBuf.size()), VOLUME_NAME_NT);
        if (nLen > 0 && nLen < ntBuf.size()) {
            addUniqueNt(std::wstring(ntBuf.data(), nLen));
        }
        std::vector<wchar_t> dosBuf(4096, L'\0');
        DWORD dLen = GetFinalPathNameByHandleW(hMeta, dosBuf.data(), static_cast<DWORD>(dosBuf.size()), VOLUME_NAME_DOS);
        if (dLen > 0 && dLen < dosBuf.size()) {
            std::wstring finalDos = TrimTrailingSlashExceptRoot(StripExtendedPrefix(std::wstring(dosBuf.data(), dLen)));
            if (!finalDos.empty()) {
                outFullDos = finalDos;
                addUniqueNt(DosPathToNtPath(finalDos, drives));
            }
        }
        CloseHandle(hMeta);
    }
}

static bool MatchNtTarget(const std::wstring& foundNtRaw,
                          const std::vector<std::wstring>& targetNtList,
                          bool isDir,
                          bool recursive) {
    std::wstring found = TrimTrailingSlashExceptRoot(StripExtendedPrefix(foundNtRaw));
    if (found.empty()) return false;

    for (const auto& tgt : targetNtList) {
        if (_wcsicmp(found.c_str(), tgt.c_str()) == 0) {
            return true;
        }
        if (isDir && recursive) {
            if (found.size() > tgt.size() && StartsWithInsensitive(found, tgt)) {
                if (tgt.back() == L'\\' || found[tgt.size()] == L'\\') {
                    return true;
                }
            }
        }
    }
    return false;
}

// ============================================================================
// Allocation-Free Reusable Worker Thread for NtQueryObject(ObjectNameInformation)
// ============================================================================

struct NameQueryWorker {
    static constexpr size_t kRawBufBytes = 8192;
    static constexpr size_t kMaxNameChars = 2048;

    PFN_NtQueryObject pNtQueryObject = nullptr;
    HANDLE hReqEvent = nullptr;
    HANDLE hDoneEvent = nullptr;
    HANDLE hThread = nullptr;

    // Written by caller before signaling hReqEvent; read by worker
    HANDLE targetHandle = nullptr;
    bool stopRequested = false;

    // Written exclusively by worker before signaling hDoneEvent (zero heap allocations!)
    alignas(16) BYTE rawBuf[kRawBufBytes]{};
    wchar_t outName[kMaxNameChars]{};
    bool ok = false;

    static DWORD WINAPI ThreadProc(LPVOID param) {
        auto* self = static_cast<NameQueryWorker*>(param);
        while (WaitForSingleObject(self->hReqEvent, INFINITE) == WAIT_OBJECT_0) {
            if (self->stopRequested) break;

            self->ok = false;
            self->outName[0] = L'\0';

            if (GetFileType(self->targetHandle) == FILE_TYPE_DISK) {
                ULONG retLen = 0;
                NTSTATUS st = self->pNtQueryObject(self->targetHandle, XMF_ObjectNameInformation,
                                                   self->rawBuf, static_cast<ULONG>(kRawBufBytes), &retLen);
                if (st == 0) {
                    auto* pus = reinterpret_cast<PUNICODE_STRING>(self->rawBuf);
                    if (pus->Buffer && pus->Length > 0) {
                        size_t chars = pus->Length / sizeof(wchar_t);
                        if (chars >= kMaxNameChars) chars = kMaxNameChars - 1;
                        wcsncpy_s(self->outName, kMaxNameChars, pus->Buffer, chars);
                        self->outName[chars] = L'\0';
                        self->ok = true;
                    }
                }
            }
            SetEvent(self->hDoneEvent);
        }
        return 0;
    }

    static NameQueryWorker* Create(PFN_NtQueryObject fn) {
        auto* w = new NameQueryWorker();
        w->pNtQueryObject = fn;
        w->hReqEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        w->hDoneEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (w->hReqEvent && w->hDoneEvent) {
            w->hThread = CreateThread(nullptr, 0, ThreadProc, w, 0, nullptr);
        }
        return w;
    }

    bool Query(HANDLE hDup, std::wstring& outStr, bool& outHung) {
        outHung = false;
        outStr.clear();
        if (!hThread) return false;

        targetHandle = hDup;
        stopRequested = false;
        ResetEvent(hDoneEvent);
        SetEvent(hReqEvent);

        if (WaitForSingleObject(hDoneEvent, 50) == WAIT_OBJECT_0) {
            if (ok) {
                outStr = outName;
                return true;
            }
            return false;
        }

        // Timed out (blocked synchronous pipe/driver IRP): cancel synchronous I/O cleanly
        CancelSynchronousIo(hThread);
        if (WaitForSingleObject(hDoneEvent, 25) == WAIT_OBJECT_0) {
            if (ok) {
                outStr = outName;
                return true;
            }
            return false;
        }

        outHung = true;
        return false;
    }

    static void Destroy(NameQueryWorker* w, bool isHung) {
        if (!w) return;
        if (isHung) {
            // Leave hung worker orphaned without TerminateThread (avoids loader lock / heap corruption)
            return;
        }
        w->stopRequested = true;
        if (w->hReqEvent) SetEvent(w->hReqEvent);
        if (w->hThread) {
            WaitForSingleObject(w->hThread, 500);
            CloseHandle(w->hThread);
        }
        if (w->hReqEvent) CloseHandle(w->hReqEvent);
        if (w->hDoneEvent) CloseHandle(w->hDoneEvent);
        delete w;
    }
};

// ============================================================================
// Process & Access Mask Metadata Helpers
// ============================================================================

static std::wstring FormatGrantedAccess(ULONG access) {
    std::vector<std::wstring> flags;
    if (access & FILE_WRITE_DATA) flags.push_back(L"Write");
    if (access & FILE_READ_DATA) flags.push_back(L"Read");
    if (access & FILE_APPEND_DATA) flags.push_back(L"Append");
    if (access & DELETE) flags.push_back(L"Delete");
    if (access & FILE_EXECUTE) flags.push_back(L"Exec");
    if (access & WRITE_DAC) flags.push_back(L"WriteDAC");
    if (access & WRITE_OWNER) flags.push_back(L"WriteOwner");
    if (flags.empty() && (access & SYNCHRONIZE)) flags.push_back(L"Sync");
    if (flags.empty()) flags.push_back(L"Query");
    return JoinVec(flags, L", ") + L" (" + FormatHex32(access) + L")";
}

static bool IsCriticalSystemProcess(const std::wstring& procName, DWORD pid) {
    if (pid <= 4) return true;
    static const wchar_t* kCrit[] = {
        L"System", L"Registry", L"smss.exe", L"csrss.exe", L"wininit.exe",
        L"services.exe", L"lsass.exe", L"winlogon.exe", L"dwm.exe", L"explorer.exe"
    };
    for (const auto* n : kCrit) {
        if (_wcsicmp(procName.c_str(), n) == 0) return true;
    }
    return false;
}

static void QueryPeVersionFields(const std::wstring& exePath, ProcessInfo& pi) {
    if (exePath.empty()) return;
    DWORD dummy = 0;
    DWORD verSize = GetFileVersionInfoSizeW(exePath.c_str(), &dummy);
    if (verSize == 0) return;
    std::vector<BYTE> verData(verSize);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, verSize, verData.data())) return;

    struct LANGANDCODEPAGE { WORD wLanguage; WORD wCodePage; };
    LANGANDCODEPAGE* lpTranslate = nullptr;
    UINT cbTranslate = 0;
    std::vector<std::wstring> prefixes;
    if (VerQueryValueW(verData.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&lpTranslate), &cbTranslate) && lpTranslate) {
        UINT count = cbTranslate / sizeof(LANGANDCODEPAGE);
        for (UINT i = 0; i < count; ++i) {
            wchar_t sub[64];
            swprintf_s(sub, L"\\StringFileInfo\\%04x%04x\\", lpTranslate[i].wLanguage, lpTranslate[i].wCodePage);
            prefixes.emplace_back(sub);
        }
    }
    prefixes.emplace_back(L"\\StringFileInfo\\040904b0\\");
    prefixes.emplace_back(L"\\StringFileInfo\\040904e4\\");

    auto queryField = [&](const wchar_t* field) -> std::wstring {
        for (const auto& pfx : prefixes) {
            std::wstring sub = pfx + field;
            LPWSTR val = nullptr;
            UINT len = 0;
            if (VerQueryValueW(verData.data(), sub.c_str(), reinterpret_cast<LPVOID*>(&val), &len) && val && len > 0) {
                std::wstring s = Trim(val);
                if (!s.empty()) return s;
            }
        }
        return {};
    };

    pi.fileDescription = queryField(L"FileDescription");
    pi.productName = queryField(L"ProductName");
    pi.companyName = queryField(L"CompanyName");
    pi.fileVersion = queryField(L"FileVersion");
}

static std::map<DWORD, std::vector<std::wstring>> BuildPidToServicesMap() {
    std::map<DWORD, std::vector<std::wstring>> out;
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE);
    if (!hScm) return out;

    DWORD bytesNeeded = 0;
    DWORD count = 0;
    DWORD resume = 0;
    EnumServicesStatusExW(hScm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE,
                          nullptr, 0, &bytesNeeded, &count, &resume, nullptr);
    if (bytesNeeded > 0) {
        std::vector<BYTE> buf(bytesNeeded);
        resume = 0;
        if (EnumServicesStatusExW(hScm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE,
                                  buf.data(), bytesNeeded, &bytesNeeded, &count, &resume, nullptr)) {
            auto* svcs = reinterpret_cast<ENUM_SERVICE_STATUS_PROCESSW*>(buf.data());
            for (DWORD i = 0; i < count; ++i) {
                DWORD pid = svcs[i].ServiceStatusProcess.dwProcessId;
                if (pid != 0) {
                    std::wstring label = svcs[i].lpServiceName ? svcs[i].lpServiceName : L"";
                    if (svcs[i].lpDisplayName && wcslen(svcs[i].lpDisplayName) > 0 &&
                        _wcsicmp(svcs[i].lpServiceName, svcs[i].lpDisplayName) != 0) {
                        label += L" (" + std::wstring(svcs[i].lpDisplayName) + L")";
                    }
                    out[pid].push_back(std::move(label));
                }
            }
        }
    }
    CloseServiceHandle(hScm);
    return out;
}

static std::map<DWORD, std::wstring> BuildPidToWindowTitleMap() {
    std::map<DWORD, std::wstring> out;
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;
        int len = GetWindowTextLengthW(hwnd);
        if (len <= 0) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0) return TRUE;
        auto* mapPtr = reinterpret_cast<std::map<DWORD, std::wstring>*>(lp);
        if (mapPtr->find(pid) == mapPtr->end()) {
            std::vector<wchar_t> buf(len + 1, L'\0');
            if (GetWindowTextW(hwnd, buf.data(), len + 1) > 0) {
                std::wstring title = Trim(buf.data());
                if (!title.empty()) {
                    (*mapPtr)[pid] = std::move(title);
                }
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&out));
    return out;
}

struct ToolhelpProcEntry {
    std::wstring exeName;
    DWORD parentPid = 0;
};

static std::map<DWORD, ToolhelpProcEntry> BuildProcessSnapshotMap() {
    std::map<DWORD, ToolhelpProcEntry> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{sizeof(pe)};
    if (Process32FirstW(snap, &pe)) {
        do {
            out[pe.th32ProcessID] = {pe.szExeFile, pe.th32ParentProcessID};
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return out;
}

static ProcessInfo CollectProcessInfo(DWORD pid,
                                        const std::map<DWORD, ToolhelpProcEntry>& snapMap,
                                        const std::map<DWORD, std::vector<std::wstring>>& svcMap,
                                        const std::map<DWORD, std::wstring>& winMap,
                                        PFN_NtQueryInformationProcess pNtQueryInformationProcess) {
    ProcessInfo pi;
    pi.pid = pid;

    auto itSnap = snapMap.find(pid);
    if (itSnap != snapMap.end()) {
        pi.name = itSnap->second.exeName;
        pi.parentPid = itSnap->second.parentPid;
        auto itPar = snapMap.find(pi.parentPid);
        if (itPar != snapMap.end()) {
            pi.parentName = itPar->second.exeName;
        }
    }

    if (pid == 0) pi.name = L"System Idle Process";
    else if (pid == 4 && pi.name.empty()) pi.name = L"System";

    auto itSvc = svcMap.find(pid);
    if (itSvc != svcMap.end()) pi.services = itSvc->second;

    auto itWin = winMap.find(pid);
    if (itWin != winMap.end()) pi.windowTitle = itWin->second;

    ProcessIdToSessionId(pid, &pi.sessionId);

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hProc) {
        hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    }
    if (!hProc) {
        pi.accessDenied = true;
    } else {
        std::vector<wchar_t> pathBuf(4096, L'\0');
        DWORD pathSz = static_cast<DWORD>(pathBuf.size());
        if (QueryFullProcessImageNameW(hProc, 0, pathBuf.data(), &pathSz)) {
            pi.exePath = std::wstring(pathBuf.data(), pathSz);
            if (pi.name.empty()) {
                pi.name = fs::path(pi.exePath).filename().wstring();
            }
        }

        // Command line via NtQueryInformationProcess(ProcessCommandLineInformation)
        if (pNtQueryInformationProcess) {
            ULONG cmdSize = 4096;
            std::vector<BYTE> cmdBuf(cmdSize);
            NTSTATUS st = pNtQueryInformationProcess(hProc, XMF_ProcessCommandLineInformation, cmdBuf.data(), cmdSize, &cmdSize);
            if (st == STATUS_INFO_LENGTH_MISMATCH && cmdSize > 0 && cmdSize < 1048576) {
                cmdBuf.resize(cmdSize);
                st = pNtQueryInformationProcess(hProc, XMF_ProcessCommandLineInformation, cmdBuf.data(), cmdSize, &cmdSize);
            }
            if (st == 0) {
                auto* pus = reinterpret_cast<PUNICODE_STRING>(cmdBuf.data());
                if (pus->Buffer && pus->Length > 0) {
                    pi.commandLine = std::wstring(pus->Buffer, pus->Length / sizeof(wchar_t));
                }
            }
        }

        // Start time
        FILETIME ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
        if (GetProcessTimes(hProc, &ftCreate, &ftExit, &ftKernel, &ftUser)) {
            FILETIME ftLocal{};
            SYSTEMTIME stLocal{};
            if (FileTimeToLocalFileTime(&ftCreate, &ftLocal) && FileTimeToSystemTime(&ftLocal, &stLocal)) {
                wchar_t tbuf[64];
                swprintf_s(tbuf, L"%04u-%02u-%02u %02u:%02u:%02u",
                           stLocal.wYear, stLocal.wMonth, stLocal.wDay,
                           stLocal.wHour, stLocal.wMinute, stLocal.wSecond);
                pi.startTime = tbuf;
            }
        }

        // Memory working set
        PROCESS_MEMORY_COUNTERS pmc{};
        if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
            pi.memoryMB = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
        }

        // User & Elevation from token
        HANDLE hTok = nullptr;
        if (OpenProcessToken(hProc, TOKEN_QUERY, &hTok)) {
            TOKEN_ELEVATION elev{};
            DWORD ret = 0;
            if (GetTokenInformation(hTok, TokenElevation, &elev, sizeof(elev), &ret)) {
                pi.isElevatedText = elev.TokenIsElevated ? L"Yes (Administrator)" : L"No (Standard)";
            }

            DWORD tuSize = 0;
            GetTokenInformation(hTok, TokenUser, nullptr, 0, &tuSize);
            if (tuSize > 0) {
                std::vector<BYTE> tuBuf(tuSize);
                if (GetTokenInformation(hTok, TokenUser, tuBuf.data(), tuSize, &tuSize)) {
                    auto* ptu = reinterpret_cast<TOKEN_USER*>(tuBuf.data());
                    WCHAR name[256] = {}, dom[256] = {};
                    DWORD nLen = 256, dLen = 256;
                    SID_NAME_USE use = SidTypeUnknown;
                    if (LookupAccountSidW(nullptr, ptu->User.Sid, name, &nLen, dom, &dLen, &use)) {
                        pi.userName = std::wstring(dom) + L"\\" + name;
                    }
                }
            }
            CloseHandle(hTok);
        }

        CloseHandle(hProc);
    }

    if (pi.name.empty()) pi.name = L"<unknown>";
    if (!pi.exePath.empty()) {
        QueryPeVersionFields(pi.exePath, pi);
    }
    pi.isSystemCritical = IsCriticalSystemProcess(pi.name, pi.pid);
    return pi;
}

// ============================================================================
// Multi-Engine Lock Detection Thread
// ============================================================================

static DWORD WINAPI ScanLocksThread(LPVOID lpParam) {
    auto* params = static_cast<ScanThreadParams*>(lpParam);
    HWND hwnd = params->hwnd;
    std::wstring targetInput = params->targetPath;
    bool recursive = params->recursive;
    delete params;

    ULONGLONG startTick = GetTickCount64();
    auto* result = new ScanResult();
    result->targetInput = targetInput;
    result->recursive = recursive;

    // Enable SeDebugPrivilege
    HANDLE hSelfToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hSelfToken)) {
        SetPrivilege(hSelfToken, SE_DEBUG_NAME, TRUE);
        CloseHandle(hSelfToken);
    }

    auto drives = BuildDriveMappings();
    std::vector<std::wstring> targetNtList;
    CollectCanonicalTargets(targetInput, drives, result->targetFull, targetNtList, result->isDirectory);
    if (!targetNtList.empty()) result->targetNt = targetNtList[0];

    DWORD selfPid = GetCurrentProcessId();
    HMODULE hNtDll = GetModuleHandleW(L"ntdll.dll");
    auto pNtQuerySystemInformation = reinterpret_cast<PFN_NtQuerySystemInformation>(
        GetProcAddress(hNtDll, "NtQuerySystemInformation"));
    auto pNtQueryObject = reinterpret_cast<PFN_NtQueryObject>(
        GetProcAddress(hNtDll, "NtQueryObject"));
    auto pNtQueryInformationProcess = reinterpret_cast<PFN_NtQueryInformationProcess>(
        GetProcAddress(hNtDll, "NtQueryInformationProcess"));

    auto snapMap = BuildProcessSnapshotMap();
    auto svcMap = BuildPidToServicesMap();
    auto winMap = BuildPidToWindowTitleMap();

    auto ensureProcessInfo = [&](DWORD pid) -> ProcessInfo& {
        auto it = result->processes.find(pid);
        if (it == result->processes.end()) {
            it = result->processes.emplace(
                pid,
                CollectProcessInfo(pid, snapMap, svcMap, winMap, pNtQueryInformationProcess)).first;
        }
        return it->second;
    };

    // Track (pid, lowerNtPath) to avoid duplicate mapped-file/RM entries when Engine 1 already found them
    std::set<std::pair<DWORD, std::wstring>> seenLocks;
    auto recordKey = [&](DWORD pid, const std::wstring& ntPath) {
        seenLocks.emplace(pid, ToLower(TrimTrailingSlashExceptRoot(StripExtendedPrefix(ntPath))));
    };
    auto hasKey = [&](DWORD pid, const std::wstring& ntPath) {
        return seenLocks.find({pid, ToLower(TrimTrailingSlashExceptRoot(StripExtendedPrefix(ntPath)))}) != seenLocks.end();
    };

    // ------------------------------------------------------------------------
    // Engine 1: NT Kernel Handle Table (SystemExtendedHandleInformation)
    // ------------------------------------------------------------------------
    if (pNtQuerySystemInformation && pNtQueryObject) {
        USHORT fileTypeIndex = 0;
        HANDLE hProbe = CreateFileW(L"\\\\.\\NUL", GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        ULONG bufSize = 0x100000; // start at 1 MB
        std::vector<BYTE> handleBuf(bufSize);
        NTSTATUS st = STATUS_INFO_LENGTH_MISMATCH;
        for (int attempt = 0; attempt < 16; ++attempt) {
            ULONG retLen = 0;
            st = pNtQuerySystemInformation(XMF_SystemExtendedHandleInformation, handleBuf.data(), bufSize, &retLen);
            if (st != STATUS_INFO_LENGTH_MISMATCH) break;
            bufSize = std::max(bufSize * 2, retLen + 0x20000);
            handleBuf.resize(bufSize);
        }

        if (st == 0) {
            auto* hi = reinterpret_cast<PXMF_SYSTEM_HANDLE_INFORMATION_EX>(handleBuf.data());
            if (hProbe != INVALID_HANDLE_VALUE) {
                for (ULONG_PTR i = 0; i < hi->NumberOfHandles; ++i) {
                    if (hi->Handles[i].UniqueProcessId == selfPid &&
                        reinterpret_cast<HANDLE>(hi->Handles[i].HandleValue) == hProbe) {
                        fileTypeIndex = hi->Handles[i].ObjectTypeIndex;
                        break;
                    }
                }
            }

            // Group file handles by PID so we OpenProcess once per process
            std::map<DWORD, std::vector<XMF_SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX>> byPid;
            ULONG_PTR candidateCount = 0;
            for (ULONG_PTR i = 0; i < hi->NumberOfHandles; ++i) {
                const auto& e = hi->Handles[i];
                if (e.UniqueProcessId == selfPid) continue;
                if (fileTypeIndex != 0 && e.ObjectTypeIndex != fileTypeIndex) continue;
                byPid[static_cast<DWORD>(e.UniqueProcessId)].push_back(e);
                ++candidateCount;
            }
            result->totalHandlesScanned = static_cast<DWORD>(candidateCount);

            NameQueryWorker* worker = NameQueryWorker::Create(pNtQueryObject);
            ULONG_PTR processed = 0;
            ULONGLONG lastUiTick = 0;

            for (const auto& [pid, entries] : byPid) {
                HANDLE hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, pid);
                if (!hProc) {
                    processed += entries.size();
                    continue;
                }

                for (const auto& e : entries) {
                    ++processed;
                    ULONGLONG now = GetTickCount64();
                    if (now - lastUiTick >= 35 && candidateCount > 0) {
                        lastUiTick = now;
                        int pct = static_cast<int>((processed * 80ULL) / candidateCount);
                        PostMessageW(hwnd, WM_SCAN_PROGRESS, static_cast<WPARAM>(pct), 0);
                    }

                    HANDLE hDup = nullptr;
                    if (!DuplicateHandle(hProc, reinterpret_cast<HANDLE>(e.HandleValue),
                                         GetCurrentProcess(), &hDup, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
                        continue;
                    }

                    std::wstring foundNt;
                    bool hung = false;
                    bool ok = worker->Query(hDup, foundNt, hung);
                    CloseHandle(hDup);

                    if (hung) {
                        NameQueryWorker::Destroy(worker, true);
                        worker = NameQueryWorker::Create(pNtQueryObject);
                        continue;
                    }

                    if (ok && MatchNtTarget(foundNt, targetNtList, result->isDirectory, recursive)) {
                        ensureProcessInfo(pid);
                        LockEntry le;
                        le.pid = pid;
                        le.handleValue = e.HandleValue;
                        le.grantedAccess = e.GrantedAccess;
                        le.accessText = FormatGrantedAccess(e.GrantedAccess);
                        le.lockType = L"File Handle";
                        le.ntPath = foundNt;
                        le.win32Path = NtPathToWin32Path(foundNt, drives);
                        le.canCloseHandle = true;
                        recordKey(pid, foundNt);
                        result->locks.push_back(std::move(le));
                    }
                }
                CloseHandle(hProc);
            }
            NameQueryWorker::Destroy(worker, false);
        } else {
            result->errorMsg = L"NtQuerySystemInformation failed (NTSTATUS " + FormatHex32(static_cast<ULONG>(st)) + L")";
        }
        if (hProbe != INVALID_HANDLE_VALUE) CloseHandle(hProbe);
    }

    PostMessageW(hwnd, WM_SCAN_PROGRESS, 85, 0);

    // ------------------------------------------------------------------------
    // Engine 2: Loaded Modules & Memory-Mapped Files (VirtualQueryEx + GetMappedFileNameW)
    // ------------------------------------------------------------------------
    for (const auto& [pid, snap] : snapMap) {
        if (pid == 0 || pid == 4 || pid == selfPid) continue;
        HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!hProc) continue;

        PVOID addr = nullptr;
        MEMORY_BASIC_INFORMATION mbi{};
        std::set<PVOID> visitedBases;
        WCHAR mappedBuf[2048] = {};

        while (VirtualQueryEx(hProc, addr, &mbi, sizeof(mbi)) == sizeof(mbi)) {
            if (mbi.State == MEM_COMMIT && (mbi.Type == MEM_IMAGE || mbi.Type == MEM_MAPPED)) {
                if (visitedBases.insert(mbi.AllocationBase).second) {
                    DWORD mLen = GetMappedFileNameW(hProc, mbi.AllocationBase, mappedBuf, 2048);
                    if (mLen > 0) {
                        std::wstring foundNt(mappedBuf, mLen);
                        if (MatchNtTarget(foundNt, targetNtList, result->isDirectory, recursive) && !hasKey(pid, foundNt)) {
                            ensureProcessInfo(pid);
                            LockEntry le;
                            le.pid = pid;
                            le.lockType = (mbi.Type == MEM_IMAGE) ? L"Loaded Module" : L"Mapped File";
                            le.accessText = (mbi.Type == MEM_IMAGE) ? L"MEM_IMAGE" : L"MEM_MAPPED";
                            le.ntPath = foundNt;
                            le.win32Path = NtPathToWin32Path(foundNt, drives);
                            le.canCloseHandle = false;
                            recordKey(pid, foundNt);
                            result->locks.push_back(std::move(le));
                        }
                    }
                }
            }
            ULONG_PTR next = reinterpret_cast<ULONG_PTR>(mbi.BaseAddress) + mbi.RegionSize;
            if (next <= reinterpret_cast<ULONG_PTR>(addr)) break;
            addr = reinterpret_cast<PVOID>(next);
        }
        CloseHandle(hProc);
    }

    PostMessageW(hwnd, WM_SCAN_PROGRESS, 95, 0);

    // ------------------------------------------------------------------------
    // Engine 3: Windows Restart Manager (Files only)
    // ------------------------------------------------------------------------
    if (!result->isDirectory && !result->targetFull.empty()) {
        DWORD session = 0;
        WCHAR rmKey[CCH_RM_SESSION_KEY + 1] = {};
        if (RmStartSession(&session, 0, rmKey) == ERROR_SUCCESS) {
            LPCWSTR resFiles[1] = {result->targetFull.c_str()};
            if (RmRegisterResources(session, 1, resFiles, 0, nullptr, 0, nullptr) == ERROR_SUCCESS) {
                UINT needed = 0, count = 0;
                DWORD rebootReason = RmRebootReasonNone;
                DWORD rmRes = RmGetList(session, &needed, &count, nullptr, &rebootReason);
                if (rmRes == ERROR_MORE_DATA && needed > 0) {
                    std::vector<RM_PROCESS_INFO> rmInfos(needed);
                    count = needed;
                    if (RmGetList(session, &needed, &count, rmInfos.data(), &rebootReason) == ERROR_SUCCESS) {
                        for (UINT i = 0; i < count; ++i) {
                            DWORD pid = rmInfos[i].Process.dwProcessId;
                            if (pid == selfPid) continue;
                            auto& pi = ensureProcessInfo(pid);
                            if (wcslen(rmInfos[i].strAppName) > 0) pi.rmAppName = rmInfos[i].strAppName;
                            if (wcslen(rmInfos[i].strServiceShortName) > 0) pi.rmServiceShortName = rmInfos[i].strServiceShortName;

                            if (!hasKey(pid, result->targetNt)) {
                                LockEntry le;
                                le.pid = pid;
                                le.lockType = L"Restart Manager";
                                le.accessText = L"Registered Lock";
                                le.ntPath = result->targetNt;
                                le.win32Path = result->targetFull;
                                le.canCloseHandle = false;
                                recordKey(pid, result->targetNt);
                                result->locks.push_back(std::move(le));
                            }
                        }
                    }
                }
            }
            RmEndSession(session);
        }
    }

    // Sort locks by Process Name -> PID -> HandleValue
    std::sort(result->locks.begin(), result->locks.end(), [&](const LockEntry& a, const LockEntry& b) {
        const auto& pa = result->processes[a.pid].name;
        const auto& pb = result->processes[b.pid].name;
        int cmp = _wcsicmp(pa.c_str(), pb.c_str());
        if (cmp != 0) return cmp < 0;
        if (a.pid != b.pid) return a.pid < b.pid;
        return a.handleValue < b.handleValue;
    });

    result->elapsedMs = GetTickCount64() - startTick;
    PostMessageW(hwnd, WM_SCAN_PROGRESS, 100, 0);
    PostMessageW(hwnd, WM_SCAN_COMPLETE, 0, reinterpret_cast<LPARAM>(result));
    return 0;
}

// ============================================================================
// UI Formatting & Actions
// ============================================================================

static std::wstring BuildProcessAndLockDetailsText(int index) {
    const auto& res = g_app.lastResult;
    if (index < 0 || index >= static_cast<int>(res.locks.size())) {
        std::wostringstream oss;
        if (!res.targetFull.empty()) {
            oss << L"Target Path : " << res.targetFull << L"\r\n";
            oss << L"NT Path     : " << (res.targetNt.empty() ? L"(unavailable)" : res.targetNt) << L"\r\n";
            oss << L"Target Type : " << (res.isDirectory ? L"Folder" : L"File")
                << (res.isDirectory ? (res.recursive ? L" (Recursive)" : L" (Direct only)") : L"") << L"\r\n";
            oss << L"Scan Stats  : " << res.totalHandlesScanned << L" file handles inspected in " << res.elapsedMs << L" ms\r\n";
            if (!res.errorMsg.empty()) {
                oss << L"Warning     : " << res.errorMsg << L"\r\n";
            }
            if (res.locks.empty() && !g_app.isScanning) {
                oss << L"\r\nNo locking handles, mapped files, or Restart Manager locks were found for this path.";
                if (!g_app.isAdmin) {
                    oss << L"\r\nNote: Running in Standard mode — elevated/system process locks require Administrator privileges.";
                }
            }
        } else {
            oss << L"Choose a file or folder above and click Scan to find all processes and file handles locking it.";
        }
        return oss.str();
    }

    const LockEntry& le = res.locks[index];
    auto itP = res.processes.find(le.pid);
    const ProcessInfo pi = (itP != res.processes.end()) ? itP->second : ProcessInfo{};

    int samePidCount = 0;
    for (const auto& item : res.locks) {
        if (item.pid == le.pid) ++samePidCount;
    }

    std::wostringstream oss;
    if (pi.isSystemCritical) {
        oss << L"[!] WARNING: '" << pi.name << L"' is a critical Windows system/shell process. "
            << L"Killing it may cause instability or require restarting Windows.\r\n\r\n";
    }
    if (pi.accessDenied && !g_app.isAdmin) {
        oss << L"[!] Limited process metadata (Standard mode). Relaunch elevated for full details.\r\n\r\n";
    }

    oss << L"Process Name : " << pi.name << L"   (PID: " << pi.pid << L")\r\n";
    if (!pi.rmAppName.empty()) {
        oss << L"Friendly App : " << pi.rmAppName << L"\r\n";
    }
    if (!pi.fileDescription.empty() || !pi.fileVersion.empty()) {
        oss << L"Description  : " << (pi.fileDescription.empty() ? L"(none)" : pi.fileDescription);
        if (!pi.fileVersion.empty()) oss << L"   v" << pi.fileVersion;
        oss << L"\r\n";
    }
    if (!pi.companyName.empty() || !pi.productName.empty()) {
        oss << L"Publisher    : " << (pi.companyName.empty() ? L"(unknown)" : pi.companyName);
        if (!pi.productName.empty()) oss << L"  |  Product: " << pi.productName;
        oss << L"\r\n";
    }
    oss << L"Executable   : " << (pi.exePath.empty() ? L"(unavailable)" : pi.exePath) << L"\r\n";
    oss << L"Command Line : " << (pi.commandLine.empty() ? L"(unavailable)" : pi.commandLine) << L"\r\n";
    oss << L"User / Token : " << (pi.userName.empty() ? L"(unavailable)" : pi.userName)
        << L"   |   Elevated: " << (pi.isElevatedText.empty() ? L"(unknown)" : pi.isElevatedText)
        << L"   |   Session: " << pi.sessionId << L"\r\n";
    oss << L"Parent Proc  : " << (pi.parentName.empty() ? L"(unknown)" : pi.parentName)
        << L" (PID: " << pi.parentPid << L")   |   Started: "
        << (pi.startTime.empty() ? L"(unknown)" : pi.startTime)
        << L"   |   Memory: " << std::fixed << std::setprecision(1) << pi.memoryMB << L" MB\r\n";
    if (!pi.windowTitle.empty()) {
        oss << L"Window Title : " << pi.windowTitle << L"\r\n";
    }
    if (!pi.services.empty()) {
        oss << L"Services     : " << JoinVec(pi.services, L", ") << L"\r\n";
    } else if (!pi.rmServiceShortName.empty()) {
        oss << L"Service      : " << pi.rmServiceShortName << L"\r\n";
    }

    oss << L"\r\n--- Lock / Handle Info ---\r\n";
    oss << L"Lock Type    : " << le.lockType << L"   (Process holds " << samePidCount << L" lock(s) on target)\r\n";
    oss << L"Handle Value : " << (le.canCloseHandle ? FormatHexPtr(le.handleValue) : L"(N/A — memory mapped / RM)") << L"\r\n";
    oss << L"Access Mask  : " << le.accessText << L"\r\n";
    oss << L"Locked Path  : " << le.win32Path << L"\r\n";
    oss << L"NT Object    : " << le.ntPath << L"\r\n";
    return oss.str();
}

static void UpdateActionButtonStates() {
    bool hasSelection = (g_app.selectedIndex >= 0 &&
                         g_app.selectedIndex < static_cast<int>(g_app.lastResult.locks.size()));
    bool canKill = !g_app.isScanning && hasSelection && g_app.lastResult.locks[g_app.selectedIndex].pid > 4;
    bool canCloseOne = !g_app.isScanning && hasSelection && g_app.lastResult.locks[g_app.selectedIndex].canCloseHandle;

    bool hasAnyClosable = false;
    for (const auto& l : g_app.lastResult.locks) {
        if (l.canCloseHandle) { hasAnyClosable = true; break; }
    }

    bool canOpenLoc = false;
    if (!g_app.isScanning && hasSelection) {
        DWORD pid = g_app.lastResult.locks[g_app.selectedIndex].pid;
        auto it = g_app.lastResult.processes.find(pid);
        canOpenLoc = (it != g_app.lastResult.processes.end() && !it->second.exePath.empty());
    }

    EnableWindow(g_app.hEditPath, !g_app.isScanning);
    EnableWindow(g_app.hBtnFile, !g_app.isScanning);
    EnableWindow(g_app.hBtnFolder, !g_app.isScanning);
    EnableWindow(g_app.hChkRecursive, !g_app.isScanning);
    EnableWindow(g_app.hBtnScan, !g_app.isScanning);

    EnableWindow(g_app.hBtnKill, canKill);
    EnableWindow(g_app.hBtnCloseHandle, canCloseOne);
    EnableWindow(g_app.hBtnCloseAll, !g_app.isScanning && hasAnyClosable);
    EnableWindow(g_app.hBtnOpenLoc, canOpenLoc);
    EnableWindow(g_app.hBtnCopyInfo, !g_app.isScanning);
    EnableWindow(g_app.hBtnRescan, !g_app.isScanning && GetWindowTextLengthW(g_app.hEditPath) > 0);
}

static void PopulateListView() {
    ListView_DeleteAllItems(g_app.hListLocks);
    const auto& locks = g_app.lastResult.locks;

    for (int i = 0; i < static_cast<int>(locks.size()); ++i) {
        const auto& le = locks[i];
        auto itP = g_app.lastResult.processes.find(le.pid);
        const ProcessInfo* pi = (itP != g_app.lastResult.processes.end()) ? &itP->second : nullptr;

        std::wstring procName = pi ? pi->name : L"<unknown>";
        std::wstring pidStr = std::to_wstring(le.pid);
        std::wstring handleStr = le.canCloseHandle ? FormatHexPtr(le.handleValue) : L"-";
        std::wstring descStr;
        if (pi) {
            if (!pi->windowTitle.empty()) descStr = pi->windowTitle;
            else if (!pi->fileDescription.empty()) descStr = pi->fileDescription;
            else if (!pi->services.empty()) descStr = JoinVec(pi->services, L", ");
            else if (!pi->exePath.empty()) descStr = pi->exePath;
        }

        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = i;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<LPWSTR>(procName.c_str());
        int idx = ListView_InsertItem(g_app.hListLocks, &lvi);
        if (idx >= 0) {
            ListView_SetItemText(g_app.hListLocks, idx, 1, const_cast<LPWSTR>(pidStr.c_str()));
            ListView_SetItemText(g_app.hListLocks, idx, 2, const_cast<LPWSTR>(le.lockType.c_str()));
            ListView_SetItemText(g_app.hListLocks, idx, 3, const_cast<LPWSTR>(handleStr.c_str()));
            ListView_SetItemText(g_app.hListLocks, idx, 4, const_cast<LPWSTR>(le.accessText.c_str()));
            ListView_SetItemText(g_app.hListLocks, idx, 5, const_cast<LPWSTR>(descStr.c_str()));
            ListView_SetItemText(g_app.hListLocks, idx, 6, const_cast<LPWSTR>(le.win32Path.c_str()));
        }
    }

    if (!locks.empty()) {
        g_app.selectedIndex = 0;
        ListView_SetItemState(g_app.hListLocks, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    } else {
        g_app.selectedIndex = -1;
    }

    std::wstring details = BuildProcessAndLockDetailsText(g_app.selectedIndex);
    SetWindowTextW(g_app.hEditDetails, details.c_str());
    UpdateActionButtonStates();
}

static void StartScan(const std::wstring& targetPath) {
    if (g_app.isScanning) return;
    std::wstring clean = Trim(targetPath);
    if (clean.empty()) {
        ShowDarkNotice(g_app.hwndMain, L"Target Path Required",
                       L"Select a file or folder first",
                       L"Enter or browse to a valid file or folder path before scanning for locks.");
        return;
    }

    g_app.isScanning = true;
    g_app.selectedIndex = -1;
    g_app.statusText = L"Scanning...";
    g_app.summaryText = L"Enumerating kernel file handles, mapped modules, and Restart Manager locks...";
    ListView_DeleteAllItems(g_app.hListLocks);
    SetWindowTextW(g_app.hEditDetails, L"Scanning system handles and processes...");
    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
    UpdateActionButtonStates();
    InvalidateRect(g_app.hwndMain, nullptr, FALSE);

    auto* params = new ScanThreadParams{g_app.hwndMain, clean, g_app.recursiveChecked};
    HANDLE hThread = CreateThread(nullptr, 0, ScanLocksThread, params, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete params;
        g_app.isScanning = false;
        g_app.statusText = L"Error";
        UpdateActionButtonStates();
    }
}

static void ExecuteKillSelectedProcess() {
    if (g_app.selectedIndex < 0 || g_app.selectedIndex >= static_cast<int>(g_app.lastResult.locks.size())) return;
    const auto& le = g_app.lastResult.locks[g_app.selectedIndex];
    const auto& pi = g_app.lastResult.processes[le.pid];

    int handleCount = 0;
    for (const auto& item : g_app.lastResult.locks) {
        if (item.pid == le.pid) ++handleCount;
    }

    std::wostringstream msg;
    if (pi.isSystemCritical) {
        msg << L"[!] CRITICAL SYSTEM PROCESS WARNING [!]\r\n"
            << L"Terminating '" << pi.name << L"' may crash Windows, close your desktop shell, or lose unsaved work.\r\n\r\n";
    }
    msg << L"Process Name : " << pi.name << L"\r\n"
        << L"PID          : " << pi.pid << L"\r\n"
        << L"Locks Held   : " << handleCount << L" lock(s) on target\r\n"
        << L"Executable   : " << (pi.exePath.empty() ? L"(unavailable)" : pi.exePath) << L"\r\n"
        << L"Description  : " << (pi.fileDescription.empty() ? L"(none)" : pi.fileDescription) << L"\r\n"
        << L"Publisher    : " << (pi.companyName.empty() ? L"(unknown)" : pi.companyName) << L"\r\n"
        << L"Command Line : " << (pi.commandLine.empty() ? L"(unavailable)" : pi.commandLine.substr(0, 260)) << L"\r\n\r\n"
        << L"Are you sure you want to forcefully terminate this process?";

    int choice = ShowDarkModalDialog(
        g_app.hwndMain,
        L"Confirm Kill Process",
        L"Terminate locking process '" + pi.name + L"' (PID " + std::to_wstring(pi.pid) + L")?",
        msg.str(),
        {{L"Cancel", IDCANCEL, 0}, {L"Kill Process", IDYES, 2}},
        IDCANCEL,
        true);

    if (choice != IDYES) return;

    HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pi.pid);
    if (!hProc) {
        DWORD err = GetLastError();
        ShowDarkNotice(g_app.hwndMain, L"Kill Process Failed",
                       L"Could not open process for termination",
                       L"Process: " + pi.name + L" (PID " + std::to_wstring(pi.pid) + L")\r\n"
                       L"Win32 Error: " + std::to_wstring(err) +
                       (g_app.isAdmin ? L"\r\n\r\nThe process may be protected (PPL / anti-malware / kernel)."
                                      : L"\r\n\r\nTry relaunching UnlockFiles as Administrator."));
        return;
    }

    BOOL ok = TerminateProcess(hProc, 1);
    DWORD err = GetLastError();
    if (ok) {
        WaitForSingleObject(hProc, 3000);
    }
    CloseHandle(hProc);

    if (!ok) {
        ShowDarkNotice(g_app.hwndMain, L"Kill Process Failed",
                       L"TerminateProcess failed",
                       L"Process: " + pi.name + L" (PID " + std::to_wstring(pi.pid) + L")\r\nWin32 Error: " + std::to_wstring(err));
        return;
    }

    Sleep(200);
    StartScan(g_app.lastResult.targetInput);
}

static void ExecuteCloseSelectedHandle() {
    if (g_app.selectedIndex < 0 || g_app.selectedIndex >= static_cast<int>(g_app.lastResult.locks.size())) return;
    const auto& le = g_app.lastResult.locks[g_app.selectedIndex];
    if (!le.canCloseHandle) return;

    HANDLE hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, le.pid);
    if (!hProc) {
        DWORD err = GetLastError();
        ShowDarkNotice(g_app.hwndMain, L"Close Handle Failed",
                       L"Could not open target process for handle duplication",
                       L"PID: " + std::to_wstring(le.pid) + L"\r\nWin32 Error: " + std::to_wstring(err));
        return;
    }

    BOOL ok = DuplicateHandle(hProc, reinterpret_cast<HANDLE>(le.handleValue),
                              nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
    DWORD err = GetLastError();
    CloseHandle(hProc);

    if (!ok) {
        ShowDarkNotice(g_app.hwndMain, L"Close Handle Failed",
                       L"Failed to close remote file handle",
                       L"Handle: " + FormatHexPtr(le.handleValue) + L" in PID " + std::to_wstring(le.pid) +
                       L"\r\nWin32 Error: " + std::to_wstring(err));
        return;
    }

    Sleep(100);
    StartScan(g_app.lastResult.targetInput);
}

static void ExecuteCloseAllHandles() {
    int closed = 0;
    int failed = 0;
    std::map<DWORD, HANDLE> procCache;

    for (const auto& le : g_app.lastResult.locks) {
        if (!le.canCloseHandle) continue;
        HANDLE hProc = nullptr;
        auto it = procCache.find(le.pid);
        if (it == procCache.end()) {
            hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, le.pid);
            procCache[le.pid] = hProc;
        } else {
            hProc = it->second;
        }
        if (!hProc) {
            ++failed;
            continue;
        }
        if (DuplicateHandle(hProc, reinterpret_cast<HANDLE>(le.handleValue),
                            nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE)) {
            ++closed;
        } else {
            ++failed;
        }
    }
    for (auto& [pid, h] : procCache) {
        if (h) CloseHandle(h);
    }

    if (failed > 0 && closed == 0) {
        ShowDarkNotice(g_app.hwndMain, L"Close All Handles",
                       L"Could not close handles",
                       L"All " + std::to_wstring(failed) + L" handle close attempt(s) failed. You may need to Kill Process or run as Administrator.");
    }
    Sleep(150);
    StartScan(g_app.lastResult.targetInput);
}

static void ExecuteOpenProcessLocation() {
    if (g_app.selectedIndex < 0 || g_app.selectedIndex >= static_cast<int>(g_app.lastResult.locks.size())) return;
    DWORD pid = g_app.lastResult.locks[g_app.selectedIndex].pid;
    auto it = g_app.lastResult.processes.find(pid);
    if (it == g_app.lastResult.processes.end() || it->second.exePath.empty()) return;

    std::wstring args = L"/select,\"" + it->second.exePath + L"\"";
    AllowSetForegroundWindow(ASFW_ANY);
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

static void ExecuteCopyDetails() {
    std::wostringstream oss;
    oss << L"=== xMenuForge File Lock Report ===\r\n"
        << L"Target: " << g_app.lastResult.targetFull << L"\r\n"
        << L"Locks : " << g_app.lastResult.locks.size() << L" across " << g_app.lastResult.processes.size() << L" process(es)\r\n\r\n";

    if (g_app.selectedIndex >= 0 && g_app.selectedIndex < static_cast<int>(g_app.lastResult.locks.size())) {
        oss << BuildProcessAndLockDetailsText(g_app.selectedIndex) << L"\r\n";
    } else {
        for (int i = 0; i < static_cast<int>(g_app.lastResult.locks.size()); ++i) {
            oss << L"--- Lock #" << (i + 1) << L" ---\r\n"
                << BuildProcessAndLockDetailsText(i) << L"\r\n";
        }
    }
    CopyToClipboard(g_app.hwndMain, oss.str());
}

// ============================================================================
// File / Folder Picker
// ============================================================================

static HRESULT PickFileOrFolder(HWND hwnd, bool folderOnly, std::wstring& outPath) {
    IFileOpenDialog* pFileOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));
    if (SUCCEEDED(hr)) {
        FILEOPENDIALOGOPTIONS options = 0;
        if (SUCCEEDED(pFileOpen->GetOptions(&options))) {
            if (folderOnly) {
                pFileOpen->SetOptions(options | FOS_PICKFOLDERS | FOS_NODEREFERENCELINKS);
            } else {
                pFileOpen->SetOptions(options | FOS_NOVALIDATE | FOS_NODEREFERENCELINKS);
            }
        }
        hr = pFileOpen->Show(hwnd);
        if (SUCCEEDED(hr)) {
            IShellItem* pItem = nullptr;
            hr = pFileOpen->GetResult(&pItem);
            if (SUCCEEDED(hr)) {
                PWSTR pszFilePath = nullptr;
                hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
                if (SUCCEEDED(hr)) {
                    outPath = pszFilePath;
                    CoTaskMemFree(pszFilePath);
                }
                pItem->Release();
            }
        }
        pFileOpen->Release();
    }
    return hr;
}

// ============================================================================
// Subclasses for Hover Tracking & Dark SysHeader32 Custom Draw
// ============================================================================

static LRESULT CALLBACK ButtonHoverSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE) {
        if (!GetPropW(hwnd, L"xmf_hover")) {
            SetPropW(hwnd, L"xmf_hover", reinterpret_cast<HANDLE>(1));
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE) {
        RemovePropW(hwnd, L"xmf_hover");
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK ListViewSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_NOTIFY) {
        auto* nm = reinterpret_cast<LPNMHDR>(lp);
        if (nm && nm->hwndFrom == g_app.hHeader && nm->code == NM_CUSTOMDRAW) {
            auto* cd = reinterpret_cast<LPNMCUSTOMDRAW>(lp);
            switch (cd->dwDrawStage) {
            case CDDS_PREPAINT:
                return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT: {
                HBRUSH hBr = CreateSolidBrush(COL_BG_DRAWER);
                FillRect(cd->hdc, &cd->rc, hBr);
                DeleteObject(hBr);

                HPEN hPen = CreatePen(PS_SOLID, 1, COL_BORDER);
                HGDIOBJ op = SelectObject(cd->hdc, hPen);
                MoveToEx(cd->hdc, cd->rc.right - 1, cd->rc.top + 3, nullptr);
                LineTo(cd->hdc, cd->rc.right - 1, cd->rc.bottom - 3);
                MoveToEx(cd->hdc, cd->rc.left, cd->rc.bottom - 1, nullptr);
                LineTo(cd->hdc, cd->rc.right, cd->rc.bottom - 1);
                SelectObject(cd->hdc, op);
                DeleteObject(hPen);

                WCHAR text[128] = {};
                HDITEMW hdi{};
                hdi.mask = HDI_TEXT;
                hdi.pszText = text;
                hdi.cchTextMax = 128;
                Header_GetItem(g_app.hHeader, static_cast<int>(cd->dwItemSpec), &hdi);

                RECT tr = cd->rc;
                tr.left += 8;
                tr.right -= 4;
                SetTextColor(cd->hdc, COL_ORANGE_BRIGHT);
                SetBkMode(cd->hdc, TRANSPARENT);
                HGDIOBJ of = SelectObject(cd->hdc, g_app.hFontUiBold);
                DrawTextW(cd->hdc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                SelectObject(cd->hdc, of);
                return CDRF_SKIPDEFAULT;
            }
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// ============================================================================
// Layout & Painting
// ============================================================================

static void LayoutControls(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    UINT dpi = GetDpiForWindow(hwnd);

    int pad = ScaleDpi(dpi, 16);
    int headerH = ScaleDpi(dpi, 54);
    int footerH = ScaleDpi(dpi, 54);
    int innerW = std::max(200, w - pad * 2);

    // Top input bar (under header)
    int row1Y = headerH + ScaleDpi(dpi, 12);
    int editH = ScaleDpi(dpi, 28);
    int btnBrowseW = ScaleDpi(dpi, 78);
    int btnScanW = ScaleDpi(dpi, 96);
    int gap = ScaleDpi(dpi, 8);
    int rightBtnsW = btnBrowseW * 2 + btnScanW + gap * 3;
    int editW = std::max(160, innerW - rightBtnsW);

    MoveWindow(g_app.hEditPath, pad + 1, row1Y + 4, editW - 2, editH - 8, TRUE);
    int bx = pad + editW + gap;
    MoveWindow(g_app.hBtnFile, bx, row1Y, btnBrowseW, editH, TRUE);
    bx += btnBrowseW + gap;
    MoveWindow(g_app.hBtnFolder, bx, row1Y, btnBrowseW, editH, TRUE);
    bx += btnBrowseW + gap;
    MoveWindow(g_app.hBtnScan, bx, row1Y, btnScanW, editH, TRUE);

    int row2Y = row1Y + editH + ScaleDpi(dpi, 8);
    int chkW = ScaleDpi(dpi, 210);
    int chkH = ScaleDpi(dpi, 22);
    MoveWindow(g_app.hChkRecursive, pad, row2Y, chkW, chkH, TRUE);

    int progX = pad + chkW + ScaleDpi(dpi, 12);
    int progW = std::max(80, w - pad - progX);
    int progH = ScaleDpi(dpi, 8);
    MoveWindow(g_app.hProgress, progX, row2Y + (chkH - progH) / 2, progW, progH, TRUE);

    // Middle split: ListView + Details box
    int bodyTop = row2Y + chkH + ScaleDpi(dpi, 12);
    int bodyBottom = h - footerH - ScaleDpi(dpi, 12);
    int availH = std::max(160, bodyBottom - bodyTop);
    int detailsLabelH = ScaleDpi(dpi, 20);
    int detailsH = std::clamp(availH * 42 / 100, ScaleDpi(dpi, 150), ScaleDpi(dpi, 250));
    int listH = std::max(ScaleDpi(dpi, 110), availH - detailsH - detailsLabelH - ScaleDpi(dpi, 10));

    MoveWindow(g_app.hListLocks, pad + 1, bodyTop + 1, innerW - 2, listH - 2, TRUE);

    int detailsTop = bodyTop + listH + ScaleDpi(dpi, 10) + detailsLabelH;
    int actualDetailsH = std::max(60, bodyBottom - detailsTop);
    MoveWindow(g_app.hEditDetails, pad + 1, detailsTop + 1, innerW - 2, actualDetailsH - 2, TRUE);

    // Footer buttons
    int footBtnH = ScaleDpi(dpi, 32);
    int footY = h - footerH + (footerH - footBtnH) / 2;
    int fx = pad;
    int wKill = ScaleDpi(dpi, 112);
    int wCloseOne = ScaleDpi(dpi, 114);
    int wCloseAll = ScaleDpi(dpi, 134);
    int wLoc = ScaleDpi(dpi, 122);
    int wCopy = ScaleDpi(dpi, 106);
    int wRescan = ScaleDpi(dpi, 84);

    MoveWindow(g_app.hBtnKill, fx, footY, wKill, footBtnH, TRUE);
    fx += wKill + gap;
    MoveWindow(g_app.hBtnCloseHandle, fx, footY, wCloseOne, footBtnH, TRUE);
    fx += wCloseOne + gap;
    MoveWindow(g_app.hBtnCloseAll, fx, footY, wCloseAll, footBtnH, TRUE);
    fx += wCloseAll + gap;
    MoveWindow(g_app.hBtnOpenLoc, fx, footY, wLoc, footBtnH, TRUE);

    // Right-align Copy Details & Rescan
    int rx = w - pad - wRescan;
    MoveWindow(g_app.hBtnRescan, rx, footY, wRescan, footBtnH, TRUE);
    rx -= (wCopy + gap);
    if (rx >= fx + gap) {
        MoveWindow(g_app.hBtnCopyInfo, rx, footY, wCopy, footBtnH, TRUE);
    } else {
        MoveWindow(g_app.hBtnCopyInfo, fx + gap, footY, wCopy, footBtnH, TRUE);
    }
}

static void DrawBorderAroundChild(HDC hdc, HWND parent, HWND child, COLORREF color) {
    if (!child) return;
    RECT r{};
    GetWindowRect(child, &r);
    MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<LPPOINT>(&r), 2);
    InflateRect(&r, 1, 1);
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, r.left, r.top, r.right, r.bottom);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(pen);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_app.hwndMain = hwnd;
        ApplyDarkThemeToWindow(hwnd);
        ApplyAppIcons(hwnd, g_app.hInst);

        UINT dpi = GetDpiForWindow(hwnd);
        g_app.hBrApp = CreateSolidBrush(COL_BG_APP);
        g_app.hBrCard = CreateSolidBrush(COL_BG_CARD);
        g_app.hBrDrawer = CreateSolidBrush(COL_BG_DRAWER);

        g_app.hFontTitle = CreateFontW(-MulDiv(13, dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_app.hFontSub = CreateFontW(-MulDiv(8, dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                     DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_app.hFontUi = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_app.hFontUiBold = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_app.hFontMono = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                      FIXED_PITCH | FF_MODERN, L"Consolas");

        g_app.hEditPath = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                        0, 0, 100, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDIT_PATH)), g_app.hInst, nullptr);
        SendMessageW(g_app.hEditPath, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUi), TRUE);
        SetWindowTheme(g_app.hEditPath, L"DarkMode_Explorer", nullptr);

        auto makeBtn = [&](int id, const wchar_t* text) {
            HWND b = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                   0, 0, 80, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUiBold), TRUE);
            SetWindowSubclass(b, ButtonHoverSubclass, 1, 0);
            return b;
        };

        g_app.hBtnFile = makeBtn(ID_BTN_BROWSE_FILE, L"File...");
        g_app.hBtnFolder = makeBtn(ID_BTN_BROWSE_FOLDER, L"Folder...");
        g_app.hBtnScan = makeBtn(ID_BTN_SCAN, L"Scan");
        g_app.hChkRecursive = makeBtn(ID_CHK_RECURSIVE, L"Recursive (for folders)");

        g_app.hProgress = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE,
                                          0, 0, 100, 8, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PROGRESS)), g_app.hInst, nullptr);
        SetWindowTheme(g_app.hProgress, L"", L"");
        SendMessageW(g_app.hProgress, PBM_SETRANGE32, 0, 100);
        SendMessageW(g_app.hProgress, PBM_SETBARCOLOR, 0, COL_ORANGE);
        SendMessageW(g_app.hProgress, PBM_SETBKCOLOR, 0, COL_BG_CARD);

        g_app.hListLocks = CreateWindowW(WC_LISTVIEWW, L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                         0, 0, 400, 200, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LIST_LOCKS)), g_app.hInst, nullptr);
        ListView_SetExtendedListViewStyle(g_app.hListLocks, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        ListView_SetBkColor(g_app.hListLocks, COL_BG_CARD);
        ListView_SetTextBkColor(g_app.hListLocks, COL_BG_CARD);
        ListView_SetTextColor(g_app.hListLocks, COL_TEXT_PRIMARY);
        SetWindowTheme(g_app.hListLocks, L"DarkMode_Explorer", nullptr);
        SendMessageW(g_app.hListLocks, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUi), TRUE);
        g_app.hHeader = ListView_GetHeader(g_app.hListLocks);
        SetWindowSubclass(g_app.hListLocks, ListViewSubclass, 1, 0);

        auto addCol = [&](int idx, const wchar_t* title, int dipW) {
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            col.pszText = const_cast<LPWSTR>(title);
            col.cx = ScaleDpi(dpi, dipW);
            col.iSubItem = idx;
            ListView_InsertColumn(g_app.hListLocks, idx, &col);
        };
        addCol(0, L"Process", 145);
        addCol(1, L"PID", 68);
        addCol(2, L"Lock Type", 104);
        addCol(3, L"Handle", 76);
        addCol(4, L"Access", 145);
        addCol(5, L"Description / Window", 170);
        addCol(6, L"Locked Path", 220);

        g_app.hEditDetails = CreateWindowW(L"EDIT", L"",
                                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                           0, 0, 400, 150, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDIT_DETAILS)), g_app.hInst, nullptr);
        SendMessageW(g_app.hEditDetails, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontMono), TRUE);
        SetWindowTheme(g_app.hEditDetails, L"DarkMode_Explorer", nullptr);

        g_app.hBtnKill = makeBtn(ID_BTN_KILL_PROC, L"Kill Process");
        g_app.hBtnCloseHandle = makeBtn(ID_BTN_CLOSE_HANDLE, L"Close Handle");
        g_app.hBtnCloseAll = makeBtn(ID_BTN_CLOSE_ALL, L"Close All Handles");
        g_app.hBtnOpenLoc = makeBtn(ID_BTN_OPEN_LOC, L"Open Location");
        g_app.hBtnCopyInfo = makeBtn(ID_BTN_COPY_INFO, L"Copy Details");
        g_app.hBtnRescan = makeBtn(ID_BTN_RESCAN, L"Rescan");

        LayoutControls(hwnd);
        UpdateActionButtonStates();

        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        LPCWSTR initPath = static_cast<LPCWSTR>(cs->lpCreateParams);
        if (initPath && wcslen(initPath) > 0) {
            SetWindowTextW(g_app.hEditPath, initPath);
            DWORD attrs = GetFileAttributesW(initPath);
            g_app.recursiveChecked = (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0);
            InvalidateRect(g_app.hChkRecursive, nullptr, FALSE);
            PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_SCAN, BN_CLICKED), 0);
        } else {
            SetWindowTextW(g_app.hEditDetails, BuildProcessAndLockDetailsText(-1).c_str());
        }
        return 0;
    }

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<LPMINMAXINFO>(lp);
        UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96;
        mmi->ptMinTrackSize.x = ScaleDpi(dpi, 760);
        mmi->ptMinTrackSize.y = ScaleDpi(dpi, 500);
        return 0;
    }

    case WM_SIZE: {
        LayoutControls(hwnd);
        if (wp == SIZE_RESTORED && !IsIconic(hwnd) && !IsZoomed(hwnd)) {
            GetWindowRect(hwnd, &g_app.lastNormalRect);
            g_app.hasValidNormalRect = true;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOVE: {
        if (!IsIconic(hwnd) && !IsZoomed(hwnd)) {
            GetWindowRect(hwnd, &g_app.lastNormalRect);
            g_app.hasValidNormalRect = true;
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

        UINT dpi = GetDpiForWindow(hwnd);
        int pad = ScaleDpi(dpi, 16);
        int headerH = ScaleDpi(dpi, 54);
        int footerH = ScaleDpi(dpi, 54);

        // Background
        FillRect(memDC, &rc, g_app.hBrApp);

        // Header strip
        RECT rcHead{0, 0, rc.right, headerH};
        FillRect(memDC, &rcHead, g_app.hBrDrawer);

        // Footer strip
        RECT rcFoot{0, rc.bottom - footerH, rc.right, rc.bottom};
        FillRect(memDC, &rcFoot, g_app.hBrDrawer);

        // Dividers
        HPEN penBorder = CreatePen(PS_SOLID, 1, COL_BORDER);
        HGDIOBJ oldPen = SelectObject(memDC, penBorder);
        MoveToEx(memDC, 0, headerH - 1, nullptr);
        LineTo(memDC, rc.right, headerH - 1);
        MoveToEx(memDC, 0, rcFoot.top, nullptr);
        LineTo(memDC, rc.right, rcFoot.top);
        SelectObject(memDC, oldPen);
        DeleteObject(penBorder);

        // Header title & status pills
        SetBkMode(memDC, TRANSPARENT);
        HGDIOBJ oldFont = SelectObject(memDC, g_app.hFontTitle);
        SetTextColor(memDC, COL_TEXT_PRIMARY);
        RECT rcTitle{pad, ScaleDpi(dpi, 7), rc.right - ScaleDpi(dpi, 320), ScaleDpi(dpi, 31)};
        DrawTextW(memDC, L"File Lock Inspector & Unlocker", -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(memDC, g_app.hFontUi);
        SetTextColor(memDC, COL_TEXT_MUTED);
        RECT rcSub{pad, ScaleDpi(dpi, 31), rc.right - ScaleDpi(dpi, 320), headerH - ScaleDpi(dpi, 4)};
        DrawTextW(memDC, g_app.summaryText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Right-side pills: Mode badge + Lock status badge
        auto drawPill = [&](int rightX, const std::wstring& txt, COLORREF bg, COLORREF border, COLORREF fg) -> int {
            SelectObject(memDC, g_app.hFontUiBold);
            SIZE sz{};
            GetTextExtentPoint32W(memDC, txt.c_str(), static_cast<int>(txt.size()), &sz);
            int pw = sz.cx + ScaleDpi(dpi, 20);
            int ph = ScaleDpi(dpi, 24);
            int py = (headerH - ph) / 2;
            RECT pr{rightX - pw, py, rightX, py + ph};

            HBRUSH br = CreateSolidBrush(bg);
            HPEN pn = CreatePen(PS_SOLID, 1, border);
            HGDIOBJ ob = SelectObject(memDC, br);
            HGDIOBJ op = SelectObject(memDC, pn);
            RoundRect(memDC, pr.left, pr.top, pr.right, pr.bottom, ph, ph);
            SelectObject(memDC, op);
            SelectObject(memDC, ob);
            DeleteObject(pn);
            DeleteObject(br);

            SetTextColor(memDC, fg);
            DrawTextW(memDC, txt.c_str(), -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return pr.left - ScaleDpi(dpi, 8);
        };

        int nextRight = rc.right - pad;
        if (g_app.isAdmin) {
            nextRight = drawPill(nextRight, L"Elevated", COL_SUCCESS_BG, COL_SUCCESS, COL_SUCCESS);
        } else {
            nextRight = drawPill(nextRight, L"Standard Mode", COL_DANGER_BG, COL_DANGER_BORDER, COL_DANGER_TEXT);
        }

        if (g_app.isScanning) {
            drawPill(nextRight, L"Scanning...", COL_ORANGE_TINT, COL_ORANGE, COL_ORANGE_BRIGHT);
        } else if (!g_app.lastResult.locks.empty()) {
            drawPill(nextRight, g_app.statusText, COL_ORANGE_TINT, COL_ORANGE, COL_ORANGE_BRIGHT);
        } else {
            drawPill(nextRight, g_app.statusText, COL_BG_CARD, COL_BORDER, COL_TEXT_MUTED);
        }

        // Section label above details box
        if (g_app.hEditDetails) {
            RECT dr{};
            GetWindowRect(g_app.hEditDetails, &dr);
            MapWindowPoints(HWND_DESKTOP, hwnd, reinterpret_cast<LPPOINT>(&dr), 2);
            RECT lblRect{pad, dr.top - ScaleDpi(dpi, 20), rc.right - pad, dr.top - ScaleDpi(dpi, 3)};
            SelectObject(memDC, g_app.hFontSub);
            SetTextColor(memDC, COL_ORANGE);
            DrawTextW(memDC, L"LOCKING PROCESS & HANDLE DETAILS", -1, &lblRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }

        // Fill dark well around hEditPath and draw 1px borders
        if (g_app.hEditPath) {
            RECT pr{};
            GetWindowRect(g_app.hEditPath, &pr);
            MapWindowPoints(HWND_DESKTOP, hwnd, reinterpret_cast<LPPOINT>(&pr), 2);
            RECT well{pr.left - 1, pr.top - 4, pr.right + 1, pr.bottom + 4};
            FillRect(memDC, &well, g_app.hBrCard);
            bool pathFocused = (GetFocus() == g_app.hEditPath);
            HPEN pen = CreatePen(PS_SOLID, 1, pathFocused ? COL_ORANGE : COL_BORDER);
            HGDIOBJ op = SelectObject(memDC, pen);
            HGDIOBJ ob = SelectObject(memDC, GetStockObject(NULL_BRUSH));
            Rectangle(memDC, well.left, well.top, well.right, well.bottom);
            SelectObject(memDC, ob);
            SelectObject(memDC, op);
            DeleteObject(pen);
        }

        DrawBorderAroundChild(memDC, hwnd, g_app.hListLocks, COL_BORDER);
        DrawBorderAroundChild(memDC, hwnd, g_app.hEditDetails, COL_BORDER);

        SelectObject(memDC, oldFont);

        BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, COL_TEXT_PRIMARY);
        SetBkColor(hdc, COL_BG_CARD);
        return reinterpret_cast<LRESULT>(g_app.hBrCard);
    }

    case WM_DRAWITEM: {
        auto* dis = reinterpret_cast<LPDRAWITEMSTRUCT>(lp);
        UINT dpi = GetDpiForWindow(hwnd);
        if (dis->CtlID == ID_CHK_RECURSIVE) {
            FillRect(dis->hDC, &dis->rcItem, g_app.hBrApp);
            bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            bool hovered = GetPropW(dis->hwndItem, L"xmf_hover") != nullptr;

            int boxSz = ScaleDpi(dpi, 16);
            int by = (dis->rcItem.bottom - dis->rcItem.top - boxSz) / 2;
            RECT box{dis->rcItem.left, by, dis->rcItem.left + boxSz, by + boxSz};

            COLORREF boxBg = g_app.recursiveChecked ? COL_ORANGE : COL_BG_CARD;
            COLORREF boxBorder = g_app.recursiveChecked ? COL_ORANGE_BRIGHT : (hovered ? COL_BORDER_HOV : COL_BORDER);
            if (disabled) {
                boxBg = COL_BG_CARD;
                boxBorder = COL_BORDER;
            }
            HBRUSH br = CreateSolidBrush(boxBg);
            FillRect(dis->hDC, &box, br);
            DeleteObject(br);

            HPEN pen = CreatePen(PS_SOLID, 1, boxBorder);
            HGDIOBJ op = SelectObject(dis->hDC, pen);
            HGDIOBJ ob = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
            Rectangle(dis->hDC, box.left, box.top, box.right, box.bottom);
            SelectObject(dis->hDC, ob);
            SelectObject(dis->hDC, op);
            DeleteObject(pen);

            if (g_app.recursiveChecked) {
                HPEN chkPen = CreatePen(PS_SOLID, 2, disabled ? COL_TEXT_SUBTLE : COL_BG_APP);
                HGDIOBJ ocp = SelectObject(dis->hDC, chkPen);
                MoveToEx(dis->hDC, box.left + boxSz * 22 / 100, box.top + boxSz * 52 / 100, nullptr);
                LineTo(dis->hDC, box.left + boxSz * 44 / 100, box.top + boxSz * 74 / 100);
                LineTo(dis->hDC, box.left + boxSz * 80 / 100, box.top + boxSz * 28 / 100);
                SelectObject(dis->hDC, ocp);
                DeleteObject(chkPen);
            }

            WCHAR txt[64] = {};
            GetWindowTextW(dis->hwndItem, txt, 64);
            RECT tr = dis->rcItem;
            tr.left = box.right + ScaleDpi(dpi, 8);
            SetTextColor(dis->hDC, disabled ? COL_TEXT_SUBTLE : COL_TEXT_PRIMARY);
            SetBkMode(dis->hDC, TRANSPARENT);
            HGDIOBJ of = SelectObject(dis->hDC, g_app.hFontUi);
            DrawTextW(dis->hDC, txt, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dis->hDC, of);
            return TRUE;
        }

        bool disabled = (dis->itemState & ODS_DISABLED) != 0;
        bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        bool hovered = GetPropW(dis->hwndItem, L"xmf_hover") != nullptr;

        COLORREF bg = COL_BG_RAISED;
        COLORREF border = hovered ? COL_BORDER_HOV : COL_BORDER;
        COLORREF fg = COL_TEXT_PRIMARY;

        if (disabled) {
            bg = COL_BG_CARD;
            border = COL_BORDER;
            fg = COL_TEXT_SUBTLE;
        } else if (dis->CtlID == ID_BTN_SCAN) {
            bg = pressed ? COL_ORANGE_PRESS : (hovered ? COL_ORANGE_BRIGHT : COL_ORANGE);
            border = COL_ORANGE_BRIGHT;
            fg = COL_BG_APP;
        } else if (dis->CtlID == ID_BTN_KILL_PROC) {
            bg = pressed ? COL_DANGER_PRESS : (hovered ? COL_DANGER_HOV : COL_DANGER_BG);
            border = COL_DANGER_BORDER;
            fg = COL_DANGER_TEXT;
        } else if (dis->CtlID == ID_BTN_CLOSE_HANDLE) {
            bg = pressed ? COL_ORANGE_PRESS : (hovered ? RGB(60, 38, 20) : COL_ORANGE_TINT);
            border = COL_ORANGE;
            fg = pressed ? COL_BG_APP : COL_ORANGE_BRIGHT;
        } else {
            bg = pressed ? COL_BG_CARD : (hovered ? COL_BG_RAISED_HOV : COL_BG_RAISED);
        }

        HBRUSH hBr = CreateSolidBrush(bg);
        FillRect(dis->hDC, &dis->rcItem, hBr);
        DeleteObject(hBr);

        HPEN hPen = CreatePen(PS_SOLID, 1, border);
        HGDIOBJ op = SelectObject(dis->hDC, hPen);
        HGDIOBJ ob = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
        Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
        SelectObject(dis->hDC, ob);
        SelectObject(dis->hDC, op);
        DeleteObject(hPen);

        WCHAR text[64] = {};
        GetWindowTextW(dis->hwndItem, text, 64);
        SetTextColor(dis->hDC, fg);
        SetBkMode(dis->hDC, TRANSPARENT);
        HGDIOBJ of = SelectObject(dis->hDC, g_app.hFontUiBold);
        DrawTextW(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, of);
        return TRUE;
    }

    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<LPNMHDR>(lp);
        if (nm && nm->hwndFrom == g_app.hListLocks) {
            if (nm->code == LVN_ITEMCHANGED) {
                auto* nmlv = reinterpret_cast<LPNMLISTVIEW>(lp);
                if (nmlv && (nmlv->uChanged & LVIF_STATE) && (nmlv->uNewState & LVIS_SELECTED)) {
                    g_app.selectedIndex = nmlv->iItem;
                    SetWindowTextW(g_app.hEditDetails, BuildProcessAndLockDetailsText(g_app.selectedIndex).c_str());
                    UpdateActionButtonStates();
                } else if (nmlv && ListView_GetSelectedCount(g_app.hListLocks) == 0) {
                    g_app.selectedIndex = -1;
                    SetWindowTextW(g_app.hEditDetails, BuildProcessAndLockDetailsText(-1).c_str());
                    UpdateActionButtonStates();
                }
            } else if (nm->code == NM_DBLCLK) {
                ExecuteOpenProcessLocation();
            } else if (nm->code == NM_CUSTOMDRAW) {
                auto* lvcd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lp);
                switch (lvcd->nmcd.dwDrawStage) {
                case CDDS_PREPAINT:
                    return CDRF_NOTIFYITEMDRAW;
                case CDDS_ITEMPREPAINT: {
                    int row = static_cast<int>(lvcd->nmcd.dwItemSpec);
                    bool sel = (ListView_GetItemState(g_app.hListLocks, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                    lvcd->clrText = sel ? COL_ORANGE_BRIGHT : COL_TEXT_PRIMARY;
                    lvcd->clrTextBk = sel ? COL_ORANGE_TINT : ((row % 2 == 0) ? COL_BG_CARD : RGB(22, 22, 26));
                    return CDRF_NOTIFYSUBITEMDRAW;
                }
                case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
                    int row = static_cast<int>(lvcd->nmcd.dwItemSpec);
                    bool sel = (ListView_GetItemState(g_app.hListLocks, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                    lvcd->clrText = sel ? COL_ORANGE_BRIGHT : (lvcd->iSubItem == 0 ? COL_TEXT_PRIMARY : COL_TEXT_MUTED);
                    if (sel) {
                        lvcd->clrTextBk = COL_ORANGE_TINT;
                    } else {
                        lvcd->clrTextBk = (row % 2 == 0) ? COL_BG_CARD : RGB(22, 22, 26);
                        if (lvcd->iSubItem == 2 && row >= 0 && row < static_cast<int>(g_app.lastResult.locks.size())) {
                            if (g_app.lastResult.locks[row].canCloseHandle) lvcd->clrText = COL_ORANGE_BRIGHT;
                        }
                    }
                    return CDRF_DODEFAULT;
                }
                }
            }
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        if (id == ID_EDIT_PATH && (code == EN_SETFOCUS || code == EN_KILLFOCUS)) {
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        }
        if (id == ID_EDIT_PATH && code == EN_CHANGE) {
            UpdateActionButtonStates();
            break;
        }

        if (id == ID_CHK_RECURSIVE) {
            g_app.recursiveChecked = !g_app.recursiveChecked;
            InvalidateRect(g_app.hChkRecursive, nullptr, FALSE);
        } else if (id == ID_BTN_BROWSE_FILE || id == ID_BTN_BROWSE_FOLDER) {
            std::wstring picked;
            if (SUCCEEDED(PickFileOrFolder(hwnd, id == ID_BTN_BROWSE_FOLDER, picked)) && !picked.empty()) {
                SetWindowTextW(g_app.hEditPath, picked.c_str());
                g_app.recursiveChecked = (id == ID_BTN_BROWSE_FOLDER);
                InvalidateRect(g_app.hChkRecursive, nullptr, FALSE);
                StartScan(picked);
            }
        } else if (id == ID_BTN_SCAN || id == ID_BTN_RESCAN) {
            std::vector<wchar_t> buf(4096, L'\0');
            GetWindowTextW(g_app.hEditPath, buf.data(), static_cast<int>(buf.size()));
            StartScan(buf.data());
        } else if (id == ID_BTN_KILL_PROC) {
            ExecuteKillSelectedProcess();
        } else if (id == ID_BTN_CLOSE_HANDLE) {
            ExecuteCloseSelectedHandle();
        } else if (id == ID_BTN_CLOSE_ALL) {
            ExecuteCloseAllHandles();
        } else if (id == ID_BTN_OPEN_LOC) {
            ExecuteOpenProcessLocation();
        } else if (id == ID_BTN_COPY_INFO) {
            ExecuteCopyDetails();
        }
        break;
    }

    case WM_SCAN_PROGRESS: {
        SendMessageW(g_app.hProgress, PBM_SETPOS, wp, 0);
        return 0;
    }

    case WM_SCAN_COMPLETE: {
        auto* res = reinterpret_cast<ScanResult*>(lp);
        g_app.isScanning = false;
        if (res) {
            g_app.lastResult = std::move(*res);
            delete res;
        }

        size_t lockCount = g_app.lastResult.locks.size();
        size_t procCount = g_app.lastResult.processes.size();
        if (lockCount == 0) {
            g_app.statusText = L"No Locks Found";
        } else {
            g_app.statusText = std::to_wstring(lockCount) + (lockCount == 1 ? L" Lock (" : L" Locks (") +
                               std::to_wstring(procCount) + (procCount == 1 ? L" Process)" : L" Processes)");
        }
        g_app.summaryText = g_app.lastResult.targetFull + L"  |  " +
                            std::to_wstring(g_app.lastResult.totalHandlesScanned) + L" handles scanned in " +
                            std::to_wstring(g_app.lastResult.elapsedMs) + L" ms";

        SendMessageW(g_app.hProgress, PBM_SETPOS, 100, 0);
        PopulateListView();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_DESTROY: {
        SaveWindowPlacement(hwnd);
        if (g_app.hBrApp) DeleteObject(g_app.hBrApp);
        if (g_app.hBrCard) DeleteObject(g_app.hBrCard);
        if (g_app.hBrDrawer) DeleteObject(g_app.hBrDrawer);
        if (g_app.hFontTitle) DeleteObject(g_app.hFontTitle);
        if (g_app.hFontSub) DeleteObject(g_app.hFontSub);
        if (g_app.hFontUi) DeleteObject(g_app.hFontUi);
        if (g_app.hFontUiBold) DeleteObject(g_app.hFontUiBold);
        if (g_app.hFontMono) DeleteObject(g_app.hFontMono);
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    // Enable Per-Monitor DPI v2 dynamically
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        using PFN_SetProcessDpiAwarenessContext = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto fn = reinterpret_cast<PFN_SetProcessDpiAwarenessContext>(
            GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (fn) fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    EnableUxThemeDarkMode();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool noElevate = false;
    std::wstring initialPath;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--no-elevate") {
                noElevate = true;
            } else if (initialPath.empty()) {
                initialPath = arg;
            }
        }
        LocalFree(argv);
    }

    g_app.hInst = hInstance;
    g_app.isAdmin = IsCurrentProcessAdmin();

    if (!g_app.isAdmin && !noElevate) {
        WCHAR exePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring params = initialPath.empty() ? L"" : (L"\"" + initialPath + L"\"");
            HINSTANCE res = ShellExecuteW(nullptr, L"runas", exePath,
                                          params.empty() ? nullptr : params.c_str(), nullptr, nCmdShow);
            if (reinterpret_cast<INT_PTR>(res) > 32) {
                return 0;
            }
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    INITCOMMONCONTROLSEX icex{sizeof(icex), ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(COL_BG_APP);
    wc.lpszClassName = L"xMenuForgeUnlockFilesWindow";

    if (!RegisterClassExW(&wc)) {
        CoUninitialize();
        return 1;
    }

    RECT initRect{};
    bool startMax = false;
    LoadWindowPlacement(initRect, startMax);

    HWND hwnd = CreateWindowExW(
        0,
        L"xMenuForgeUnlockFilesWindow",
        L"xMenuForge — File Lock Inspector & Unlocker",
        WS_OVERLAPPEDWINDOW,
        initRect.left,
        initRect.top,
        initRect.right - initRect.left,
        initRect.bottom - initRect.top,
        nullptr,
        nullptr,
        hInstance,
        const_cast<LPWSTR>(initialPath.c_str()));

    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    // Clamp again after creation using actual window monitor & DPI
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    UINT winDpi = GetDpiForWindow(hwnd);
    RECT actualRc{};
    GetWindowRect(hwnd, &actualRc);
    ClampRectToMonitor(actualRc, hMon, winDpi);
    SetWindowPos(hwnd, nullptr, actualRc.left, actualRc.top,
                 actualRc.right - actualRc.left, actualRc.bottom - actualRc.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    g_app.lastNormalRect = actualRc;
    g_app.hasValidNormalRect = true;

    ShowWindow(hwnd, startMax ? SW_SHOWMAXIMIZED : nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && GetFocus() == g_app.hEditPath) {
            SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_SCAN, BN_CLICKED), 0);
            continue;
        }
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
