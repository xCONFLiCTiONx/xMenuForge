#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <ole2.h>
#include <objidl.h>
#include <bcrypt.h>
#include <exdisp.h>
#include <gdiplus.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <virtdisk.h>
#include <winioctl.h>
#include <wlanapi.h>

#include "BuiltInTools.h"
#include "../common/Theme.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "rstrtmgr.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "virtdisk.lib")
#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace fs = std::filesystem;

namespace xmf::tools {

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

static int ElevateBuiltInAction(const std::wstring& action, const SelectionContext& ctx, const std::wstring& targetDir) {
    WCHAR exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return 1;
    std::wstring params = L"--builtin-elevated \"" + action + L"\"";
    if (!targetDir.empty()) {
        params += L" --dir \"" + targetDir + L"\"";
    }
    for (const auto& p : ctx.paths) {
        params += L" --target \"" + p + L"\"";
    }
    AllowSetForegroundWindow(ASFW_ANY);
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exePath;
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return 1;
    DWORD exitCode = 0;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, INFINITE);
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
    }
    return static_cast<int>(exitCode);
}

static void SetClipboardText(const std::wstring& text) {
    if (!OpenClipboard(nullptr)) return;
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

static std::wstring GetClipboardText() {
    std::wstring text;
    if (!OpenClipboard(nullptr)) return text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (LPCWSTR p = static_cast<LPCWSTR>(GlobalLock(h))) {
            text = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return text;
}

static bool RunProcessCapture(const std::wstring& cmdLine, std::wstring& outText, DWORD& outExitCode, DWORD timeoutMs = 60000) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return false;
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        return false;
    }
    CloseHandle(hWrite);

    std::string raw;
    char buf[4096];
    ULONGLONG start = GetTickCount64();
    while (true) {
        DWORD avail = 0;
        if (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD read = 0;
            if (ReadFile(hRead, buf, sizeof(buf), &read, nullptr) && read > 0) {
                if (raw.size() < 262144) raw.append(buf, read);
            }
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 40) == WAIT_OBJECT_0) {
            while (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD read = 0;
                if (ReadFile(hRead, buf, sizeof(buf), &read, nullptr) && read > 0 && raw.size() < 262144) {
                    raw.append(buf, read);
                } else {
                    break;
                }
            }
            break;
        }
        if (timeoutMs > 0 && (GetTickCount64() - start) >= timeoutMs) {
            TerminateProcess(pi.hProcess, 124);
            break;
        }
    }
    outExitCode = 0;
    GetExitCodeProcess(pi.hProcess, &outExitCode);
    CloseHandle(hRead);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    // Normalize LF -> CRLF for Win32 EDIT controls
    std::string norm;
    norm.reserve(raw.size() + 64);
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\n' && (i == 0 || raw[i - 1] != '\r')) {
            norm.push_back('\r');
        }
        norm.push_back(raw[i]);
    }
    outText = Utf8ToWide(norm);
    return true;
}

static void SetWindowAppIcons(HWND hwnd, HINSTANCE hInst) {
    HICON hBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    HICON hSm = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (hBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBig));
    if (hSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hSm));
}

static void ShowDarkTextDialog(const std::wstring& title, const std::wstring& body) {
    struct State {
        std::wstring text;
        HFONT font = nullptr;
        HWND edit = nullptr;
        HWND btnClose = nullptr;
    };
    State st;
    st.text = body;

    static const wchar_t* kCls = L"xMenuForgeTextInfoDlg";
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            s = static_cast<State*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
            theme::ApplyDarkWindowFrame(hwnd);
            s->font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  FIXED_PITCH | FF_MODERN, L"Consolas");
            s->edit = CreateWindowExW(0, L"EDIT", s->text.c_str(),
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                      14, 14, 540, 290, hwnd, nullptr, cs->hInstance, nullptr);
            SendMessageW(s->edit, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(s->edit);

            s->btnClose = CreateWindowW(L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                        464, 314, 90, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), cs->hInstance, nullptr);
            SendMessageW(s->btnClose, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(s->btnClose);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(236, 238, 244));
            SetBkColor(hdc, RGB(20, 24, 32));
            return reinterpret_cast<LRESULT>(theme::DarkSurfaceBrush());
        }
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, theme::DarkBgBrush());
            return 1;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_DESTROY:
            if (s && s->font) DeleteObject(s->font);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = theme::DarkBgBrush();
    wc.lpszClassName = kCls;
    RegisterClassW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = 584, h = 396;
    int x = wa.left + std::max<int>(0, ((wa.right - wa.left) - w) / 2);
    int y = wa.top + std::max<int>(0, ((wa.bottom - wa.top) - h) / 2);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kCls, title.c_str(),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                x, y, w, h, nullptr, nullptr, wc.hInstance, &st);
    if (!hwnd) return;
    SetWindowAppIcons(hwnd, wc.hInstance);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

static bool ShowDarkInputDialog(const std::wstring& title, const std::wstring& prompt, const std::wstring& initial, std::wstring& outValue) {
    struct State {
        std::wstring prompt;
        std::wstring initial;
        std::wstring result;
        bool accepted = false;
        HFONT font = nullptr;
        HWND edit = nullptr;
    };
    State st;
    st.prompt = prompt;
    st.initial = initial;

    static const wchar_t* kCls = L"xMenuForgeInputDlg";
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            s = static_cast<State*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
            theme::ApplyDarkWindowFrame(hwnd);
            s->font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HWND lbl = CreateWindowW(L"STATIC", s->prompt.c_str(), WS_CHILD | WS_VISIBLE,
                                     16, 16, 388, 22, hwnd, nullptr, cs->hInstance, nullptr);
            SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);

            s->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", s->initial.c_str(),
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                      16, 44, 388, 28, hwnd, reinterpret_cast<HMENU>(1001), cs->hInstance, nullptr);
            SendMessageW(s->edit, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(s->edit);

            HWND btnOk = CreateWindowW(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                       224, 88, 86, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), cs->hInstance, nullptr);
            HWND btnCancel = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                           318, 88, 86, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), cs->hInstance, nullptr);
            SendMessageW(btnOk, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            SendMessageW(btnCancel, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(btnOk);
            theme::ApplyDarkControlTheme(btnCancel);
            SetFocus(s->edit);
            SendMessageW(s->edit, EM_SETSEL, 0, -1);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(236, 238, 244));
            SetBkColor(hdc, RGB(18, 18, 20));
            return reinterpret_cast<LRESULT>(theme::DarkBgBrush());
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(236, 238, 244));
            SetBkColor(hdc, RGB(20, 24, 32));
            return reinterpret_cast<LRESULT>(theme::DarkSurfaceBrush());
        }
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, theme::DarkBgBrush());
            return 1;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK && s) {
                WCHAR buf[512] = {};
                GetWindowTextW(s->edit, buf, 512);
                s->result = buf;
                s->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wp) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_DESTROY:
            if (s && s->font) DeleteObject(s->font);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = theme::DarkBgBrush();
    wc.lpszClassName = kCls;
    RegisterClassW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = 436, h = 166;
    int x = wa.left + std::max<int>(0, ((wa.right - wa.left) - w) / 2);
    int y = wa.top + std::max<int>(0, ((wa.bottom - wa.top) - h) / 2);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kCls, title.c_str(),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                x, y, w, h, nullptr, nullptr, wc.hInstance, &st);
    if (!hwnd) return false;
    SetWindowAppIcons(hwnd, wc.hInstance);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (st.accepted) {
        outValue = st.result;
        return true;
    }
    return false;
}

static std::wstring LocalTimeHms() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmLocal{};
    localtime_s(&tmLocal, &t);
    wchar_t buf[32] = {};
    wcsftime(buf, 32, L"%H:%M:%S", &tmLocal);
    return buf;
}

static bool PingHostIPv4(const std::wstring& host, DWORD timeoutMs = 1500, DWORD* outRttMs = nullptr) {
    WSADATA wsa{};
    bool wsaOk = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    IPAddr destIp = INADDR_NONE;

    ADDRINFOW hints{};
    hints.ai_family = AF_INET;
    ADDRINFOW* res = nullptr;
    if (GetAddrInfoW(host.c_str(), nullptr, &hints, &res) == 0 && res) {
        auto* sin = reinterpret_cast<sockaddr_in*>(res->ai_addr);
        destIp = sin->sin_addr.S_un.S_addr;
        FreeAddrInfoW(res);
    }
    if (wsaOk) WSACleanup();
    if (destIp == INADDR_NONE) return false;

    HANDLE hIcmp = IcmpCreateFile();
    if (hIcmp == INVALID_HANDLE_VALUE) return false;

    char sendData[] = "xMenuForgePing";
    BYTE replyBuf[sizeof(ICMP_ECHO_REPLY) + 64]{};
    DWORD replies = IcmpSendEcho(hIcmp, destIp, sendData, sizeof(sendData), nullptr, replyBuf, sizeof(replyBuf), timeoutMs);
    bool online = false;
    if (replies > 0) {
        auto* reply = reinterpret_cast<ICMP_ECHO_REPLY*>(replyBuf);
        if (reply->Status == IP_SUCCESS) {
            online = true;
            if (outRttMs) *outRttMs = reply->RoundTripTime;
        }
    }
    IcmpCloseHandle(hIcmp);
    return online;
}

static void RunLivePingWindow(const std::wstring& title, const std::wstring& host, bool stopWhenOnline) {
    constexpr UINT WM_APPEND_LOG = WM_APP + 10;
    struct State {
        std::wstring logText;
        HFONT font = nullptr;
        HWND edit = nullptr;
        HWND btnClose = nullptr;
        std::atomic<bool> stop{false};
    };
    State st;

    static const wchar_t* kCls = L"xMenuForgeLiveMonitorDlg";
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            s = static_cast<State*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
            theme::ApplyDarkWindowFrame(hwnd);
            s->font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  FIXED_PITCH | FF_MODERN, L"Consolas");
            s->edit = CreateWindowExW(0, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                      14, 14, 540, 290, hwnd, nullptr, cs->hInstance, nullptr);
            SendMessageW(s->edit, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(s->edit);

            s->btnClose = CreateWindowW(L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                        464, 314, 90, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), cs->hInstance, nullptr);
            SendMessageW(s->btnClose, WM_SETFONT, reinterpret_cast<WPARAM>(s->font), TRUE);
            theme::ApplyDarkControlTheme(s->btnClose);
            return 0;
        }
        case WM_APPEND_LOG: {
            auto* line = reinterpret_cast<std::wstring*>(lp);
            if (s && line) {
                s->logText += *line + L"\r\n";
                SetWindowTextW(s->edit, s->logText.c_str());
                int len = GetWindowTextLengthW(s->edit);
                SendMessageW(s->edit, EM_SETSEL, len, len);
                SendMessageW(s->edit, EM_SCROLLCARET, 0, 0);
            }
            delete line;
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(236, 238, 244));
            SetBkColor(hdc, RGB(20, 24, 32));
            return reinterpret_cast<LRESULT>(theme::DarkSurfaceBrush());
        }
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, theme::DarkBgBrush());
            return 1;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_DESTROY:
            if (s) {
                s->stop.store(true);
                if (s->font) DeleteObject(s->font);
            }
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = theme::DarkBgBrush();
    wc.lpszClassName = kCls;
    RegisterClassW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = 584, h = 396;
    int x = wa.left + std::max<int>(0, ((wa.right - wa.left) - w) / 2);
    int y = wa.top + std::max<int>(0, ((wa.bottom - wa.top) - h) / 2);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kCls, title.c_str(),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                x, y, w, h, nullptr, nullptr, wc.hInstance, &st);
    if (!hwnd) return;
    SetWindowAppIcons(hwnd, wc.hInstance);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    auto postLine = [hwnd, WM_APPEND_LOG](const std::wstring& line) {
        if (IsWindow(hwnd)) {
            PostMessageW(hwnd, WM_APPEND_LOG, 0, reinterpret_cast<LPARAM>(new std::wstring(line)));
        }
    };

    std::thread worker([&, host, stopWhenOnline]() {
        postLine(L"Monitoring " + host + L" (native ICMP)...");
        bool lastKnown = false;
        bool hasState = false;
        while (!st.stop.load()) {
            DWORD rtt = 0;
            bool online = PingHostIPv4(host, 1500, &rtt);
            if (stopWhenOnline) {
                if (online) {
                    postLine(L"[" + LocalTimeHms() + L"] Connected! (" + std::to_wstring(rtt) + L" ms)");
                    MessageBeep(MB_ICONEXCLAMATION);
                    break;
                } else {
                    postLine(L"[" + LocalTimeHms() + L"] Offline...");
                }
            } else {
                if (!hasState) {
                    hasState = true;
                    lastKnown = online;
                    postLine(L"[" + LocalTimeHms() + L"] " + host + (online ? (L" is ONLINE (" + std::to_wstring(rtt) + L" ms)") : L" is OFFLINE"));
                } else if (online != lastKnown) {
                    lastKnown = online;
                    if (online) {
                        postLine(L"[" + LocalTimeHms() + L"] " + host + L" is BACK ONLINE (" + std::to_wstring(rtt) + L" ms)");
                        MessageBeep(MB_ICONASTERISK);
                    } else {
                        postLine(L"[" + LocalTimeHms() + L"] " + host + L" went OFFLINE");
                        MessageBeep(MB_ICONHAND);
                    }
                }
            }
            for (int i = 0; i < 50 && !st.stop.load(); ++i) {
                Sleep(100);
            }
        }
    });

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    st.stop.store(true);
    if (worker.joinable()) worker.join();
}

// ============================================================================
// Native Built-In Implementations (Zero PowerShell!)
// ============================================================================

static int DoCopyFileContents(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    std::ifstream ifs(ctx.paths[0], std::ios::binary);
    if (!ifs.is_open()) return 1;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    SetClipboardText(Utf8ToWide(oss.str()));
    return 0;
}

static int DoCopyFileSha256(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    HANDLE hFile = CreateFileW(ctx.paths[0].c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return 1;

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::wstring hexHash;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) == 0) {
            std::vector<BYTE> buf(65536);
            DWORD read = 0;
            while (ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr) && read > 0) {
                BCryptHashData(hHash, buf.data(), read, 0);
            }
            BYTE digest[32]{};
            if (BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
                std::wostringstream oss;
                oss << std::uppercase << std::hex << std::setfill(L'0');
                for (BYTE b : digest) oss << std::setw(2) << static_cast<int>(b);
                hexHash = oss.str();
            }
            BCryptDestroyHash(hHash);
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }
    CloseHandle(hFile);

    if (hexHash.empty()) return 1;
    SetClipboardText(hexHash);
    ShowDarkTextDialog(L"xMenuForge — SHA-256 Hash (Copied)",
                       L"File:\r\n" + ctx.paths[0] + L"\r\n\r\nSHA-256 (copied to clipboard):\r\n" + hexHash);
    return 0;
}

static int DoCopyTreeView(const std::wstring& targetDir) {
    if (targetDir.empty()) return 1;
    std::wostringstream oss;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(targetDir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        oss << it->path().wstring() << L"\r\n";
    }
    SetClipboardText(oss.str());
    return 0;
}

static int DoLockFile(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    HANDLE hFile = CreateFileW(ctx.paths[0].c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        ShowDarkTextDialog(L"xMenuForge — Lock File",
                           L"Could not acquire exclusive lock on:\r\n" + ctx.paths[0] +
                               L"\r\n\r\nWin32 Error: " + std::to_wstring(GetLastError()));
        return 1;
    }
    ShowDarkTextDialog(L"xMenuForge — File Exclusively Locked",
                       L"Exclusive lock held on:\r\n" + ctx.paths[0] +
                           L"\r\n\r\nNo other process can read, write, or delete this file while this window is open.\r\n\r\nClick Close to release the lock.");
    CloseHandle(hFile);
    return 0;
}

static int DoLockCheck(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    DWORD session = 0;
    WCHAR key[CCH_RM_SESSION_KEY + 1] = {};
    if (RmStartSession(&session, 0, key) != ERROR_SUCCESS) return 1;

    std::vector<LPCWSTR> files;
    for (const auto& p : ctx.paths) files.push_back(p.c_str());
    RmRegisterResources(session, static_cast<UINT>(files.size()), files.data(), 0, nullptr, 0, nullptr);

    UINT needed = 0, count = 0;
    DWORD rebootReason = RmRebootReasonNone;
    DWORD res = RmGetList(session, &needed, &count, nullptr, &rebootReason);

    std::wostringstream oss;
    oss << L"Target: " << ctx.paths[0] << L"\r\n\r\n";
    if (res == ERROR_MORE_DATA && needed > 0) {
        std::vector<RM_PROCESS_INFO> infos(needed);
        count = needed;
        if (RmGetList(session, &needed, &count, infos.data(), &rebootReason) == ERROR_SUCCESS) {
            oss << L"Locking processes found (" << count << L"):\r\n\r\n";
            for (UINT i = 0; i < count; ++i) {
                DWORD pid = infos[i].Process.dwProcessId;
                std::wstring procPath = L"(path unavailable)";
                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (hProc) {
                    WCHAR buf[MAX_PATH] = {};
                    DWORD sz = MAX_PATH;
                    if (QueryFullProcessImageNameW(hProc, 0, buf, &sz)) procPath = buf;
                    CloseHandle(hProc);
                }
                oss << L"PID:  " << pid << L"\r\n"
                    << L"Name: " << infos[i].strAppName << L"\r\n"
                    << L"Path: " << procPath << L"\r\n\r\n";
            }
        }
    } else {
        oss << L"No locking processes found.";
    }
    RmEndSession(session);
    ShowDarkTextDialog(L"xMenuForge — File Lock Check", oss.str());
    return 0;
}

static int DoSearchClipboard(const std::wstring& targetDir) {
    if (targetDir.empty()) return 1;
    std::wstring query = GetClipboardText();
    while (!query.empty() && (query.back() == L'\r' || query.back() == L'\n' || query.back() == L' ')) query.pop_back();
    while (!query.empty() && (query.front() == L'\r' || query.front() == L'\n' || query.front() == L' ')) query.erase(query.begin());
    if (query.empty()) {
        ShowDarkTextDialog(L"xMenuForge — Search", L"Clipboard is empty. Copy a file or folder name first.");
        return 1;
    }

    std::wstring qLower = query;
    std::transform(qLower.begin(), qLower.end(), qLower.begin(), ::towlower);
    std::wstring exactMatch, partialMatch;

    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(targetDir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::wstring name = it->path().filename().wstring();
        std::wstring nLower = name;
        std::transform(nLower.begin(), nLower.end(), nLower.begin(), ::towlower);
        if (nLower == qLower) {
            exactMatch = it->path().wstring();
            break;
        }
        if (partialMatch.empty() && nLower.find(qLower) != std::wstring::npos) {
            partialMatch = it->path().wstring();
        }
    }

    std::wstring found = !exactMatch.empty() ? exactMatch : partialMatch;
    if (!found.empty()) {
        std::wstring args = L"/select,\"" + found + L"\"";
        AllowSetForegroundWindow(ASFW_ANY);
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        return 0;
    }
    ShowDarkTextDialog(L"xMenuForge — Search", L"No matching file or folder found for:\r\n" + query + L"\r\n\r\nIn:\r\n" + targetDir);
    return 1;
}

static int DoSetHiddenFilesVisibility(bool showHidden) {
    HKEY hKey = nullptr;
    LSTATUS st = RegOpenKeyExW(HKEY_CURRENT_USER,
                               L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                               0, KEY_SET_VALUE, &hKey);
    if (st != ERROR_SUCCESS) return 1;

    DWORD val = showHidden ? 1 : 2;
    st = RegSetValueExW(hKey, L"Hidden", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS) return 1;

    SHELLSTATE ss{};
    ss.fShowAllObjects = showHidden ? TRUE : FALSE;
    SHGetSetSettings(&ss, SSF_SHOWALLOBJECTS, TRUE);

    // Refresh all open Explorer windows natively via IShellWindows
    IShellWindows* pShellWindows = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&pShellWindows))) && pShellWindows) {
        long count = 0;
        if (SUCCEEDED(pShellWindows->get_Count(&count))) {
            for (long i = 0; i < count; ++i) {
                VARIANT vIdx;
                VariantInit(&vIdx);
                vIdx.vt = VT_I4;
                vIdx.lVal = i;
                IDispatch* pDisp = nullptr;
                if (SUCCEEDED(pShellWindows->Item(vIdx, &pDisp)) && pDisp) {
                    IWebBrowserApp* pBrowser = nullptr;
                    if (SUCCEEDED(pDisp->QueryInterface(IID_PPV_ARGS(&pBrowser))) && pBrowser) {
                        pBrowser->Refresh();
                        pBrowser->Release();
                    }
                    pDisp->Release();
                }
            }
        }
        pShellWindows->Release();
    }

    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        reinterpret_cast<LPARAM>(L"ShellState"), SMTO_ABORTIFHUNG, 500, nullptr);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return 0;
}

static void TerminateProcessesByName(const wchar_t* exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{sizeof(pe)};
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName) == 0) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

static bool IsProcessRunning(const wchar_t* exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    PROCESSENTRY32W pe{sizeof(pe)};
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName) == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static int DoRestartExplorer() {
    TerminateProcessesByName(L"explorer.exe");
    Sleep(600);
    if (!IsProcessRunning(L"explorer.exe")) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
    }
    return 0;
}

static int DoClearIconCache() {
    std::wstring unused;
    DWORD exitCode = 0;
    RunProcessCapture(L"ie4uinit.exe -show", unused, exitCode, 10000);
    RunProcessCapture(L"ie4uinit.exe -ClearIconCache", unused, exitCode, 10000);

    TerminateProcessesByName(L"explorer.exe");
    Sleep(500);

    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        std::error_code ec;
        fs::path base(localAppData);
        CoTaskMemFree(localAppData);

        fs::remove(base / L"IconCache.db", ec);
        fs::path explorerCache = base / L"Microsoft" / L"Windows" / L"Explorer";
        if (fs::exists(explorerCache, ec)) {
            for (const auto& entry : fs::directory_iterator(explorerCache, ec)) {
                std::wstring name = entry.path().filename().wstring();
                std::wstring lower = name;
                std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
                if (lower.rfind(L"iconcache", 0) == 0 && lower.ends_with(L".db")) {
                    fs::remove(entry.path(), ec);
                }
            }
        }
    }

    if (!IsProcessRunning(L"explorer.exe")) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
    }
    return 0;
}

static int DoClearPrintQueue(const SelectionContext& ctx, const std::wstring& targetDir) {
    if (!IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(L"clear_print_queue", ctx, targetDir);
    }

    std::wostringstream log;
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!hScm) {
        ShowDarkTextDialog(L"xMenuForge — Clear Print Queue", L"Failed to open Service Control Manager.");
        return 1;
    }

    SC_HANDLE hSvc = OpenServiceW(hScm, L"Spooler", SERVICE_STOP | SERVICE_START | SERVICE_QUERY_STATUS);
    if (!hSvc) {
        CloseServiceHandle(hScm);
        ShowDarkTextDialog(L"xMenuForge — Clear Print Queue", L"Failed to open Print Spooler service.");
        return 1;
    }

    SERVICE_STATUS status{};
    ControlService(hSvc, SERVICE_CONTROL_STOP, &status);
    for (int i = 0; i < 40; ++i) {
        if (QueryServiceStatus(hSvc, &status) && status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(250);
    }
    log << L"Print Spooler stopped.\r\n";

    WCHAR winDir[MAX_PATH] = {};
    GetWindowsDirectoryW(winDir, MAX_PATH);
    fs::path printersDir = fs::path(winDir) / L"System32" / L"spool" / L"PRINTERS";
    int removed = 0;
    std::error_code ec;
    if (fs::exists(printersDir, ec)) {
        for (const auto& entry : fs::directory_iterator(printersDir, ec)) {
            std::error_code rmEc;
            fs::remove_all(entry.path(), rmEc);
            if (!rmEc) ++removed;
        }
    }
    log << L"Removed " << removed << L" queued spool item(s).\r\n";

    if (StartServiceW(hSvc, 0, nullptr)) {
        log << L"Print Spooler restarted successfully.";
    } else {
        log << L"Warning: StartService returned error " << GetLastError();
    }

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hScm);
    ShowDarkTextDialog(L"xMenuForge — Clear Print Queue", log.str());
    return 0;
}

static bool FlushDnsNative() {
    HMODULE hDns = LoadLibraryW(L"dnsapi.dll");
    if (!hDns) return false;
    using DnsFlushFn = BOOL(WINAPI*)();
    auto fn = reinterpret_cast<DnsFlushFn>(GetProcAddress(hDns, "DnsFlushResolverCache"));
    bool ok = fn ? (fn() != FALSE) : false;
    FreeLibrary(hDns);
    return ok;
}

static int DoFlushDns() {
    if (FlushDnsNative()) {
        ShowDarkTextDialog(L"xMenuForge — Flush DNS", L"Successfully flushed the Windows DNS Resolver Cache.");
        return 0;
    }
    std::wstring out;
    DWORD rc = 1;
    RunProcessCapture(L"ipconfig.exe /flushdns", out, rc, 15000);
    ShowDarkTextDialog(L"xMenuForge — Flush DNS", out.empty() ? L"DNS flush completed." : out);
    return static_cast<int>(rc);
}

static int DoIpRenew(const SelectionContext& ctx, const std::wstring& targetDir) {
    if (!IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(L"ip_renew", ctx, targetDir);
    }

    std::wostringstream oss;
    if (FlushDnsNative()) {
        oss << L"DNS resolver cache flushed.\r\n\r\n";
    }
    std::wstring out1, out2;
    DWORD rc1 = 0, rc2 = 0;
    RunProcessCapture(L"ipconfig.exe /release", out1, rc1, 30000);
    RunProcessCapture(L"ipconfig.exe /renew", out2, rc2, 45000);
    FlushDnsNative();
    oss << L"=== ipconfig /release ===\r\n" << out1
        << L"\r\n=== ipconfig /renew ===\r\n" << out2;
    ShowDarkTextDialog(L"xMenuForge — IP Renew", oss.str());
    return (rc1 == 0 && rc2 == 0) ? 0 : 1;
}

static int DoAddToPath(const SelectionContext& ctx, const std::wstring& targetDir) {
    if (targetDir.empty()) return 1;
    if (!IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(L"add_to_path", ctx, targetDir);
    }

    HKEY hKey = nullptr;
    LSTATUS st = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                               L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment",
                               0, KEY_READ | KEY_WRITE, &hKey);
    if (st != ERROR_SUCCESS) {
        ShowDarkTextDialog(L"xMenuForge — Add to System PATH", L"Failed to open System Environment registry key.");
        return 1;
    }

    DWORD type = REG_EXPAND_SZ;
    DWORD cb = 0;
    RegQueryValueExW(hKey, L"Path", nullptr, &type, nullptr, &cb);
    std::wstring current;
    if (cb > sizeof(wchar_t)) {
        std::vector<wchar_t> buf(cb / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(hKey, L"Path", nullptr, &type, reinterpret_cast<BYTE*>(buf.data()), &cb) == ERROR_SUCCESS) {
            current = buf.data();
        }
    }

    auto normalizeSeg = [](std::wstring s) {
        while (!s.empty() && (s.back() == L'\\' || s.back() == L' ')) s.pop_back();
        while (!s.empty() && s.front() == L' ') s.erase(s.begin());
        std::transform(s.begin(), s.end(), s.begin(), ::towlower);
        return s;
    };

    std::wstring needle = normalizeSeg(targetDir);
    bool exists = false;
    std::wstringstream ss(current);
    std::wstring seg;
    while (std::getline(ss, seg, L';')) {
        if (!seg.empty() && normalizeSeg(seg) == needle) {
            exists = true;
            break;
        }
    }

    if (exists) {
        RegCloseKey(hKey);
        ShowDarkTextDialog(L"xMenuForge — Add to System PATH", L"Folder is already in System PATH:\r\n" + targetDir);
        return 0;
    }

    std::wstring updated = current;
    while (!updated.empty() && updated.back() == L';') updated.pop_back();
    if (!updated.empty()) updated += L";";
    updated += targetDir;

    DWORD bytes = static_cast<DWORD>((updated.size() + 1) * sizeof(wchar_t));
    st = RegSetValueExW(hKey, L"Path", 0, (type == REG_SZ || type == REG_EXPAND_SZ) ? type : REG_EXPAND_SZ,
                        reinterpret_cast<const BYTE*>(updated.c_str()), bytes);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS) {
        ShowDarkTextDialog(L"xMenuForge — Add to System PATH", L"Failed to update System PATH (error " + std::to_wstring(st) + L").");
        return 1;
    }

    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 5000, nullptr);
    ShowDarkTextDialog(L"xMenuForge — Add to System PATH", L"Added folder to Machine PATH:\r\n" + targetDir);
    return 0;
}

static std::wstring ExtractXmlTagValue(const std::wstring& xml, const std::wstring& tag) {
    std::wstring openTag = L"<" + tag + L">";
    std::wstring closeTag = L"</" + tag + L">";
    size_t start = xml.find(openTag);
    if (start == std::wstring::npos) return {};
    start += openTag.size();
    size_t end = xml.find(closeTag, start);
    if (end == std::wstring::npos) return {};
    return xml.substr(start, end - start);
}

static int DoWifiPasswords(const SelectionContext& ctx, const std::wstring& targetDir) {
    if (!IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(L"wifi_passwords", ctx, targetDir);
    }

    DWORD negotiated = 0;
    HANDLE hClient = nullptr;
    if (WlanOpenHandle(2, nullptr, &negotiated, &hClient) != ERROR_SUCCESS) {
        ShowDarkTextDialog(L"xMenuForge — WiFi Passwords", L"Could not open Windows WLAN service (is Wi-Fi available?).");
        return 1;
    }

    PWLAN_INTERFACE_INFO_LIST pIfList = nullptr;
    std::wostringstream oss;
    int totalFound = 0;

    if (WlanEnumInterfaces(hClient, nullptr, &pIfList) == ERROR_SUCCESS && pIfList) {
        for (DWORD i = 0; i < pIfList->dwNumberOfItems; ++i) {
            const GUID& ifGuid = pIfList->InterfaceInfo[i].InterfaceGuid;
            PWLAN_PROFILE_INFO_LIST pProfileList = nullptr;
            if (WlanGetProfileList(hClient, &ifGuid, nullptr, &pProfileList) == ERROR_SUCCESS && pProfileList) {
                for (DWORD j = 0; j < pProfileList->dwNumberOfItems; ++j) {
                    LPCWSTR profileName = pProfileList->ProfileInfo[j].strProfileName;
                    LPWSTR pXml = nullptr;
                    DWORD flags = WLAN_PROFILE_GET_PLAINTEXT_KEY;
                    DWORD access = 0;
                    std::wstring key = L"(none / enterprise)";
                    if (WlanGetProfile(hClient, &ifGuid, profileName, nullptr, &pXml, &flags, &access) == ERROR_SUCCESS && pXml) {
                        std::wstring km = ExtractXmlTagValue(pXml, L"keyMaterial");
                        if (!km.empty()) key = km;
                        WlanFreeMemory(pXml);
                    }
                    oss << std::left << std::setw(30) << profileName << L" : " << key << L"\r\n";
                    ++totalFound;
                }
                WlanFreeMemory(pProfileList);
            }
        }
        WlanFreeMemory(pIfList);
    }
    WlanCloseHandle(hClient, nullptr);

    if (totalFound == 0) {
        oss << L"No saved Wi-Fi profiles found.";
    }
    ShowDarkTextDialog(L"xMenuForge — Saved WiFi Passwords", oss.str());
    return 0;
}

static bool GetEncoderClsidByFormat(const GUID& rawFormat, CLSID& outClsid) {
    UINT num = 0, size = 0;
    if (Gdiplus::GetImageEncodersSize(&num, &size) != Gdiplus::Ok || size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, codecs) != Gdiplus::Ok) return false;

    for (UINT i = 0; i < num; ++i) {
        if (codecs[i].FormatID == rawFormat) {
            outClsid = codecs[i].Clsid;
            return true;
        }
    }
    // Fallback to PNG encoder if raw format is exotic
    for (UINT i = 0; i < num; ++i) {
        if (codecs[i].FormatID == Gdiplus::ImageFormatPNG) {
            outClsid = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

static int DoTransformImages(const SelectionContext& ctx, Gdiplus::RotateFlipType op) {
    if (ctx.paths.empty()) return 1;
    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Gdiplus::Ok) return 1;

    int failures = 0;
    for (const auto& path : ctx.paths) {
        bool ok = false;
        {
            Gdiplus::Bitmap bmp(path.c_str());
            if (bmp.GetLastStatus() == Gdiplus::Ok) {
                GUID fmt{};
                bmp.GetRawFormat(&fmt);
                CLSID encoder{};
                if (GetEncoderClsidByFormat(fmt, encoder)) {
                    bmp.RotateFlip(op);
                    std::wstring tmpPath = path + L".xmf.tmp";
                    if (bmp.Save(tmpPath.c_str(), &encoder, nullptr) == Gdiplus::Ok) {
                        ok = true;
                    }
                }
            }
        }
        if (ok) {
            std::wstring tmpPath = path + L".xmf.tmp";
            if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(tmpPath.c_str());
                ++failures;
            } else {
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);
            }
        } else {
            ++failures;
        }
    }

    Gdiplus::GdiplusShutdown(gdiToken);
    return failures == 0 ? 0 : 1;
}

#ifndef REPARSE_DATA_BUFFER_HEADER_SIZE
typedef struct _XMF_REPARSE_DATA_BUFFER {
    ULONG  ReparseTag;
    USHORT ReparseDataLength;
    USHORT Reserved;
    union {
        struct {
            USHORT SubstituteNameOffset;
            USHORT SubstituteNameLength;
            USHORT PrintNameOffset;
            USHORT PrintNameLength;
            WCHAR  PathBuffer[1];
        } MountPointReparseBuffer;
    };
} XMF_REPARSE_DATA_BUFFER;
#endif

static int DoCreateJunction(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    fs::path targetPath(ctx.paths[0]);

    IFileOpenDialog* pDlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDlg))) || !pDlg) {
        return 1;
    }
    DWORD opts = 0;
    pDlg->GetOptions(&opts);
    pDlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    pDlg->SetTitle(L"Select destination folder for NTFS Junction");

    std::wstring destParent;
    if (SUCCEEDED(pDlg->Show(nullptr))) {
        IShellItem* pItem = nullptr;
        if (SUCCEEDED(pDlg->GetResult(&pItem)) && pItem) {
            PWSTR pszPath = nullptr;
            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                destParent = pszPath;
                CoTaskMemFree(pszPath);
            }
            pItem->Release();
        }
    }
    pDlg->Release();

    if (destParent.empty()) return 0; // User cancelled

    fs::path junctionPath = fs::path(destParent) / targetPath.filename();
    if (!CreateDirectoryW(junctionPath.c_str(), nullptr)) {
        ShowDarkTextDialog(L"xMenuForge — Create Junction",
                           L"Could not create junction directory:\r\n" + junctionPath.wstring() +
                               L"\r\n\r\nWin32 Error: " + std::to_wstring(GetLastError()));
        return 1;
    }

    HANDLE hDir = CreateFileW(junctionPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (hDir == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(junctionPath.c_str());
        return 1;
    }

    std::wstring printName = targetPath.wstring();
    std::wstring substName = L"\\??\\" + printName;
    USHORT substBytes = static_cast<USHORT>(substName.size() * sizeof(WCHAR));
    USHORT printBytes = static_cast<USHORT>(printName.size() * sizeof(WCHAR));
    USHORT dataLen = static_cast<USHORT>(8 + substBytes + sizeof(WCHAR) + printBytes + sizeof(WCHAR));
    std::vector<BYTE> buf(8 + dataLen, 0);

    auto* rdb = reinterpret_cast<XMF_REPARSE_DATA_BUFFER*>(buf.data());
    rdb->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    rdb->ReparseDataLength = dataLen;
    rdb->MountPointReparseBuffer.SubstituteNameOffset = 0;
    rdb->MountPointReparseBuffer.SubstituteNameLength = substBytes;
    rdb->MountPointReparseBuffer.PrintNameOffset = static_cast<USHORT>(substBytes + sizeof(WCHAR));
    rdb->MountPointReparseBuffer.PrintNameLength = printBytes;

    BYTE* pathBuf = reinterpret_cast<BYTE*>(rdb->MountPointReparseBuffer.PathBuffer);
    memcpy(pathBuf, substName.c_str(), substBytes + sizeof(WCHAR));
    memcpy(pathBuf + substBytes + sizeof(WCHAR), printName.c_str(), printBytes + sizeof(WCHAR));

    DWORD returned = 0;
    BOOL ok = DeviceIoControl(hDir, FSCTL_SET_REPARSE_POINT, buf.data(), static_cast<DWORD>(buf.size()),
                              nullptr, 0, &returned, nullptr);
    DWORD err = GetLastError();
    CloseHandle(hDir);

    if (!ok) {
        RemoveDirectoryW(junctionPath.c_str());
        ShowDarkTextDialog(L"xMenuForge — Create Junction",
                           L"Failed to set NTFS junction reparse point.\r\nWin32 Error: " + std::to_wstring(err));
        return 1;
    }

    std::wstring args = L"/select,\"" + junctionPath.wstring() + L"\"";
    AllowSetForegroundWindow(ASFW_ANY);
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    return 0;
}

static int DoVirtualDiskOp(const SelectionContext& ctx, const std::wstring& targetDir, bool mount) {
    if (ctx.paths.empty()) return 1;
    std::wstring imagePath = ctx.paths[0];
    std::wstring ext = fs::path(imagePath).extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    bool isIso = (ext == L".iso");

    VIRTUAL_STORAGE_TYPE vst{};
    vst.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
    vst.VendorId = GUID_NULL;

    OPEN_VIRTUAL_DISK_PARAMETERS openParams{};
    openParams.Version = OPEN_VIRTUAL_DISK_VERSION_1;

    VIRTUAL_DISK_ACCESS_MASK accessMask = mount
        ? (isIso ? VIRTUAL_DISK_ACCESS_ATTACH_RO : VIRTUAL_DISK_ACCESS_ATTACH_RW)
        : VIRTUAL_DISK_ACCESS_DETACH;

    HANDLE hVhd = INVALID_HANDLE_VALUE;
    DWORD err = OpenVirtualDisk(&vst, imagePath.c_str(), accessMask, OPEN_VIRTUAL_DISK_FLAG_NONE, &openParams, &hVhd);
    if (err == ERROR_ACCESS_DENIED && !IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(mount ? L"mount_image" : L"unmount_image", ctx, targetDir);
    }
    if (err != ERROR_SUCCESS) {
        ShowDarkTextDialog(mount ? L"xMenuForge — Mount Disk Image" : L"xMenuForge — Unmount Disk Image",
                           L"Could not open disk image:\r\n" + imagePath + L"\r\n\r\nWin32 Error: " + std::to_wstring(err));
        return 1;
    }

    if (mount) {
        ATTACH_VIRTUAL_DISK_FLAG flags = ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME;
        if (isIso) flags = static_cast<ATTACH_VIRTUAL_DISK_FLAG>(flags | ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY);
        err = AttachVirtualDisk(hVhd, nullptr, flags, 0, nullptr, nullptr);
    } else {
        err = DetachVirtualDisk(hVhd, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    }
    CloseHandle(hVhd);

    if (err == ERROR_ACCESS_DENIED && !IsCurrentProcessAdmin()) {
        return ElevateBuiltInAction(mount ? L"mount_image" : L"unmount_image", ctx, targetDir);
    }
    if (err != ERROR_SUCCESS) {
        ShowDarkTextDialog(mount ? L"xMenuForge — Mount Disk Image" : L"xMenuForge — Unmount Disk Image",
                           std::wstring(mount ? L"Mount" : L"Unmount") + L" failed for:\r\n" + imagePath +
                               L"\r\n\r\nWin32 Error: " + std::to_wstring(err));
        return 1;
    }
    return 0;
}

static int DoUnzipHere(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    int failures = 0;
    for (const auto& p : ctx.paths) {
        fs::path archive(p);
        fs::path dest = archive.parent_path() / archive.stem();
        std::error_code ec;
        fs::create_directories(dest, ec);

        std::wstring cmd = L"tar.exe -xf \"" + archive.wstring() + L"\" -C \"" + dest.wstring() + L"\"";
        std::wstring out;
        DWORD rc = 1;
        if (!RunProcessCapture(cmd, out, rc, 300000) || rc != 0) {
            ++failures;
            ShowDarkTextDialog(L"xMenuForge — Unzip Here",
                               L"Failed to extract:\r\n" + archive.wstring() + L"\r\n\r\n" + out);
        } else {
            SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW, dest.c_str(), nullptr);
        }
    }
    return failures == 0 ? 0 : 1;
}

static int DoViewSqliteDb(const SelectionContext& ctx) {
    if (ctx.paths.empty()) return 1;
    WCHAR exeBuf[MAX_PATH] = {};
    if (SearchPathW(nullptr, L"sqlite3.exe", nullptr, MAX_PATH, exeBuf, nullptr) == 0) {
        ShowDarkTextDialog(L"xMenuForge — View SQLite DB",
                           L"sqlite3.exe was not found in PATH.\r\nInstall SQLite CLI tools and ensure sqlite3.exe is on PATH.");
        return 1;
    }
    std::wstring db = ctx.paths[0];
    std::wstring cmd = L"\"" + std::wstring(exeBuf) + L"\" \"" + db +
                       L"\" \".headers on\" \".mode box\" \".tables\"";
    std::wstring out;
    DWORD rc = 1;
    RunProcessCapture(cmd, out, rc, 30000);
    ShowDarkTextDialog(L"xMenuForge — SQLite DB Tables",
                       L"Database:\r\n" + db + L"\r\n\r\nTables:\r\n" + (out.empty() ? L"(no tables)" : out));
    return static_cast<int>(rc);
}

bool TryRunExtendedBuiltIn(
    const AppConfig&,
    const std::wstring& act,
    const SelectionContext& ctx,
    const std::wstring& targetDir,
    int& outExitCode) {
    if (act == L"copy_file_contents") {
        outExitCode = DoCopyFileContents(ctx);
        return true;
    }
    if (act == L"copy_sha256") {
        outExitCode = DoCopyFileSha256(ctx);
        return true;
    }
    if (act == L"copy_tree_view") {
        outExitCode = DoCopyTreeView(targetDir);
        return true;
    }
    if (act == L"lock_file") {
        outExitCode = DoLockFile(ctx);
        return true;
    }
    if (act == L"lock_check") {
        outExitCode = DoLockCheck(ctx);
        return true;
    }
    if (act == L"search_clipboard") {
        outExitCode = DoSearchClipboard(targetDir);
        return true;
    }
    if (act == L"show_hidden_files") {
        outExitCode = DoSetHiddenFilesVisibility(true);
        return true;
    }
    if (act == L"hide_hidden_files") {
        outExitCode = DoSetHiddenFilesVisibility(false);
        return true;
    }
    if (act == L"restart_explorer") {
        outExitCode = DoRestartExplorer();
        return true;
    }
    if (act == L"clear_icon_cache") {
        outExitCode = DoClearIconCache();
        return true;
    }
    if (act == L"clear_print_queue") {
        outExitCode = DoClearPrintQueue(ctx, targetDir);
        return true;
    }
    if (act == L"flush_dns") {
        outExitCode = DoFlushDns();
        return true;
    }
    if (act == L"ip_renew") {
        outExitCode = DoIpRenew(ctx, targetDir);
        return true;
    }
    if (act == L"add_to_path") {
        outExitCode = DoAddToPath(ctx, targetDir);
        return true;
    }
    if (act == L"check_internet") {
        RunLivePingWindow(L"xMenuForge — Check for Internet", L"8.8.8.8", true);
        outExitCode = 0;
        return true;
    }
    if (act == L"ip_watcher") {
        std::wstring host;
        if (ShowDarkInputDialog(L"xMenuForge — IP Watcher", L"Enter IP address or hostname to monitor:", L"8.8.8.8", host)) {
            while (!host.empty() && host.front() == L' ') host.erase(host.begin());
            while (!host.empty() && host.back() == L' ') host.pop_back();
            if (!host.empty()) {
                RunLivePingWindow(L"xMenuForge — IP Watcher (" + host + L")", host, false);
            }
        }
        outExitCode = 0;
        return true;
    }
    if (act == L"wifi_passwords") {
        outExitCode = DoWifiPasswords(ctx, targetDir);
        return true;
    }
    if (act == L"flip_image") {
        outExitCode = DoTransformImages(ctx, Gdiplus::RotateNoneFlipX);
        return true;
    }
    if (act == L"rotate_image") {
        outExitCode = DoTransformImages(ctx, Gdiplus::Rotate90FlipNone);
        return true;
    }
    if (act == L"create_junction") {
        outExitCode = DoCreateJunction(ctx);
        return true;
    }
    if (act == L"mount_image") {
        outExitCode = DoVirtualDiskOp(ctx, targetDir, true);
        return true;
    }
    if (act == L"unmount_image") {
        outExitCode = DoVirtualDiskOp(ctx, targetDir, false);
        return true;
    }
    if (act == L"unzip_here") {
        outExitCode = DoUnzipHere(ctx);
        return true;
    }
    if (act == L"view_sqlite_db") {
        outExitCode = DoViewSqliteDb(ctx);
        return true;
    }
    if (act == L"directory_icon_tool" || act == L"unlock_files") {
        WCHAR hostBuf[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, hostBuf, MAX_PATH) == 0) {
            outExitCode = 1;
            return true;
        }
        PathRemoveFileSpecW(hostBuf);
        std::wstring toolExe = std::wstring(hostBuf) + (act == L"directory_icon_tool" ? L"\\DirectoryIconTool.exe" : L"\\UnlockFiles.exe");
        if (!fs::exists(toolExe)) {
            ShowDarkTextDialog(L"xMenuForge — Bundled Tool Missing",
                               L"Could not find bundled tool:\r\n" + toolExe);
            outExitCode = 1;
            return true;
        }
        std::wstring target = (act == L"directory_icon_tool")
            ? targetDir
            : (!ctx.paths.empty() ? ctx.paths[0] : targetDir);
        std::wstring params = target.empty() ? L"" : (L"\"" + target + L"\"");
        const wchar_t* verb = (act == L"unlock_files") ? L"runas" : L"open";
        AllowSetForegroundWindow(ASFW_ANY);
        HINSTANCE res = ShellExecuteW(
            nullptr,
            verb,
            toolExe.c_str(),
            params.empty() ? nullptr : params.c_str(),
            hostBuf,
            SW_SHOWNORMAL);
        outExitCode = reinterpret_cast<INT_PTR>(res) > 32 ? 0 : 1;
        return true;
    }

    // Native System Folder direct openers
    auto openKnownFolder = [](REFKNOWNFOLDERID id) -> int {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
            AllowSetForegroundWindow(ASFW_ANY);
            ShellExecuteW(nullptr, L"open", p, nullptr, nullptr, SW_SHOWNORMAL);
            CoTaskMemFree(p);
            return 0;
        }
        return 1;
    };
    if (act == L"sys_appdata_local") { outExitCode = openKnownFolder(FOLDERID_LocalAppData); return true; }
    if (act == L"sys_appdata_roaming") { outExitCode = openKnownFolder(FOLDERID_RoamingAppData); return true; }
    if (act == L"sys_programdata") { outExitCode = openKnownFolder(FOLDERID_ProgramData); return true; }
    if (act == L"sys_startmenu_user") { outExitCode = openKnownFolder(FOLDERID_StartMenu); return true; }
    if (act == L"sys_startmenu_all") { outExitCode = openKnownFolder(FOLDERID_CommonStartMenu); return true; }
    if (act == L"sys_startup") { outExitCode = openKnownFolder(FOLDERID_Startup); return true; }
    if (act == L"sys_temp") {
        WCHAR tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        AllowSetForegroundWindow(ASFW_ANY);
        ShellExecuteW(nullptr, L"open", tmp, nullptr, nullptr, SW_SHOWNORMAL);
        outExitCode = 0;
        return true;
    }
    if (act == L"sys_hosts") {
        WCHAR winDir[MAX_PATH]{};
        GetWindowsDirectoryW(winDir, MAX_PATH);
        std::wstring p = std::wstring(winDir) + L"\\System32\\drivers\\etc";
        AllowSetForegroundWindow(ASFW_ANY);
        ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        outExitCode = 0;
        return true;
    }
    return false;
}

} // namespace xmf::tools
