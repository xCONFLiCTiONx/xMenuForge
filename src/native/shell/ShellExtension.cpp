#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../common/Config.h"
#include "../common/FileTypes.h"
#include "../common/Theme.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

// Primary Slot 0: {7A4E9C10-5B2D-4F81-A310-9C6E2B410001}
// Additional Native Top-Level Slots 1..15: {7A4E9C10-5B2D-4F81-A310-9C6E2B410011} .. 001F
constexpr int kMaxRootSlots = 16;

constexpr CLSID CLSID_XMenuForgeRoot =
    {0x7a4e9c10, 0x5b2d, 0x4f81, {0xa3, 0x10, 0x9c, 0x6e, 0x2b, 0x41, 0x00, 0x01}};

// Classic Context Menu: {7A4E9C10-5B2D-4F81-A310-9C6E2B410002}
constexpr CLSID CLSID_XMenuForgeClassic =
    {0x7a4e9c10, 0x5b2d, 0x4f81, {0xa3, 0x10, 0x9c, 0x6e, 0x2b, 0x41, 0x00, 0x02}};

int MatchSlotClsid(REFCLSID clsid) {
    if (clsid == CLSID_XMenuForgeRoot) return 0;
    for (int slot = 1; slot < kMaxRootSlots; ++slot) {
        CLSID c = CLSID_XMenuForgeRoot;
        c.Data4[7] = static_cast<unsigned char>(0x10 + slot); // 0x11 .. 0x1F
        if (clsid == c) return slot;
    }
    return -1;
}

CLSID MakeSlotClsid(int slot) {
    if (slot == 0) return CLSID_XMenuForgeRoot;
    CLSID c = CLSID_XMenuForgeRoot;
    c.Data4[7] = static_cast<unsigned char>(0x10 + slot);
    return c;
}

HMODULE g_hModule = nullptr;
std::atomic_ulong g_objects{0};
std::atomic_ulong g_locks{0};

const std::wstring& GetModuleDir() {
    static const std::wstring cached = []() {
        WCHAR buf[MAX_PATH] = {};
        if (GetModuleFileNameW(g_hModule, buf, MAX_PATH) == 0) return std::wstring{};
        PathRemoveFileSpecW(buf);
        return std::wstring(buf);
    }();
    return cached;
}

// ============================================================================
// Precomputed immutable config snapshot (O(1) lookups, zero per-click sorting)
// ============================================================================

struct PrecomputedConfig {
    xmf::AppConfig config;
    bool singleRootMode = false;
    std::wstring resolvedRootIcon;
    std::vector<const xmf::MenuItem*> topItems;
    std::unordered_map<std::wstring, std::vector<const xmf::MenuItem*>> childrenByParent;
    std::unordered_set<std::wstring> parentsWithEnabledChildren;
    std::unordered_map<std::wstring, std::wstring> resolvedIcons;

    const std::vector<const xmf::MenuItem*>& GetChildren(const std::wstring& parentId) const {
        static const std::vector<const xmf::MenuItem*> kEmpty;
        auto it = childrenByParent.find(parentId);
        return it != childrenByParent.end() ? it->second : kEmpty;
    }

    bool HasEnabledChildren(const std::wstring& parentId) const {
        return parentsWithEnabledChildren.find(parentId) != parentsWithEnabledChildren.end();
    }

    const std::wstring& GetResolvedIcon(const std::wstring& spec) const {
        static const std::wstring kEmpty;
        if (spec.empty()) return kEmpty;
        auto it = resolvedIcons.find(spec);
        return it != resolvedIcons.end() ? it->second : kEmpty;
    }
};

std::shared_ptr<const PrecomputedConfig> BuildPrecomputedConfig(xmf::AppConfig&& raw) {
    auto pre = std::make_shared<PrecomputedConfig>();
    pre->config = std::move(raw);

    const auto& mode = pre->config.appearance.modernSubmenuMode;
    pre->singleRootMode = (mode == L"single" || mode == L"flatten" || mode == L"single_root" || mode == L"flyout");

    for (const auto& it : pre->config.items) {
        if (!it.enabled) continue;
        pre->childrenByParent[it.parentId].push_back(&it);
        if (it.kind != xmf::ItemKind::Separator) {
            if (it.parentId.empty()) {
                pre->topItems.push_back(&it);
            } else {
                pre->parentsWithEnabledChildren.insert(it.parentId);
            }
        }
    }

    auto byOrder = [](const xmf::MenuItem* a, const xmf::MenuItem* b) {
        return a->order < b->order;
    };
    std::stable_sort(pre->topItems.begin(), pre->topItems.end(), byOrder);
    for (auto& [_, kids] : pre->childrenByParent) {
        std::stable_sort(kids.begin(), kids.end(), byOrder);
    }

    // Resolve all icon paths once per config reload so GetIcon() is lock-free and disk-free
    if (pre->config.appearance.showIcons) {
        auto resolveOnce = [&](const std::wstring& spec) {
            if (spec.empty()) return;
            if (pre->resolvedIcons.find(spec) == pre->resolvedIcons.end()) {
                pre->resolvedIcons.emplace(spec, xmf::ResolveIconPath(spec, pre->config.appearance, g_hModule));
            }
        };
        resolveOnce(pre->config.appearance.rootMenuIcon);
        pre->resolvedRootIcon = pre->GetResolvedIcon(pre->config.appearance.rootMenuIcon);
        for (const auto& it : pre->config.items) {
            if (it.enabled && !it.icon.empty()) {
                resolveOnce(it.icon);
            }
        }
    }

    return pre;
}

struct CachedConfigState {
    std::mutex mtx;
    FILETIME lastWrite{};
    DWORD lastSize = 0;
    ULONGLONG lastStatTick = 0;
    bool lastSystemDark = true;
    std::shared_ptr<const PrecomputedConfig> precomputed;
};

CachedConfigState& ConfigCache() {
    static CachedConfigState state;
    return state;
}

std::shared_ptr<const PrecomputedConfig> GetCachedConfig() {
    auto& st = ConfigCache();
    std::lock_guard<std::mutex> lock(st.mtx);

    ULONGLONG now = GetTickCount64();
    // Avoid stat'ing config.json 16 times within the same right-click burst (250ms window)
    if (st.precomputed && (now - st.lastStatTick) < 250) {
        return st.precomputed;
    }

    st.lastStatTick = now;
    const std::wstring& path = xmf::GetConfigPath();
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    bool needReload = !st.precomputed;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        if (!st.precomputed ||
            fad.ftLastWriteTime.dwLowDateTime != st.lastWrite.dwLowDateTime ||
            fad.ftLastWriteTime.dwHighDateTime != st.lastWrite.dwHighDateTime ||
            fad.nFileSizeLow != st.lastSize) {
            st.lastWrite = fad.ftLastWriteTime;
            st.lastSize = fad.nFileSizeLow;
            needReload = true;
        }
    }

    if (!needReload && st.precomputed->config.appearance.iconTheme == L"auto") {
        bool sysDark = xmf::theme::IsSystemDarkMode();
        if (sysDark != st.lastSystemDark) {
            st.lastSystemDark = sysDark;
            needReload = true;
        }
    }

    if (needReload) {
        st.lastSystemDark = xmf::theme::IsSystemDarkMode();
        st.precomputed = BuildPrecomputedConfig(xmf::LoadConfig());
    }

    return st.precomputed;
}

// ============================================================================
// Modifier Snapshot & Fast Lazy Selection Probe
// ============================================================================

struct ModifierSnapshot {
    bool ctrl = false;
    bool alt = false;

    static ModifierSnapshot Capture() {
        ModifierSnapshot m;
        m.ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        m.alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        return m;
    }

    ModifierSnapshot WithCurrent() const {
        ModifierSnapshot m;
        m.ctrl = ctrl || ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
        m.alt = alt || ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
        return m;
    }

    void ApplyTo(xmf::SelectionContext& ctx) const {
        ctx.ctrlHeld = ctrl || ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
        ctx.altHeld = alt || ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
    }
};

bool MatchesModifierKeyFast(const xmf::MenuItem& item, const ModifierSnapshot& mod) {
    const std::wstring& key = item.rules.modifierKey;
    if (key.empty() || key == L"none") return true;
    if (key == L"ctrl") return mod.ctrl;
    if (key == L"alt") return mod.alt;
    if (key == L"ctrl_alt") return mod.ctrl && mod.alt;
    return true;
}

// Lightweight probe for GetState(): avoids COM folder-view queries on background
// clicks, uses in-memory SFGAO_FOLDER instead of disk GetFileAttributesW, and only
// extracts file paths/extensions if an item actually has extension/category rules.
class SelectionProbe {
public:
    SelectionProbe(IShellItemArray* items, const ModifierSnapshot& mod)
        : items_(items), mod_(mod.WithCurrent()) {
        if (items_) {
            if (SUCCEEDED(items_->GetCount(&count_)) && count_ > 0) {
                isBackground_ = false;
                IShellItem* first = nullptr;
                if (SUCCEEDED(items_->GetItemAt(0, &first)) && first) {
                    SFGAOF sfgao = 0;
                    if (SUCCEEDED(first->GetAttributes(SFGAO_FOLDER, &sfgao))) {
                        isFolder_ = (sfgao & SFGAO_FOLDER) != 0;
                    }
                    first->Release();
                }
            } else {
                count_ = 0;
                isBackground_ = true;
            }
        } else {
            count_ = 0;
            isBackground_ = true;
        }
    }

    const ModifierSnapshot& Modifiers() const { return mod_; }
    bool IsBackground() const { return isBackground_; }
    bool IsFolder() const { return isFolder_; }
    DWORD Count() const { return count_; }

    const std::vector<std::wstring>& Extensions() {
        EnsureExtensionsLoaded();
        return extensions_;
    }

    const std::vector<std::wstring>& Categories() {
        EnsureCategoriesLoaded();
        return categories_;
    }

private:
    void EnsureExtensionsLoaded() {
        if (extensionsLoaded_) return;
        extensionsLoaded_ = true;
        if (!items_ || count_ == 0) return;
        extensions_.reserve(count_);
        for (DWORD i = 0; i < count_; ++i) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(items_->GetItemAt(i, &item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    extensions_.push_back(xmf::NormalizeExtension(path));
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
    }

    void EnsureCategoriesLoaded() {
        if (categoriesLoaded_) return;
        categoriesLoaded_ = true;
        EnsureExtensionsLoaded();
        categories_.reserve(extensions_.size());
        for (const auto& ext : extensions_) {
            categories_.push_back(xmf::GetFileCategoryForExtension(ext));
        }
    }

    IShellItemArray* items_ = nullptr;
    ModifierSnapshot mod_;
    DWORD count_ = 0;
    bool isBackground_ = true;
    bool isFolder_ = false;
    bool extensionsLoaded_ = false;
    bool categoriesLoaded_ = false;
    std::vector<std::wstring> extensions_;
    std::vector<std::wstring> categories_;
};

bool MatchesProbe(const xmf::MenuItem& item, SelectionProbe& probe) {
    if (!item.enabled) return false;
    if (item.kind == xmf::ItemKind::Separator) return true;
    if (!MatchesModifierKeyFast(item, probe.Modifiers())) return false;
    if (item.kind == xmf::ItemKind::Category) return true;

    if (item.builtIn && item.builtInAction == L"settings") {
        return true;
    }

    if (probe.IsBackground()) {
        return item.rules.showOnBackground;
    }

    if (!item.rules.allowMultiSelect && probe.Count() > 1) {
        return false;
    }

    if (probe.IsFolder()) {
        return item.rules.showOnFolders;
    }

    if (!item.rules.showOnFiles) return false;

    if (!item.rules.extensions.empty()) {
        const auto& exts = probe.Extensions();
        for (const auto& ext : exts) {
            bool found = false;
            for (const auto& allowed : item.rules.extensions) {
                if (_wcsicmp(ext.c_str(), allowed.c_str()) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found) return false;
        }
    }

    if (!item.rules.fileCategories.empty()) {
        const auto& cats = probe.Categories();
        for (const auto& cat : cats) {
            bool found = false;
            for (const auto& allowed : item.rules.fileCategories) {
                if (_wcsicmp(cat.c_str(), allowed.c_str()) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found) return false;
        }
    }

    return true;
}

bool HasAnyVisibleCommandFast(const PrecomputedConfig& pre, const std::wstring& parentId, SelectionProbe& probe) {
    for (const auto* item : pre.GetChildren(parentId)) {
        if (item->kind == xmf::ItemKind::Command) {
            if (MatchesProbe(*item, probe)) return true;
        } else if (item->kind == xmf::ItemKind::Category) {
            if (MatchesModifierKeyFast(*item, probe.Modifiers()) && HasAnyVisibleCommandFast(pre, item->id, probe)) {
                return true;
            }
        }
    }
    return false;
}

bool HasAnyVisibleCommandCtx(const PrecomputedConfig& pre, const std::wstring& parentId, const xmf::SelectionContext& ctx) {
    for (const auto* item : pre.GetChildren(parentId)) {
        if (item->kind == xmf::ItemKind::Command) {
            if (xmf::MatchesContext(*item, ctx)) return true;
        } else if (item->kind == xmf::ItemKind::Category) {
            if (xmf::MatchesContext(*item, ctx) && HasAnyVisibleCommandCtx(pre, item->id, ctx)) {
                return true;
            }
        }
    }
    return false;
}

std::vector<const xmf::MenuItem*> GetVisibleChildrenFast(const PrecomputedConfig& pre, const std::wstring& parentId, const xmf::SelectionContext& ctx) {
    const auto& kids = pre.GetChildren(parentId);
    std::vector<const xmf::MenuItem*> cleaned;
    cleaned.reserve(kids.size());

    for (const auto* item : kids) {
        if (item->kind == xmf::ItemKind::Separator) {
            if (cleaned.empty() || cleaned.back()->kind == xmf::ItemKind::Separator) continue;
            cleaned.push_back(item);
        } else if (item->kind == xmf::ItemKind::Command) {
            if (xmf::MatchesContext(*item, ctx)) cleaned.push_back(item);
        } else if (item->kind == xmf::ItemKind::Category) {
            if (xmf::MatchesContext(*item, ctx) && HasAnyVisibleCommandCtx(pre, item->id, ctx)) {
                cleaned.push_back(item);
            }
        }
    }
    while (!cleaned.empty() && cleaned.back()->kind == xmf::ItemKind::Separator) {
        cleaned.pop_back();
    }
    return cleaned;
}

// Full context extraction (used only on Invoke)
xmf::SelectionContext ExtractContext(IShellItemArray* items, IUnknown* site) {
    xmf::SelectionContext ctx;
    if (items) {
        DWORD count = 0;
        if (SUCCEEDED(items->GetCount(&count)) && count > 0) {
            ctx.paths.reserve(count);
            for (DWORD i = 0; i < count; ++i) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(items->GetItemAt(i, &item)) && item) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                        ctx.paths.emplace_back(path);
                        CoTaskMemFree(path);
                    }
                    item->Release();
                }
            }
        }
    }

    if (ctx.paths.empty()) {
        ctx.isBackground = true;
        if (site) {
            IServiceProvider* sp = nullptr;
            if (SUCCEEDED(site->QueryInterface(IID_PPV_ARGS(&sp))) && sp) {
                IShellBrowser* sb = nullptr;
                if (SUCCEEDED(sp->QueryService(SID_SShellBrowser, IID_PPV_ARGS(&sb))) && sb) {
                    IShellView* sv = nullptr;
                    if (SUCCEEDED(sb->QueryActiveShellView(&sv)) && sv) {
                        IFolderView* fv = nullptr;
                        if (SUCCEEDED(sv->QueryInterface(IID_PPV_ARGS(&fv))) && fv) {
                            IShellItem* folder = nullptr;
                            if (SUCCEEDED(fv->GetFolder(IID_PPV_ARGS(&folder))) && folder) {
                                PWSTR path = nullptr;
                                if (SUCCEEDED(folder->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                                    ctx.paths.emplace_back(path);
                                    CoTaskMemFree(path);
                                }
                                folder->Release();
                            }
                            fv->Release();
                        }
                        sv->Release();
                    }
                    sb->Release();
                }
                sp->Release();
            }
        }
    } else {
        DWORD attrs = GetFileAttributesW(ctx.paths[0].c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES) {
            ctx.isFolder = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
        }
    }
    return ctx;
}

std::wstring WriteTargetsTempFile(const std::vector<std::wstring>& paths) {
    WCHAR tempDir[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return {};
    static std::atomic_ulong seq{0};
    std::wstring filePath = std::wstring(tempDir) + L"xmf_targets_" +
                            std::to_wstring(GetCurrentProcessId()) + L"_" +
                            std::to_wstring(GetTickCount64()) + L"_" +
                            std::to_wstring(++seq) + L".txt";
    std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return {};
    for (const auto& p : paths) {
        ofs << xmf::WideToUtf8(p) << "\n";
    }
    ofs.close();
    return filePath;
}

void LaunchHost(const std::wstring& modeFlag, const std::wstring& itemId, const xmf::SelectionContext& ctx) {
    const std::wstring& modDir = GetModuleDir();
    std::wstring hostExe = modDir + L"\\xMenuForge.Host.exe";
    if (GetFileAttributesW(hostExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        xmf::AppendDiagnosticLog(L"ERROR", L"xMenuForge.Host.exe not found at: " + hostExe);
        return;
    }

    std::wstring targetsFile = WriteTargetsTempFile(ctx.paths);
    std::wstring cmdLine = L"\"" + hostExe + L"\" " + modeFlag + L" \"" + itemId + L"\"";
    if (!targetsFile.empty()) {
        cmdLine += L" --targets-file \"" + targetsFile + L"\"";
    }
    if (ctx.isBackground) cmdLine += L" --background";
    if (ctx.isFolder) cmdLine += L" --folder";
    if (ctx.ctrlHeld) cmdLine += L" --ctrl";
    if (ctx.altHeld) cmdLine += L" --alt";

    POINT pt{};
    if (GetCursorPos(&pt)) {
        cmdLine += L" --x " + std::to_wstring(pt.x) + L" --y " + std::to_wstring(pt.y);
    }

    AllowSetForegroundWindow(ASFW_ANY);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    if (CreateProcessW(
            hostExe.c_str(),
            mutableCmd.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            modDir.c_str(),
            &si,
            &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        xmf::AppendDiagnosticLog(L"ERROR", L"Failed to launch xMenuForge.Host.exe (error " + std::to_wstring(GetLastError()) + L")");
    }
}

// ============================================================================
// Installed Editor Discovery (10-min cache + async stale refresh)
// ============================================================================

struct EditorCacheState {
    std::mutex mtx;
    ULONGLONG lastScanTick = 0;
    std::atomic<bool> refreshInFlight{false};
    std::vector<std::pair<std::wstring, std::wstring>> editors;
};

EditorCacheState& EditorCache() {
    static EditorCacheState st;
    return st;
}

std::vector<std::pair<std::wstring, std::wstring>> ScanInstalledEditorsSync() {
    std::vector<std::pair<std::wstring, std::wstring>> editors;
    auto addEditor = [&](const std::wstring& name, const std::wstring& exe) {
        if (exe.empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        const wchar_t* newFile = PathFindFileNameW(exe.c_str());
        for (const auto& e : editors) {
            if (_wcsicmp(e.second.c_str(), exe.c_str()) == 0 ||
                _wcsicmp(e.first.c_str(), name.c_str()) == 0 ||
                _wcsicmp(PathFindFileNameW(e.second.c_str()), newFile) == 0) {
                return;
            }
        }
        editors.emplace_back(name, exe);
    };

    const std::pair<const wchar_t*, const wchar_t*> common[] = {
        {L"Visual Studio Code", L"code.exe"},
        {L"Notepad++", L"notepad++.exe"},
        {L"Sublime Text", L"sublime_text.exe"},
        {L"Cursor", L"cursor.exe"},
    };
    for (const auto& [name, exeName] : common) {
        WCHAR buf[MAX_PATH] = {};
        DWORD sz = MAX_PATH;
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_INIT_BYEXENAME, ASSOCSTR_EXECUTABLE, exeName, nullptr, buf, &sz))) {
            addEditor(name, buf);
        } else if (SearchPathW(nullptr, exeName, nullptr, MAX_PATH, buf, nullptr) > 0) {
            addEditor(name, buf);
        }
    }

    IEnumAssocHandlers* pEnum = nullptr;
    if (SUCCEEDED(SHAssocEnumHandlers(L".txt", ASSOC_FILTER_RECOMMENDED, &pEnum)) && pEnum) {
        IAssocHandler* h = nullptr;
        ULONG fetched = 0;
        while (pEnum->Next(1, &h, &fetched) == S_OK && fetched == 1) {
            LPWSTR uiName = nullptr;
            LPWSTR rawPath = nullptr;
            if (SUCCEEDED(h->GetUIName(&uiName)) && SUCCEEDED(h->GetName(&rawPath))) {
                if (GetFileAttributesW(rawPath) != INVALID_FILE_ATTRIBUTES) {
                    addEditor(uiName, rawPath);
                } else {
                    WCHAR resolved[MAX_PATH] = {};
                    DWORD sz = MAX_PATH;
                    if (SUCCEEDED(AssocQueryStringW(ASSOCF_INIT_BYEXENAME, ASSOCSTR_EXECUTABLE, rawPath, nullptr, resolved, &sz))) {
                        addEditor(uiName, resolved);
                    }
                }
            }
            if (uiName) CoTaskMemFree(uiName);
            if (rawPath) CoTaskMemFree(rawPath);
            h->Release();
        }
        pEnum->Release();
    }

    WCHAR sysDir[MAX_PATH] = {};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    addEditor(L"Notepad", std::wstring(sysDir) + L"\\notepad.exe");
    return editors;
}

DWORD WINAPI EditorRefreshThreadProc(LPVOID param) {
    HMODULE hModPin = static_cast<HMODULE>(param);
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    auto fresh = ScanInstalledEditorsSync();
    {
        auto& st = EditorCache();
        std::lock_guard<std::mutex> lock(st.mtx);
        st.editors = std::move(fresh);
        st.lastScanTick = GetTickCount64();
        st.refreshInFlight.store(false, std::memory_order_release);
    }
    if (SUCCEEDED(hrCom)) CoUninitialize();
    if (hModPin) {
        FreeLibraryAndExitThread(hModPin, 0);
    }
    return 0;
}

std::vector<std::pair<std::wstring, std::wstring>> DiscoverInstalledEditors() {
    constexpr ULONGLONG kEditorCacheTtlMs = 600000; // 10 minutes
    auto& st = EditorCache();
    {
        std::lock_guard<std::mutex> lock(st.mtx);
        if (!st.editors.empty()) {
            ULONGLONG age = GetTickCount64() - st.lastScanTick;
            if (age >= kEditorCacheTtlMs && !st.refreshInFlight.exchange(true, std::memory_order_acq_rel)) {
                HMODULE hPin = nullptr;
                if (GetModuleHandleExW(
                        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                        reinterpret_cast<LPCWSTR>(&EditorRefreshThreadProc),
                        &hPin)) {
                    HANDLE hThread = CreateThread(nullptr, 0, EditorRefreshThreadProc, hPin, 0, nullptr);
                    if (hThread) {
                        CloseHandle(hThread);
                    } else {
                        FreeLibrary(hPin);
                        st.refreshInFlight.store(false, std::memory_order_release);
                    }
                } else {
                    st.refreshInFlight.store(false, std::memory_order_release);
                }
            }
            return st.editors;
        }
    }

    // First-ever scan in this Explorer process
    auto fresh = ScanInstalledEditorsSync();
    {
        std::lock_guard<std::mutex> lock(st.mtx);
        st.editors = fresh;
        st.lastScanTick = GetTickCount64();
    }
    return fresh;
}

// ============================================================================
// Modern Windows 11 Context Menu (IExplorerCommand)
// ============================================================================

struct LeafSpec {
    std::wstring title;
    std::wstring iconPath;
    std::wstring editorExePath;
    const xmf::MenuItem* item = nullptr; // Points into precomputed config (kept alive by shared_ptr)
    bool separatorBefore = false;
    bool isDirectEditor = false;
    ModifierSnapshot modifiers;
};

class LeafCommand final : public IExplorerCommand, public IObjectWithSite {
public:
    LeafCommand(LeafSpec spec, std::shared_ptr<const PrecomputedConfig> cfg)
        : spec_(std::move(spec)), cfg_(std::move(cfg)) {
        ++g_objects;
    }
    ~LeafCommand() {
        if (site_) site_->Release();
        --g_objects;
    }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IExplorerCommand) {
            *out = static_cast<IExplorerCommand*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == IID_IObjectWithSite) {
            *out = static_cast<IObjectWithSite*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    IFACEMETHODIMP GetTitle(IShellItemArray*, LPWSTR* name) override {
        if (!name) return E_POINTER;
        return SHStrDupW(spec_.title.c_str(), name);
    }
    IFACEMETHODIMP GetIcon(IShellItemArray*, LPWSTR* icon) override {
        if (!icon) return E_POINTER;
        if (!cfg_->config.appearance.showIcons || spec_.iconPath.empty()) {
            *icon = nullptr;
            return E_NOTIMPL;
        }
        return SHStrDupW(spec_.iconPath.c_str(), icon);
    }
    IFACEMETHODIMP GetToolTip(IShellItemArray*, LPWSTR* tip) override {
        if (!tip) return E_POINTER;
        if (!spec_.item || spec_.item->description.empty()) {
            *tip = nullptr;
            return E_NOTIMPL;
        }
        return SHStrDupW(spec_.item->description.c_str(), tip);
    }
    IFACEMETHODIMP GetCanonicalName(GUID* guid) override {
        if (!guid) return E_POINTER;
        *guid = GUID_NULL;
        return E_NOTIMPL;
    }
    IFACEMETHODIMP GetState(IShellItemArray* items, BOOL, EXPCMDSTATE* state) override {
        if (!state) return E_POINTER;
        if (spec_.isDirectEditor) {
            *state = ECS_ENABLED;
            return S_OK;
        }
        if (!spec_.item) {
            *state = ECS_HIDDEN;
            return S_OK;
        }
        // Fast-path modifier check before touching COM IShellItemArray
        ModifierSnapshot mod = spec_.modifiers.WithCurrent();
        if (!MatchesModifierKeyFast(*spec_.item, mod)) {
            *state = ECS_HIDDEN;
            return S_OK;
        }
        SelectionProbe probe(items, mod);
        *state = MatchesProbe(*spec_.item, probe) ? ECS_ENABLED : ECS_HIDDEN;
        return S_OK;
    }
    IFACEMETHODIMP Invoke(IShellItemArray* items, IBindCtx*) override {
        xmf::SelectionContext ctx = ExtractContext(items, site_);
        spec_.modifiers.ApplyTo(ctx);
        if (spec_.isDirectEditor && !spec_.editorExePath.empty()) {
            LaunchHost(L"--open-editor", spec_.editorExePath, ctx);
        } else if (spec_.item) {
            LaunchHost(L"--invoke", spec_.item->id, ctx);
        }
        return S_OK;
    }
    IFACEMETHODIMP GetFlags(EXPCMDFLAGS* flags) override {
        if (!flags) return E_POINTER;
        *flags = spec_.separatorBefore ? ECF_SEPARATORBEFORE : ECF_DEFAULT;
        return S_OK;
    }
    IFACEMETHODIMP EnumSubCommands(IEnumExplorerCommand** commands) override {
        if (!commands) return E_POINTER;
        *commands = nullptr;
        return E_NOTIMPL;
    }

    IFACEMETHODIMP SetSite(IUnknown* pUnkSite) override {
        if (site_) site_->Release();
        site_ = pUnkSite;
        if (site_) site_->AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetSite(REFIID riid, void** ppvSite) override {
        if (!ppvSite) return E_POINTER;
        *ppvSite = nullptr;
        return site_ ? site_->QueryInterface(riid, ppvSite) : E_FAIL;
    }

private:
    std::atomic_ulong refs_{1};
    LeafSpec spec_;
    std::shared_ptr<const PrecomputedConfig> cfg_;
    IUnknown* site_ = nullptr;
};

class CommandEnumerator final : public IEnumExplorerCommand {
public:
    explicit CommandEnumerator(std::vector<IExplorerCommand*> items) : items_(std::move(items)) { ++g_objects; }
    ~CommandEnumerator() {
        for (auto* p : items_) {
            if (p) p->Release();
        }
        --g_objects;
    }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IEnumExplorerCommand) {
            *out = static_cast<IEnumExplorerCommand*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    IFACEMETHODIMP Next(ULONG celt, IExplorerCommand** rgelt, ULONG* pceltFetched) override {
        if (!rgelt) return E_POINTER;
        ULONG n = 0;
        while (n < celt && index_ < items_.size()) {
            rgelt[n] = items_[index_++];
            rgelt[n]->AddRef();
            ++n;
        }
        if (pceltFetched) *pceltFetched = n;
        return n == celt ? S_OK : S_FALSE;
    }
    IFACEMETHODIMP Skip(ULONG celt) override {
        size_t rem = items_.size() - index_;
        size_t n = celt < rem ? celt : rem;
        index_ += n;
        return n == celt ? S_OK : S_FALSE;
    }
    IFACEMETHODIMP Reset() override {
        index_ = 0;
        return S_OK;
    }
    IFACEMETHODIMP Clone(IEnumExplorerCommand** ppenum) override {
        if (!ppenum) return E_POINTER;
        std::vector<IExplorerCommand*> copy = items_;
        for (auto* p : copy) p->AddRef();
        auto* e = new (std::nothrow) CommandEnumerator(std::move(copy));
        if (!e) {
            for (auto* p : copy) p->Release();
            return E_OUTOFMEMORY;
        }
        e->index_ = index_;
        *ppenum = e;
        return S_OK;
    }

private:
    std::atomic_ulong refs_{1};
    std::vector<IExplorerCommand*> items_;
    size_t index_ = 0;
};

class SlotCommand final : public IExplorerCommand, public IObjectWithSite {
public:
    explicit SlotCommand(int slotIndex)
        : slotIndex_(slotIndex), modifiers_(ModifierSnapshot::Capture()) {
        ++g_objects;
    }
    ~SlotCommand() {
        if (site_) site_->Release();
        --g_objects;
    }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IExplorerCommand) {
            *out = static_cast<IExplorerCommand*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == IID_IObjectWithSite) {
            *out = static_cast<IObjectWithSite*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    IFACEMETHODIMP GetTitle(IShellItemArray*, LPWSTR* name) override {
        if (!name) return E_POINTER;
        EnsureLoaded();
        if (cfg_->singleRootMode) {
            const auto& t = cfg_->config.appearance.rootMenuTitle;
            return SHStrDupW(t.empty() ? L"xMenuForge" : t.c_str(), name);
        }
        if (isOverflowSlot_) {
            const auto& t = cfg_->config.appearance.rootMenuTitle;
            std::wstring title = t.empty() ? L"xMenuForge" : (t + L" More");
            return SHStrDupW(title.c_str(), name);
        }
        if (boundItem_) {
            return SHStrDupW(boundItem_->title.c_str(), name);
        }
        return SHStrDupW(L"xMenuForge", name);
    }

    IFACEMETHODIMP GetIcon(IShellItemArray*, LPWSTR* icon) override {
        if (!icon) return E_POINTER;
        EnsureLoaded();
        if (!cfg_->config.appearance.showIcons) {
            *icon = nullptr;
            return E_NOTIMPL;
        }
        const std::wstring* resolved = &cfg_->resolvedRootIcon;
        if (!cfg_->singleRootMode && !isOverflowSlot_ && boundItem_ && !boundItem_->icon.empty()) {
            resolved = &cfg_->GetResolvedIcon(boundItem_->icon);
        }
        if (resolved->empty()) {
            *icon = nullptr;
            return E_NOTIMPL;
        }
        return SHStrDupW(resolved->c_str(), icon);
    }

    IFACEMETHODIMP GetToolTip(IShellItemArray*, LPWSTR* tip) override {
        if (!tip) return E_POINTER;
        EnsureLoaded();
        if (!cfg_->singleRootMode && !isOverflowSlot_ && boundItem_ && !boundItem_->description.empty()) {
            return SHStrDupW(boundItem_->description.c_str(), tip);
        }
        return SHStrDupW(L"xMenuForge", tip);
    }

    IFACEMETHODIMP GetCanonicalName(GUID* guid) override {
        if (!guid) return E_POINTER;
        *guid = MakeSlotClsid(slotIndex_);
        return S_OK;
    }

    IFACEMETHODIMP GetState(IShellItemArray* items, BOOL, EXPCMDSTATE* state) override {
        if (!state) return E_POINTER;
        EnsureLoaded();
        if (!cfg_->config.integrations.modernContextMenuEnabled) {
            *state = ECS_HIDDEN;
            return S_OK;
        }

        if (cfg_->singleRootMode) {
            if (slotIndex_ != 0) {
                *state = ECS_HIDDEN;
                return S_OK;
            }
            SelectionProbe probe(items, modifiers_);
            *state = HasAnyVisibleCommandFast(*cfg_, L"", probe) ? ECS_ENABLED : ECS_HIDDEN;
            return S_OK;
        }

        // Direct Root mode
        if (isOverflowSlot_) {
            SelectionProbe probe(items, modifiers_);
            bool any = false;
            const auto& topItems = cfg_->topItems;
            for (size_t i = kMaxRootSlots - 1; i < topItems.size(); ++i) {
                const auto* it = topItems[i];
                if (it->kind == xmf::ItemKind::Category) {
                    if (MatchesModifierKeyFast(*it, probe.Modifiers()) && HasAnyVisibleCommandFast(*cfg_, it->id, probe)) {
                        any = true;
                        break;
                    }
                } else if (MatchesProbe(*it, probe)) {
                    any = true;
                    break;
                }
            }
            *state = any ? ECS_ENABLED : ECS_HIDDEN;
            return S_OK;
        }

        if (!boundItem_) {
            *state = ECS_HIDDEN;
            return S_OK;
        }

        // Fast-path modifier key check before touching COM IShellItemArray!
        ModifierSnapshot mod = modifiers_.WithCurrent();
        if (!MatchesModifierKeyFast(*boundItem_, mod)) {
            *state = ECS_HIDDEN;
            return S_OK;
        }

        SelectionProbe probe(items, mod);
        if (boundItem_->kind == xmf::ItemKind::Category) {
            *state = HasAnyVisibleCommandFast(*cfg_, boundItem_->id, probe) ? ECS_ENABLED : ECS_HIDDEN;
        } else if (cfg_->HasEnabledChildren(boundItem_->id)) {
            bool vis = MatchesProbe(*boundItem_, probe) || HasAnyVisibleCommandFast(*cfg_, boundItem_->id, probe);
            *state = vis ? ECS_ENABLED : ECS_HIDDEN;
        } else {
            *state = MatchesProbe(*boundItem_, probe) ? ECS_ENABLED : ECS_HIDDEN;
        }
        return S_OK;
    }

    IFACEMETHODIMP Invoke(IShellItemArray* items, IBindCtx*) override {
        EnsureLoaded();
        if (!cfg_->singleRootMode && !isOverflowSlot_ && boundItem_ && boundItem_->kind == xmf::ItemKind::Command) {
            xmf::SelectionContext ctx = ExtractContext(items, site_);
            modifiers_.ApplyTo(ctx);
            LaunchHost(L"--invoke", boundItem_->id, ctx);
        }
        return S_OK;
    }

    IFACEMETHODIMP GetFlags(EXPCMDFLAGS* flags) override {
        if (!flags) return E_POINTER;
        EnsureLoaded();
        if (cfg_->singleRootMode) {
            *flags = (slotIndex_ == 0) ? ECF_HASSUBCOMMANDS : ECF_DEFAULT;
            return S_OK;
        }
        if (isOverflowSlot_) {
            *flags = ECF_HASSUBCOMMANDS;
            return S_OK;
        }
        if (boundItem_ && (boundItem_->kind == xmf::ItemKind::Category ||
                           (boundItem_->builtIn && boundItem_->builtInAction == L"edit_with"))) {
            *flags = ECF_HASSUBCOMMANDS;
            return S_OK;
        }
        if (boundItem_ && boundItem_->kind == xmf::ItemKind::Command && cfg_->HasEnabledChildren(boundItem_->id)) {
            *flags = static_cast<EXPCMDFLAGS>(ECF_HASSUBCOMMANDS | ECF_HASSPLITBUTTON);
            return S_OK;
        }
        *flags = ECF_DEFAULT;
        return S_OK;
    }

    IFACEMETHODIMP EnumSubCommands(IEnumExplorerCommand** commands) override {
        if (!commands) return E_POINTER;
        *commands = nullptr;
        EnsureLoaded();

        std::vector<IExplorerCommand*> built;
        bool pendingSeparator = false;

        auto pushLeaf = [&](const xmf::MenuItem& item, const std::wstring& prefix) {
            LeafSpec spec;
            spec.title = prefix.empty() ? item.title : (prefix + item.title);
            spec.iconPath = cfg_->GetResolvedIcon(item.icon);
            spec.item = &item;
            spec.separatorBefore = pendingSeparator && !built.empty();
            spec.modifiers = modifiers_;
            pendingSeparator = false;

            auto* cmd = new (std::nothrow) LeafCommand(std::move(spec), cfg_);
            if (cmd) {
                if (site_) cmd->SetSite(site_);
                built.push_back(cmd);
            }
        };

        auto flattenChildren = [&](const std::wstring& parentId, const std::wstring& prefix, auto& self) -> void {
            const auto& kids = cfg_->GetChildren(parentId);
            for (const auto* k : kids) {
                if (k->kind == xmf::ItemKind::Separator) {
                    pendingSeparator = true;
                } else if (k->kind == xmf::ItemKind::Category) {
                    pendingSeparator = true;
                    self(k->id, prefix + k->title + L" / ", self);
                    pendingSeparator = true;
                } else {
                    pushLeaf(*k, prefix);
                }
            }
        };

        if (cfg_->singleRootMode) {
            if (slotIndex_ != 0) return E_NOTIMPL;
            flattenChildren(L"", L"", flattenChildren);
        } else if (isOverflowSlot_) {
            const auto& topItems = cfg_->topItems;
            for (size_t i = kMaxRootSlots - 1; i < topItems.size(); ++i) {
                const auto* it = topItems[i];
                if (it->kind == xmf::ItemKind::Category) {
                    pendingSeparator = true;
                    flattenChildren(it->id, it->title + L" / ", flattenChildren);
                    pendingSeparator = true;
                } else {
                    pushLeaf(*it, L"");
                }
            }
        } else if (boundItem_ && boundItem_->builtIn && boundItem_->builtInAction == L"edit_with") {
            auto editors = DiscoverInstalledEditors();
            built.reserve(editors.size());
            for (const auto& [edName, edExe] : editors) {
                LeafSpec spec;
                spec.title = edName;
                spec.iconPath = edExe + L",0";
                spec.isDirectEditor = true;
                spec.editorExePath = edExe;
                spec.modifiers = modifiers_;
                auto* cmd = new (std::nothrow) LeafCommand(std::move(spec), cfg_);
                if (cmd) {
                    if (site_) cmd->SetSite(site_);
                    built.push_back(cmd);
                }
            }
        } else if (boundItem_ && boundItem_->kind == xmf::ItemKind::Category) {
            flattenChildren(boundItem_->id, L"", flattenChildren);
        } else if (boundItem_ && boundItem_->kind == xmf::ItemKind::Command && cfg_->HasEnabledChildren(boundItem_->id)) {
            pushLeaf(*boundItem_, L"");
            pendingSeparator = true;
            flattenChildren(boundItem_->id, L"", flattenChildren);
        } else {
            return E_NOTIMPL;
        }

        auto* enumerator = new (std::nothrow) CommandEnumerator(std::move(built));
        if (!enumerator) {
            for (auto* p : built) p->Release();
            return E_OUTOFMEMORY;
        }
        *commands = enumerator;
        return S_OK;
    }

    IFACEMETHODIMP SetSite(IUnknown* pUnkSite) override {
        if (site_) site_->Release();
        site_ = pUnkSite;
        if (site_) site_->AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetSite(REFIID riid, void** ppvSite) override {
        if (!ppvSite) return E_POINTER;
        *ppvSite = nullptr;
        return site_ ? site_->QueryInterface(riid, ppvSite) : E_FAIL;
    }

private:
    void EnsureLoaded() {
        if (loaded_) return;
        cfg_ = GetCachedConfig();
        loaded_ = true;

        const auto& topItems = cfg_->topItems;
        if (topItems.size() > static_cast<size_t>(kMaxRootSlots) && slotIndex_ == kMaxRootSlots - 1) {
            isOverflowSlot_ = true;
            boundItem_ = nullptr;
        } else if (static_cast<size_t>(slotIndex_) < topItems.size()) {
            boundItem_ = topItems[slotIndex_];
        } else {
            boundItem_ = nullptr;
        }
    }

    std::atomic_ulong refs_{1};
    int slotIndex_ = 0;
    IUnknown* site_ = nullptr;
    std::shared_ptr<const PrecomputedConfig> cfg_;
    bool loaded_ = false;
    const xmf::MenuItem* boundItem_ = nullptr;
    bool isOverflowSlot_ = false;
    ModifierSnapshot modifiers_;
};

// ============================================================================
// Classic Context Menu (IContextMenu + IShellExtInit) — Cached Icon Bitmaps
// ============================================================================

struct IconBitmapCacheState {
    std::mutex mtx;
    std::unordered_map<std::wstring, HBITMAP> bitmaps;

    void Clear() {
        std::lock_guard<std::mutex> lock(mtx);
        for (auto& [_, bmp] : bitmaps) {
            if (bmp) DeleteObject(bmp);
        }
        bitmaps.clear();
    }
};

IconBitmapCacheState& IconBitmapCache() {
    static IconBitmapCacheState st;
    return st;
}

HBITMAP GetCachedMenuIconBitmap(const std::wstring& iconPath) {
    if (iconPath.empty()) return nullptr;
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);
    if (cx <= 0) cx = 16;
    if (cy <= 0) cy = 16;

    std::wstring cacheKey = iconPath + L"|" + std::to_wstring(cx) + L"x" + std::to_wstring(cy);
    auto& cache = IconBitmapCache();
    {
        std::lock_guard<std::mutex> lock(cache.mtx);
        auto it = cache.bitmaps.find(cacheKey);
        if (it != cache.bitmaps.end()) return it->second;
    }

    HICON hIcon = static_cast<HICON>(LoadImageW(nullptr, iconPath.c_str(), IMAGE_ICON, cx, cy, LR_LOADFROMFILE));
    if (!hIcon) {
        std::wstring clean = iconPath;
        int idx = 0;
        size_t comma = clean.find_last_of(L',');
        if (comma != std::wstring::npos) {
            idx = _wtoi(clean.substr(comma + 1).c_str());
            clean = clean.substr(0, comma);
        }
        HICON hSmall = nullptr;
        if (ExtractIconExW(clean.c_str(), idx, nullptr, &hSmall, 1) > 0 && hSmall) {
            hIcon = hSmall;
        }
    }

    HBITMAP hBmp = nullptr;
    if (hIcon) {
        HDC hdcScreen = GetDC(nullptr);
        HDC hdcMem = CreateCompatibleDC(hdcScreen);
        if (hdcMem) {
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = cx;
            bmi.bmiHeader.biHeight = cy;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            hBmp = CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (hBmp && bits) {
                HGDIOBJ old = SelectObject(hdcMem, hBmp);
                DrawIconEx(hdcMem, 0, 0, hIcon, cx, cy, 0, nullptr, DI_NORMAL);
                SelectObject(hdcMem, old);
            }
            DeleteDC(hdcMem);
        }
        ReleaseDC(nullptr, hdcScreen);
        DestroyIcon(hIcon);
    }

    std::lock_guard<std::mutex> lock(cache.mtx);
    auto [it, inserted] = cache.bitmaps.emplace(std::move(cacheKey), hBmp);
    if (!inserted && hBmp) {
        DeleteObject(hBmp);
        return it->second;
    }
    return hBmp;
}

class ClassicMenu final : public IContextMenu, public IShellExtInit {
public:
    ClassicMenu() { ++g_objects; }
    ~ClassicMenu() { --g_objects; }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IContextMenu) {
            *out = static_cast<IContextMenu*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == IID_IShellExtInit) {
            *out = static_cast<IShellExtInit*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    IFACEMETHODIMP Initialize(PCIDLIST_ABSOLUTE pidlFolder, IDataObject* pdtobj, HKEY) override {
        ctx_ = {};
        if (pdtobj) {
            FORMATETC fe{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM stm{};
            if (SUCCEEDED(pdtobj->GetData(&fe, &stm))) {
                HDROP hDrop = static_cast<HDROP>(GlobalLock(stm.hGlobal));
                if (hDrop) {
                    UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
                    ctx_.paths.reserve(count);
                    for (UINT i = 0; i < count; ++i) {
                        UINT len = DragQueryFileW(hDrop, i, nullptr, 0);
                        std::wstring path(len, L'\0');
                        if (DragQueryFileW(hDrop, i, path.data(), len + 1) > 0) {
                            ctx_.paths.push_back(std::move(path));
                        }
                    }
                    GlobalUnlock(stm.hGlobal);
                }
                ReleaseStgMedium(&stm);
            }
        }
        if (ctx_.paths.empty() && pidlFolder) {
            WCHAR path[MAX_PATH] = {};
            if (SHGetPathFromIDListW(pidlFolder, path)) {
                ctx_.paths.emplace_back(path);
                ctx_.isBackground = true;
            }
        }
        if (!ctx_.isBackground && !ctx_.paths.empty()) {
            DWORD attrs = GetFileAttributesW(ctx_.paths[0].c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES) {
                ctx_.isFolder = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            }
        }
        return S_OK;
    }

    IFACEMETHODIMP QueryContextMenu(HMENU hmenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags) override {
        if (uFlags & CMF_DEFAULTONLY) return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);

        cfg_ = GetCachedConfig();
        if (!cfg_ || !cfg_->config.integrations.classicContextMenuEnabled) {
            return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);
        }

        ModifierSnapshot::Capture().ApplyTo(ctx_);
        actions_.clear();

        UINT nextOffset = 0;
        if (cfg_->singleRootMode) {
            HMENU rootSub = BuildSubmenu(L"", idCmdFirst, idCmdLast, nextOffset);
            if (!rootSub) return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);

            std::wstring rootTitle = cfg_->config.appearance.rootMenuTitle.empty() ? L"xMenuForge" : cfg_->config.appearance.rootMenuTitle;
            MENUITEMINFOW mii{};
            mii.cbSize = sizeof(mii);
            mii.fMask = MIIM_SUBMENU | MIIM_STRING | MIIM_ID;
            mii.wID = idCmdFirst + nextOffset++;
            mii.hSubMenu = rootSub;
            mii.dwTypeData = rootTitle.data();
            actions_.push_back({});

            if (cfg_->config.appearance.showIcons) {
                if (HBITMAP bmp = GetCachedMenuIconBitmap(cfg_->resolvedRootIcon)) {
                    mii.fMask |= MIIM_BITMAP;
                    mii.hbmpItem = bmp;
                }
            }
            InsertMenuItemW(hmenu, indexMenu, TRUE, &mii);
        } else {
            UINT pos = indexMenu;
            PopulateMenu(hmenu, pos, L"", idCmdFirst, idCmdLast, nextOffset);
            if (nextOffset == 0) return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);
        }

        return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, nextOffset);
    }

    IFACEMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO lpici) override {
        if (HIWORD(lpici->lpVerb) != 0) return E_INVALIDARG;
        UINT offset = LOWORD(lpici->lpVerb);
        if (offset < actions_.size() && !actions_[offset].payload.empty()) {
            const auto& act = actions_[offset];
            LaunchHost(act.isDirectEditor ? L"--open-editor" : L"--invoke", act.payload, ctx_);
            return S_OK;
        }
        return E_INVALIDARG;
    }

    IFACEMETHODIMP GetCommandString(UINT_PTR, UINT, UINT*, LPSTR, UINT) override {
        return E_NOTIMPL;
    }

private:
    struct ClassicAction {
        bool isDirectEditor = false;
        std::wstring payload;
    };

    void ApplyCachedIcon(MENUITEMINFOW& mii, const std::wstring& resolvedPath) const {
        if (!cfg_->config.appearance.showIcons || resolvedPath.empty()) return;
        if (HBITMAP bmp = GetCachedMenuIconBitmap(resolvedPath)) {
            mii.fMask |= MIIM_BITMAP;
            mii.hbmpItem = bmp;
        }
    }

    HMENU BuildEditWithSubmenu(UINT idCmdFirst, UINT idCmdLast, UINT& nextOffset) {
        auto editors = DiscoverInstalledEditors();
        if (editors.empty()) return nullptr;

        HMENU sub = CreatePopupMenu();
        UINT pos = 0;
        for (const auto& ed : editors) {
            if (idCmdFirst + nextOffset >= idCmdLast) break;
            std::wstring title = ed.first;
            MENUITEMINFOW mii{};
            mii.cbSize = sizeof(mii);
            mii.fMask = MIIM_STRING | MIIM_ID;
            mii.wID = idCmdFirst + nextOffset++;
            mii.dwTypeData = title.data();
            actions_.push_back({true, ed.second});
            ApplyCachedIcon(mii, ed.second + L",0");
            InsertMenuItemW(sub, pos++, TRUE, &mii);
        }
        if (pos == 0) {
            DestroyMenu(sub);
            return nullptr;
        }
        return sub;
    }

    UINT PopulateMenu(HMENU targetMenu, UINT& pos, const std::wstring& parentId, UINT idCmdFirst, UINT idCmdLast, UINT& nextOffset) {
        auto children = GetVisibleChildrenFast(*cfg_, parentId, ctx_);
        UINT added = 0;
        for (const auto* item : children) {
            if (idCmdFirst + nextOffset >= idCmdLast) break;
            if (item->kind == xmf::ItemKind::Separator) {
                MENUITEMINFOW mii{};
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_FTYPE;
                mii.fType = MFT_SEPARATOR;
                InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                ++added;
            } else if (item->kind == xmf::ItemKind::Category) {
                HMENU nested = BuildSubmenu(item->id, idCmdFirst, idCmdLast, nextOffset);
                if (!nested) continue;
                std::wstring title = item->title;
                MENUITEMINFOW mii{};
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_SUBMENU | MIIM_STRING | MIIM_ID;
                mii.wID = idCmdFirst + nextOffset++;
                mii.hSubMenu = nested;
                mii.dwTypeData = title.data();
                actions_.push_back({});
                ApplyCachedIcon(mii, cfg_->GetResolvedIcon(item->icon));
                InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                ++added;
            } else if (item->builtIn && item->builtInAction == L"edit_with") {
                HMENU edSub = BuildEditWithSubmenu(idCmdFirst, idCmdLast, nextOffset);
                if (!edSub) continue;
                std::wstring title = item->title;
                MENUITEMINFOW mii{};
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_SUBMENU | MIIM_STRING | MIIM_ID;
                mii.wID = idCmdFirst + nextOffset++;
                mii.hSubMenu = edSub;
                mii.dwTypeData = title.data();
                actions_.push_back({});
                ApplyCachedIcon(mii, cfg_->GetResolvedIcon(item->icon));
                InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                ++added;
            } else if (cfg_->HasEnabledChildren(item->id)) {
                HMENU cmdSub = CreatePopupMenu();
                UINT subPos = 0;
                if (xmf::MatchesContext(*item, ctx_) && idCmdFirst + nextOffset < idCmdLast) {
                    std::wstring selfTitle = item->title;
                    MENUITEMINFOW selfMii{};
                    selfMii.cbSize = sizeof(selfMii);
                    selfMii.fMask = MIIM_STRING | MIIM_ID;
                    selfMii.wID = idCmdFirst + nextOffset++;
                    selfMii.dwTypeData = selfTitle.data();
                    actions_.push_back({false, item->id});
                    ApplyCachedIcon(selfMii, cfg_->GetResolvedIcon(item->icon));
                    InsertMenuItemW(cmdSub, subPos++, TRUE, &selfMii);
                }
                if (subPos > 0) {
                    MENUITEMINFOW sepMii{};
                    sepMii.cbSize = sizeof(sepMii);
                    sepMii.fMask = MIIM_FTYPE;
                    sepMii.fType = MFT_SEPARATOR;
                    InsertMenuItemW(cmdSub, subPos++, TRUE, &sepMii);
                }
                UINT childAdded = PopulateMenu(cmdSub, subPos, item->id, idCmdFirst, idCmdLast, nextOffset);
                if (childAdded == 0) {
                    DestroyMenu(cmdSub);
                    if (xmf::MatchesContext(*item, ctx_) && idCmdFirst + nextOffset < idCmdLast) {
                        std::wstring title = item->title;
                        MENUITEMINFOW mii{};
                        mii.cbSize = sizeof(mii);
                        mii.fMask = MIIM_STRING | MIIM_ID;
                        mii.wID = idCmdFirst + nextOffset++;
                        mii.dwTypeData = title.data();
                        actions_.push_back({false, item->id});
                        ApplyCachedIcon(mii, cfg_->GetResolvedIcon(item->icon));
                        InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                        ++added;
                    }
                } else {
                    std::wstring title = item->title;
                    MENUITEMINFOW mii{};
                    mii.cbSize = sizeof(mii);
                    mii.fMask = MIIM_SUBMENU | MIIM_STRING | MIIM_ID;
                    mii.wID = idCmdFirst + nextOffset++;
                    mii.hSubMenu = cmdSub;
                    mii.dwTypeData = title.data();
                    actions_.push_back({});
                    ApplyCachedIcon(mii, cfg_->GetResolvedIcon(item->icon));
                    InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                    ++added;
                }
            } else {
                std::wstring title = item->title;
                MENUITEMINFOW mii{};
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_STRING | MIIM_ID;
                mii.wID = idCmdFirst + nextOffset++;
                mii.dwTypeData = title.data();
                actions_.push_back({false, item->id});
                ApplyCachedIcon(mii, cfg_->GetResolvedIcon(item->icon));
                InsertMenuItemW(targetMenu, pos++, TRUE, &mii);
                ++added;
            }
        }
        return added;
    }

    HMENU BuildSubmenu(const std::wstring& parentId, UINT idCmdFirst, UINT idCmdLast, UINT& nextOffset) {
        HMENU sub = CreatePopupMenu();
        UINT pos = 0;
        if (PopulateMenu(sub, pos, parentId, idCmdFirst, idCmdLast, nextOffset) == 0) {
            DestroyMenu(sub);
            return nullptr;
        }
        return sub;
    }

    std::atomic_ulong refs_{1};
    xmf::SelectionContext ctx_;
    std::shared_ptr<const PrecomputedConfig> cfg_;
    std::vector<ClassicAction> actions_;
};

class ClassFactory final : public IClassFactory {
public:
    explicit ClassFactory(int slotIndex, bool classic) : slotIndex_(slotIndex), classic_(classic) { ++g_objects; }
    ~ClassFactory() { --g_objects; }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *out = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** out) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        if (classic_) {
            auto* obj = new (std::nothrow) ClassicMenu();
            if (!obj) return E_OUTOFMEMORY;
            HRESULT hr = obj->QueryInterface(riid, out);
            obj->Release();
            return hr;
        }
        auto* obj = new (std::nothrow) SlotCommand(slotIndex_);
        if (!obj) return E_OUTOFMEMORY;
        HRESULT hr = obj->QueryInterface(riid, out);
        obj->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        if (lock) ++g_locks;
        else --g_locks;
        return S_OK;
    }

private:
    std::atomic_ulong refs_{1};
    int slotIndex_;
    bool classic_;
};

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpvReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (reason == DLL_PROCESS_DETACH && lpvReserved == nullptr) {
        IconBitmapCache().Clear();
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (rclsid == CLSID_XMenuForgeClassic) {
        auto* factory = new (std::nothrow) ClassFactory(-1, true);
        if (!factory) return E_OUTOFMEMORY;
        HRESULT hr = factory->QueryInterface(riid, ppv);
        factory->Release();
        return hr;
    }
    int slot = MatchSlotClsid(rclsid);
    if (slot >= 0) {
        auto* factory = new (std::nothrow) ClassFactory(slot, false);
        if (!factory) return E_OUTOFMEMORY;
        HRESULT hr = factory->QueryInterface(riid, ppv);
        factory->Release();
        return hr;
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() {
    return (g_objects.load() == 0 && g_locks.load() == 0) ? S_OK : S_FALSE;
}
