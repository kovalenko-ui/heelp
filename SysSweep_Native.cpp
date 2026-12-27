#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace GuardedTheme {
    constexpr COLORREF BgMain     = RGB(15, 23, 42);
    constexpr COLORREF BgPanel    = RGB(24, 34, 54);
    constexpr COLORREF BgHeader   = RGB(10, 65, 130);
    constexpr COLORREF BgRowAlt   = RGB(20, 30, 48);
    constexpr COLORREF BgSelected = RGB(30, 64, 110);
    constexpr COLORREF BgChecked  = RGB(22, 52, 48);
    constexpr COLORREF FgText     = RGB(226, 232, 240);
    constexpr COLORREF FgMuted    = RGB(148, 163, 184);
    constexpr COLORREF AccentBlue = RGB(2, 132, 199);
    constexpr COLORREF AccentRed  = RGB(185, 28, 28);
    constexpr COLORREF RiskSafe   = RGB(52, 211, 153);
    constexpr COLORREF RiskWarn   = RGB(251, 191, 36);
    constexpr COLORREF RiskHigh   = RGB(248, 113, 113);

    inline HBRUSH BrushMain()   { static HBRUSH b = CreateSolidBrush(BgMain);   return b; }
    inline HBRUSH BrushPanel()  { static HBRUSH b = CreateSolidBrush(BgPanel);  return b; }
    inline HBRUSH BrushHeader() { static HBRUSH b = CreateSolidBrush(BgHeader); return b; }

    inline COLORREF RiskColor(const wchar_t* risk) {
        if (!risk) return FgText;
        if (wcsstr(risk, L"Безоп") || wcsstr(risk, L"Safe") || wcsstr(risk, L"Low")) return RiskSafe;
        if (wcsstr(risk, L"Высок") || wcsstr(risk, L"Защ")  || wcsstr(risk, L"High")) return RiskHigh;
        return RiskWarn;
    }

    inline LRESULT HandleListCustomDraw(HWND hList, LPARAM lParam) {
        auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
        if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
            return CDRF_NOTIFYITEMDRAW;
        }
        if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
            int row = static_cast<int>(cd->nmcd.dwItemSpec);
            UINT state = ListView_GetItemState(hList, row, LVIS_SELECTED);
            BOOL checked = ListView_GetCheckState(hList, row);

            wchar_t riskBuf[64] = {};
            ListView_GetItemText(hList, row, 1, riskBuf, _countof(riskBuf));

            if (state & LVIS_SELECTED) {
                cd->clrTextBk = BgSelected;
                cd->clrText   = RGB(255, 255, 255);
            } else if (checked) {
                cd->clrTextBk = BgChecked;
                cd->clrText   = RiskSafe;
            } else {
                cd->clrTextBk = (row % 2 == 0) ? BgPanel : BgRowAlt;
                cd->clrText   = RiskColor(riskBuf);
            }
            return CDRF_NEWFONT;
        }
        return CDRF_DODEFAULT;
    }

    inline LRESULT HandleBtnCustomDraw(HWND hWnd, UINT ctrlId, LPARAM lParam) {
        auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lParam);
        if (cd->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;

        RECT rc = cd->rc;
        COLORREF fill = BgPanel;
        COLORREF border = RGB(51, 65, 85);
        if (ctrlId == IDC_BTN_SCAN)  { fill = AccentBlue; border = AccentBlue; }
        if (ctrlId == IDC_BTN_CLEAN) { fill = AccentRed;  border = AccentRed;  }
        if (cd->uItemState & CDIS_SELECTED) fill = RGB(30, 41, 59);

        HBRUSH br = CreateSolidBrush(fill);
        HPEN   pn = CreatePen(PS_SOLID, 1, border);
        HGDIOBJ oldB = SelectObject(cd->hdc, br);
        HGDIOBJ oldP = SelectObject(cd->hdc, pn);
        RoundRect(cd->hdc, rc.left, rc.top, rc.right, rc.bottom, 6, 6);
        SelectObject(cd->hdc, oldB);
        SelectObject(cd->hdc, oldP);
        DeleteObject(br);
        DeleteObject(pn);

        wchar_t text[128] = {};
        GetWindowTextW(cd->hdr.hwndFrom, text, _countof(text));
        SetBkMode(cd->hdc, TRANSPARENT);
        SetTextColor(cd->hdc, RGB(255, 255, 255));
        DrawTextW(cd->hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return CDRF_SKIPDEFAULT;
    }
}
namespace {

enum ControlId {
    IDC_BTN_SCAN = 1099,
    IDC_BTN_CLEAN = 1100,
    IDC_CMB_DRIVE = 1001,
    IDC_BTN_REFRESH,
    IDC_CMB_PROFILE,
    IDC_BTN_CANCEL,
    IDC_BTN_CHECK_SAFE,
    IDC_BTN_UNCHECK,
    IDC_CHK_DRYRUN,
    IDC_CHK_AGE,
    IDC_CHK_GUARDED,
    IDC_CHK_HIDE_GUARDED,
    IDC_EDT_FILTER,
    IDC_LIST_FILES,
    IDC_EDT_DETAIL,
    IDC_LBL_STATS,
    IDC_PROGRESS
};

struct ScanItem {
    bool checked = false;
    bool isDir = false;
    ULONGLONG size = 0;
    int ageDays = 0;
    std::wstring risk;
    std::wstring source;
    std::wstring tag;
    std::wstring path;
    std::wstring dirName;
    std::wstring ext;
    std::wstring lastWriteStr;
};

struct AppState {
    HWND hwnd = nullptr;
    HWND cmbDrive = nullptr;
    HWND btnRefresh = nullptr;
    HWND cmbProfile = nullptr;
    HWND btnScan = nullptr;
    HWND btnCancel = nullptr;
    HWND btnClean = nullptr;
    HWND btnCheckSafe = nullptr;
    HWND btnUncheck = nullptr;
    HWND chkDryRun = nullptr;
    HWND chkAge = nullptr;
    HWND chkGuarded = nullptr;
    HWND chkHideGuarded = nullptr;
    HWND edtFilter = nullptr;
    HWND listFiles = nullptr;
    HWND edtDetail = nullptr;
    HWND lblStats = nullptr;
    HWND progress = nullptr;

    volatile bool cancelScan = false;
    bool scanning = false;

    std::vector<ScanItem> allItems;
    std::vector<int> filteredIndices;
    int sortCol = 3; // 1=Risk, 2=Source, 3=Size, 4=Age, 5=Path
    bool sortDesc = true;
};

static AppState g_app;

static const wchar_t* kProfiles[] = {
    L"01. Light (Temp & Cache)",
    L"02. Temp & Logs",
    L"03. Browser Caches",
    L"04. Dumps & WER",
    L"05. Recycle Bin",
    L"06. Dev Caches",
    L"07. Update & Delivery",
    L"08. Media & Thumbnails",
    L"09. All Drives Deep",
    L"10. Huge Old Files (>100MB)",
    L"11. Installers & Archives",
    L"12. Empty Folders",
    L"13. Zero-Byte Files",
    L"14. Clones / Duplicates (Size)",
    L"15. GPU Shader Caches",
    L"16. Old Windows & Setup Logs",
    L"17. Messengers & App Caches",
    L"18. Downloads Old (>30d)",
    L"19. Logs Only (.log/.etl)",
    L"20. Crash Dumps Only (.dmp)",
    L"21. Temp & Bak Only",
    L"22. Installers Only",
    L"23. Disk Images & ISO",
    L"24. Video & Media Huge (>1GB)",
    L"25. Browser Cache - Chromium",
    L"26. Browser Cache - Firefox"
};

static const wchar_t* kHardBlock[] = {
    L"\\windows\\winsxs\\",
    L"\\windows\\system32\\",
    L"\\windows\\syswow64\\",
    L"\\windows\\boot\\",
    L"\\recovery\\",
    L"\\program files\\",
    L"\\program files (x86)\\",
    L"\\appdata\\roaming\\microsoft\\credentials\\",
    L"\\appdata\\roaming\\microsoft\\protect\\",
    L"\\.git\\",
    L"\\node_modules\\"
};

static const wchar_t* kGameGuardTokens[] = {
    L"\\steamlibrary\\",
    L"\\steamapps\\",
    L"\\epic games\\",
    L"\\riot games\\",
    L"\\ubisoft\\",
    L"\\battle.net\\",
    L"\\ea games\\",
    L"\\savegames\\",
    L"\\saved games\\",
    L"\\redist\\",
    L"\\vcredist\\",
    L"\\directx\\",
    L"\\mods\\"
};

static std::wstring ToLower(std::wstring s) {
    for (auto& ch : s) ch = towlower(ch);
    return s;
}

static bool IsBlockedPath(const std::wstring& lowerPath) {
    for (const wchar_t* b : kHardBlock) {
        if (lowerPath.find(b) != std::wstring::npos) return true;
    }
    return false;
}

static std::wstring GetRiskLabel(const std::wstring& fullPath, const std::wstring& tag, const std::wstring& source) {
    std::wstring low = ToLower(fullPath);
    for (const wchar_t* g : kGameGuardTokens) {
        if (low.find(g) != std::wstring::npos) {
            return L"Осторожно: игры/DLL";
        }
    }
    size_t dot = low.find_last_of(L'.');
    std::wstring ext = (dot == std::wstring::npos) ? L"" : low.substr(dot);
    if (tag == L"clone" && (ext == L".dll" || ext == L".exe" || ext == L".sys" || ext == L".pak")) {
        return L"Осторожно: игры/DLL";
    }
    if ((tag == L"light" || tag == L"preset" || tag == L"thumbs") && ToLower(source).find(L"кэш") == std::wstring::npos) {
        return L"Безопасно";
    }
    return L"Средний";
}

static std::wstring FormatSize(ULONGLONG bytes) {
    wchar_t buf[64];
    const double TB = 1099511627776.0;
    const double GB = 1073741824.0;
    const double MB = 1048576.0;
    const double KB = 1024.0;
    if (bytes >= (ULONGLONG)TB) swprintf(buf, 64, L"%.2f ТБ", (double)bytes / TB);
    else if (bytes >= (ULONGLONG)GB) swprintf(buf, 64, L"%.2f ГБ", (double)bytes / GB);
    else if (bytes >= (ULONGLONG)MB) swprintf(buf, 64, L"%.1f МБ", (double)bytes / MB);
    else if (bytes >= (ULONGLONG)KB) swprintf(buf, 64, L"%.1f КБ", (double)bytes / KB);
    else swprintf(buf, 64, L"%llu Б", (unsigned long long)bytes);
    return buf;
}

static std::wstring ExpandEnv(const std::wstring& s) {
    DWORD len = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (len == 0) return s;
    std::wstring out(len, L'\0');
    ExpandEnvironmentStringsW(s.c_str(), &out[0], len);
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

static int FileTimeToAgeDays(const FILETIME& ft, const FILETIME& nowFt) {
    ULARGE_INTEGER uFile{}, uNow{};
    uFile.LowPart = ft.dwLowDateTime; uFile.HighPart = ft.dwHighDateTime;
    uNow.LowPart = nowFt.dwLowDateTime;   uNow.HighPart = nowFt.dwHighDateTime;
    if (uNow.QuadPart <= uFile.QuadPart) return 0;
    ULONGLONG diff100ns = uNow.QuadPart - uFile.QuadPart;
    return (int)(diff100ns / (86400ULL * 10000000ULL));
}

static std::wstring FormatFileTime(const FILETIME& ft) {
    FILETIME localFt{};
    SYSTEMTIME st{};
    FileTimeToLocalFileTime(&ft, &localFt);
    FileTimeToSystemTime(&localFt, &st);
    wchar_t buf[32];
    swprintf(buf, 32, L"%04u-%02u-%02u %02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

static std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    size_t pos = p.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
}

static void AppendLogLine(const std::wstring& line) {
    std::wstring logPath = GetExeDir() + L"\\SysSweep_Cpp.log";
    HANDLE h = CreateFileW(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), nullptr, 0, nullptr, nullptr);
    if (utf8Len > 0) {
        std::string utf8(utf8Len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), &utf8[0], utf8Len, nullptr, nullptr);
        utf8 += "\r\n";
        DWORD written = 0;
        WriteFile(h, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    }
    CloseHandle(h);
}

static void PumpMessages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static void ScanDirRecursive(
    const std::wstring& root,
    const std::wstring& source,
    const std::wstring& tag,
    bool enforceAge,
    int minAgeDays,
    ULONGLONG minBytes,
    const std::vector<std::wstring>* extsLower,
    const FILETIME& nowFt,
    std::vector<ScanItem>& out
) {
    std::wstring pattern = root;
    if (!pattern.empty() && pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (g_app.cancelScan) break;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;

        std::wstring full = root;
        if (!full.empty() && full.back() != L'\\') full += L'\\';
        full += fd.cFileName;

        std::wstring low = ToLower(full);
        if (IsBlockedPath(low + L"\\")) continue;

        bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDir) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                ScanDirRecursive(full, source, tag, enforceAge, minAgeDays, minBytes, extsLower, nowFt, out);
            }
            continue;
        }

        ULARGE_INTEGER sz{};
        sz.LowPart = fd.nFileSizeLow;
        sz.HighPart = fd.nFileSizeHigh;

        int age = FileTimeToAgeDays(fd.ftLastWriteTime, nowFt);
        if (enforceAge && age < minAgeDays) continue;
        if (sz.QuadPart < minBytes) continue;

        std::wstring ext;
        size_t dot = low.find_last_of(L'.');
        if (dot != std::wstring::npos) ext = low.substr(dot);

        if (extsLower && !extsLower->empty()) {
            if (std::find(extsLower->begin(), extsLower->end(), ext) == extsLower->end()) continue;
        }

        ScanItem item;
        item.isDir = false;
        item.size = sz.QuadPart;
        item.ageDays = age;
        item.source = source;
        item.tag = tag;
        item.path = full;
        size_t slash = full.find_last_of(L'\\');
        item.dirName = (slash == std::wstring::npos) ? full : full.substr(0, slash);
        item.ext = ext;
        item.lastWriteStr = FormatFileTime(fd.ftLastWriteTime);
        item.risk = GetRiskLabel(full, tag, source);
        item.checked = (item.risk.find(L"Осторожно") == std::wstring::npos);
        out.push_back(std::move(item));

        if (out.size() % 250 == 0) PumpMessages();
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

static void RefreshDrives() {
    SendMessageW(g_app.cmbDrive, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_app.cmbDrive, CB_ADDSTRING, 0, (LPARAM)L"ALL (Все диски)");

    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1u << i)) == 0) continue;
        wchar_t drv[8]{ (wchar_t)(L'A' + i), L':', L'\\', L'\0' };
        UINT dt = GetDriveTypeW(drv);
        if (dt != DRIVE_FIXED && dt != DRIVE_REMOVABLE) continue;
        wchar_t label[48];
        swprintf(label, 48, L"%c:\\ (%s)", (wchar_t)(L'A' + i), dt == DRIVE_REMOVABLE ? L"USB" : L"Disk");
        SendMessageW(g_app.cmbDrive, CB_ADDSTRING, 0, (LPARAM)label);
    }
    SendMessageW(g_app.cmbDrive, CB_SETCURSEL, 0, 0);
}

static void UpdateStats() {
    size_t checkedCount = 0;
    ULONGLONG checkedBytes = 0;
    ULONGLONG totalBytes = 0;
    for (const auto& it : g_app.allItems) totalBytes += it.size;
    for (int idx : g_app.filteredIndices) {
        const auto& it = g_app.allItems[idx];
        if (it.checked) {
            ++checkedCount;
            checkedBytes += it.size;
        }
    }
    wchar_t buf[256];
    swprintf(buf, 256, L"Найдено: %zu (%s)  |  Выбрано: %zu (%s)",
        g_app.allItems.size(), FormatSize(totalBytes).c_str(),
        checkedCount, FormatSize(checkedBytes).c_str());
    SetWindowTextW(g_app.lblStats, buf);
}

static void ApplyFilterAndSort() {
    wchar_t filterBuf[256]{};
    GetWindowTextW(g_app.edtFilter, filterBuf, 256);
    std::wstring q = ToLower(filterBuf);
    bool hideGuarded = (SendMessageW(g_app.chkHideGuarded, BM_GETCHECK, 0, 0) == BST_CHECKED);

    g_app.filteredIndices.clear();
    for (int i = 0; i < (int)g_app.allItems.size(); ++i) {
        const auto& it = g_app.allItems[i];
        bool isGuarded = (it.risk.find(L"Осторожно") != std::wstring::npos);
        if (hideGuarded && isGuarded) continue;
        if (!q.empty()) {
            bool match = (ToLower(it.path).find(q) != std::wstring::npos) ||
                         (ToLower(it.source).find(q) != std::wstring::npos) ||
                         (ToLower(it.risk).find(q) != std::wstring::npos);
            if (!match) continue;
        }
        g_app.filteredIndices.push_back(i);
    }

    int col = g_app.sortCol;
    bool desc = g_app.sortDesc;
    std::sort(g_app.filteredIndices.begin(), g_app.filteredIndices.end(), [&](int a, int b) {
        const auto& ia = g_app.allItems[a];
        const auto& ib = g_app.allItems[b];
        int cmp = 0;
        switch (col) {
            case 1: cmp = ia.risk.compare(ib.risk); break;
            case 2: cmp = ia.source.compare(ib.source); break;
            case 3: cmp = (ia.size < ib.size) ? -1 : (ia.size > ib.size ? 1 : 0); break;
            case 4: cmp = (ia.ageDays < ib.ageDays) ? -1 : (ia.ageDays > ib.ageDays ? 1 : 0); break;
            default: cmp = ia.path.compare(ib.path); break;
        }
        return desc ? (cmp > 0) : (cmp < 0);
    });

    ListView_SetItemCountEx(g_app.listFiles, (int)g_app.filteredIndices.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
    InvalidateRect(g_app.listFiles, nullptr, TRUE);
    UpdateStats();
}

static void RunScan() {
    if (g_app.scanning) return;
    g_app.scanning = true;
    g_app.cancelScan = false;
    g_app.allItems.clear();
    SendMessageW(g_app.progress, PBM_SETPOS, 10, 0);
    SetWindowTextW(g_app.lblStats, L"Сканирование...");

    int profIdx = (int)SendMessageW(g_app.cmbProfile, CB_GETCURSEL, 0, 0);
    int drvIdx = (int)SendMessageW(g_app.cmbDrive, CB_GETCURSEL, 0, 0);
    bool enforceAge = (SendMessageW(g_app.chkAge, BM_GETCHECK, 0, 0) == BST_CHECKED);

    std::vector<std::wstring> roots;
    if (drvIdx <= 0) {
        DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((mask & (1u << i)) == 0) continue;
            wchar_t drv[8]{ (wchar_t)(L'A' + i), L':', L'\\', L'\0' };
            UINT dt = GetDriveTypeW(drv);
            if (dt == DRIVE_FIXED || dt == DRIVE_REMOVABLE) roots.push_back(drv);
        }
    } else {
        wchar_t txt[64]{};
        SendMessageW(g_app.cmbDrive, CB_GETLBTEXT, drvIdx, (LPARAM)txt);
        wchar_t drv[8]{ txt[0], L':', L'\\', L'\0' };
        roots.push_back(drv);
    }

    FILETIME nowFt{};
    GetSystemTimeAsFileTime(&nowFt);

    auto addRootScan = [&](const std::wstring& envPath, const wchar_t* src, const wchar_t* tag,
                           bool ageChk, int days, ULONGLONG minB, const std::vector<std::wstring>& exts) {
        if (g_app.cancelScan) return;
        std::wstring p = ExpandEnv(envPath);
        DWORD attr = GetFileAttributesW(p.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;
        std::wstring pLow = ToLower(p);
        bool inScope = false;
        for (const auto& r : roots) {
            if (pLow.rfind(ToLower(r), 0) == 0) { inScope = true; break; }
        }
        if (!inScope) return;
        ScanDirRecursive(p, src, tag, ageChk, days, minB, exts.empty() ? nullptr : &exts, nowFt, g_app.allItems);
    };

    if (profIdx == 0 || profIdx == 1 || profIdx == 8) {
        addRootScan(L"%TEMP%", L"User Temp", L"light", enforceAge, 3, 0, {L".tmp", L".log", L".dmp", L".bak", L".old"});
        addRootScan(L"%SystemRoot%\\Temp", L"Win Temp", L"preset", enforceAge, 3, 0, {L".tmp", L".log", L".dmp"});
        addRootScan(L"%SystemRoot%\\Logs", L"Win Logs", L"preset", enforceAge, 7, 0, {L".log", L".etl"});
    }
    if (profIdx == 0 || profIdx == 2 || profIdx == 8 || profIdx == 24) {
        addRootScan(L"%LOCALAPPDATA%\\Google\\Chrome\\User Data\\Default\\Cache", L"Chrome Cache", L"preset", enforceAge, 1, 0, {});
        addRootScan(L"%LOCALAPPDATA%\\Microsoft\\Edge\\User Data\\Default\\Cache", L"Edge Cache", L"preset", enforceAge, 1, 0, {});
        addRootScan(L"%LOCALAPPDATA%\\BraveSoftware\\Brave-Browser\\User Data\\Default\\Cache", L"Brave Cache", L"preset", enforceAge, 1, 0, {});
    }
    if (profIdx == 2 || profIdx == 8 || profIdx == 25) {
        addRootScan(L"%LOCALAPPDATA%\\Mozilla\\Firefox\\Profiles", L"Firefox Cache", L"preset", enforceAge, 1, 0, {});
    }
    if (profIdx == 3 || profIdx == 8 || profIdx == 19) {
        addRootScan(L"%LOCALAPPDATA%\\CrashDumps", L"CrashDumps", L"preset", enforceAge, 1, 0, {L".dmp", L".mdmp"});
        addRootScan(L"%LOCALAPPDATA%\\Microsoft\\Windows\\WER\\ReportArchive", L"WER Archive", L"preset", enforceAge, 1, 0, {});
    }
    if (profIdx == 5 || profIdx == 8) {
        addRootScan(L"%APPDATA%\\npm-cache", L"npm-cache", L"preset", false, 0, 0, {});
        addRootScan(L"%LOCALAPPDATA%\\pip\\Cache", L"pip-cache", L"preset", false, 0, 0, {});
    }
    if (profIdx == 7 || profIdx == 8) {
        addRootScan(L"%LOCALAPPDATA%\\Microsoft\\Windows\\Explorer", L"Explorer Thumbs", L"thumbs", enforceAge, 3, 0, {L".db"});
    }
    if (profIdx == 14) {
        addRootScan(L"%LOCALAPPDATA%\\NVIDIA\\DXCache", L"NVIDIA DXCache", L"preset", false, 0, 0, {});
        addRootScan(L"%LOCALAPPDATA%\\AMD\\DxCache", L"AMD DxCache", L"preset", false, 0, 0, {});
        addRootScan(L"%LOCALAPPDATA%\\D3DSCache", L"D3DSCache", L"preset", false, 0, 0, {});
    }
    if (profIdx == 9 || profIdx == 10 || profIdx == 11 || profIdx == 12 || profIdx == 13 ||
        profIdx == 18 || profIdx == 20 || profIdx == 21 || profIdx == 22 || profIdx == 23) {
        for (const auto& r : roots) {
            if (g_app.cancelScan) break;
           static const std::vector<std::wstring> kEmptyExts = {};
            static const std::vector<std::wstring> kInstallerExts = {L".msi", L".cab", L".iso", L".7z", L".zip", L".rar"};
            static const std::vector<std::wstring> kLogExts = {L".log", L".etl", L".evtx", L".evt"};
            static const std::vector<std::wstring> kDumpExts = {L".dmp", L".mdmp", L".hdmp"};
            static const std::vector<std::wstring> kTempBakExts = {L".tmp", L".bak", L".old", L".chk"};
            static const std::vector<std::wstring> kDiskImgExts = {L".iso", L".img", L".vhd", L".vhdx", L".wim"};
            static const std::vector<std::wstring> kVideoExts = {L".mp4", L".mkv", L".avi", L".mov", L".wmv"};

           if (profIdx == 9)  ScanDirRecursive(r, L"Huge >100MB", L"huge", enforceAge, 30, 104857600ULL, &kEmptyExts, nowFt, g_app.allItems);
            if (profIdx == 10 || profIdx == 21) ScanDirRecursive(r, L"Installers", L"archive", enforceAge, 14, 20971520ULL, &kInstallerExts, nowFt, g_app.allItems);
            if (profIdx == 12) ScanDirRecursive(r, L"Zero-Byte", L"zero", enforceAge, 7, 0, &kEmptyExts, nowFt, g_app.allItems);
            if (profIdx == 18) ScanDirRecursive(r, L"Logs Only", L"logs", enforceAge, 7, 0, &kLogExts, nowFt, g_app.allItems);
            if (profIdx == 19) ScanDirRecursive(r, L"Crash Dumps", L"dumps", false, 0, 0, &kDumpExts, nowFt, g_app.allItems);
            if (profIdx == 20) ScanDirRecursive(r, L"Temp/Bak", L"tempbak", false, 0, 0, &kTempBakExts, nowFt, g_app.allItems);
            if (profIdx == 22) ScanDirRecursive(r, L"Disk Images", L"iso", enforceAge, 14, 524288000ULL, &kDiskImgExts, nowFt, g_app.allItems);
            if (profIdx == 23) ScanDirRecursive(r, L"Video >1GB", L"video", enforceAge, 30, 1073741824ULL, &kVideoExts, nowFt, g_app.allItems);
        }
    }

    SendMessageW(g_app.progress, PBM_SETPOS, 100, 0);
    g_app.scanning = false;
    ApplyFilterAndSort();
}

static void RunClean() {
    std::vector<int> targets;
    size_t guardedSelected = 0;
    ULONGLONG totalBytes = 0;
    for (int idx : g_app.filteredIndices) {
        const auto& it = g_app.allItems[idx];
        if (it.checked) {
            targets.push_back(idx);
            totalBytes += it.size;
            if (it.risk.find(L"Осторожно") != std::wstring::npos) ++guardedSelected;
        }
    }
    if (targets.empty()) {
        MessageBoxW(g_app.hwnd, L"Нет отмеченных элементов.", L"SysSweep C++", MB_OK | MB_ICONINFORMATION);
        return;
    }
    bool allowGuarded = (SendMessageW(g_app.chkGuarded, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (guardedSelected > 0 && !allowGuarded) {
        MessageBoxW(g_app.hwnd, L"Выбраны элементы с пометкой «Осторожно». Включите «Разрешить guarded-пути» или снимите с них галочки.", L"SysSweep C++", MB_OK | MB_ICONWARNING);
        return;
    }

    bool dryRun = (SendMessageW(g_app.chkDryRun, BM_GETCHECK, 0, 0) == BST_CHECKED);
    wchar_t prompt[512];
    swprintf(prompt, 512, L"Режим: %s\nЭлементов: %zu\nОбъём: %s\n\nПродолжить?",
        dryRun ? L"DRY-RUN (тест без удаления)" : L"РЕАЛЬНОЕ УДАЛЕНИЕ",
        targets.size(), FormatSize(totalBytes).c_str());
    if (MessageBoxW(g_app.hwnd, prompt, L"Подтверждение", MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    size_t deleted = 0, errors = 0;
    ULONGLONG freed = 0;
    for (int idx : targets) {
        const auto& it = g_app.allItems[idx];
        if (dryRun) {
            ++deleted;
            freed += it.size;
            continue;
        }
        SetFileAttributesW(it.path.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(it.path.c_str())) {
            ++deleted;
            freed += it.size;
        } else {
            ++errors;
        }
    }

    wchar_t logLine[512];
    swprintf(logLine, 512, L"[%s] mode=%s del=%zu err=%zu freed=%s",
        dryRun ? L"DRY" : L"REAL", dryRun ? L"DRY-RUN" : L"REAL",
        deleted, errors, FormatSize(freed).c_str());
    AppendLogLine(logLine);

    wchar_t msg[256];
    swprintf(msg, 256, L"Готово.\nУдалено: %zu\nОшибок: %zu\nОсвобождено: %s",
        deleted, errors, FormatSize(freed).c_str());
    MessageBoxW(g_app.hwnd, msg, L"SysSweep C++", MB_OK | MB_ICONINFORMATION);
    RunScan();
}

static void ShowDetail(int row) {
    if (row < 0 || row >= (int)g_app.filteredIndices.size()) {
        SetWindowTextW(g_app.edtDetail, L"Выберите строку для просмотра деталей.");
        return;
    }
    const auto& it = g_app.allItems[g_app.filteredIndices[row]];
    std::wstring txt =
        L"Риск:      " + it.risk + L"\r\n" +
        L"Источник:  " + it.source + L"\r\n" +
        L"Размер:    " + FormatSize(it.size) + L"\r\n" +
        L"Возраст:   " + std::to_wstring(it.ageDays) + L" дн.\r\n" +
        L"Изменён:  " + it.lastWriteStr + L"\r\n" +
        L"Отмечен:   " + (it.checked ? L"ДА" : L"Нет") + L"\r\n\r\n" +
        L"Путь:\r\n" + it.path;
    SetWindowTextW(g_app.edtDetail, txt.c_str());
}

static void LayoutControls(int w, int h) {
    const int topH = 62;
    const int actH = 44;
    const int fltH = 36;
    const int botH = 30;
    const int detH = 150;

    MoveWindow(g_app.lblStats, w - 520, 14, 504, 28, TRUE);
    MoveWindow(g_app.progress, w - 230, h - botH + 5, 216, 20, TRUE);
    MoveWindow(g_app.lblStats, 16, h - botH + 5, w - 260, 20, TRUE);

    int listTop = topH + actH + fltH;
    int listH = (std::max)(120, h - listTop - botH - detH - 8);
    MoveWindow(g_app.listFiles, 0, listTop, w, listH, TRUE);
    MoveWindow(g_app.edtDetail, 0, listTop + listH + 4, w, detH, TRUE);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd = hwnd;
            HFONT hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

            CreateWindowW(L"STATIC", L"SysSweep C++ (Native Win32)", WS_CHILD | WS_VISIBLE, 16, 10, 320, 24, hwnd, nullptr, nullptr, nullptr);
            CreateWindowW(L"STATIC", L"Один нативный .exe без PowerShell и .NET — лог пишется в SysSweep_Cpp.log рядом с EXE", WS_CHILD | WS_VISIBLE, 16, 34, 560, 18, hwnd, nullptr, nullptr, nullptr);

            int y = 64, x = 12;
            g_app.cmbDrive = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, x, y, 150, 220, hwnd, (HMENU)IDC_CMB_DRIVE, nullptr, nullptr); x += 158;
            g_app.btnRefresh = CreateWindowW(L"BUTTON", L"Обновить", WS_CHILD | WS_VISIBLE, x, y, 80, 26, hwnd, (HMENU)IDC_BTN_REFRESH, nullptr, nullptr); x += 88;
            g_app.cmbProfile = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, x, y, 250, 320, hwnd, (HMENU)IDC_CMB_PROFILE, nullptr, nullptr); x += 258;
            for (const wchar_t* p : kProfiles) SendMessageW(g_app.cmbProfile, CB_ADDSTRING, 0, (LPARAM)p);
            SendMessageW(g_app.cmbProfile, CB_SETCURSEL, 0, 0);

            g_app.btnScan = CreateWindowW(L"BUTTON", L"Сканировать", WS_CHILD | WS_VISIBLE, x, y, 96, 26, hwnd, (HMENU)IDC_BTN_SCAN, nullptr, nullptr); x += 104;
            g_app.btnCancel = CreateWindowW(L"BUTTON", L"Стоп", WS_CHILD | WS_VISIBLE, x, y, 60, 26, hwnd, (HMENU)IDC_BTN_CANCEL, nullptr, nullptr); x += 68;
            g_app.btnClean = CreateWindowW(L"BUTTON", L"Очистить", WS_CHILD | WS_VISIBLE, x, y, 90, 26, hwnd, (HMENU)IDC_BTN_CLEAN, nullptr, nullptr); x += 98;
            g_app.btnCheckSafe = CreateWindowW(L"BUTTON", L"Безопасные", WS_CHILD | WS_VISIBLE, x, y, 96, 26, hwnd, (HMENU)IDC_BTN_CHECK_SAFE, nullptr, nullptr); x += 104;
            g_app.btnUncheck = CreateWindowW(L"BUTTON", L"Снять", WS_CHILD | WS_VISIBLE, x, y, 68, 26, hwnd, (HMENU)IDC_BTN_UNCHECK, nullptr, nullptr);

            y = 104;
            g_app.edtFilter = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 12, y, 260, 24, hwnd, (HMENU)IDC_EDT_FILTER, nullptr, nullptr);
            g_app.chkDryRun = CreateWindowW(L"BUTTON", L"Dry-Run", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 286, y + 2, 85, 20, hwnd, (HMENU)IDC_CHK_DRYRUN, nullptr, nullptr);
            g_app.chkAge = CreateWindowW(L"BUTTON", L"Учитывать возраст", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 378, y + 2, 145, 20, hwnd, (HMENU)IDC_CHK_AGE, nullptr, nullptr);
            SendMessageW(g_app.chkAge, BM_SETCHECK, BST_CHECKED, 0);
            g_app.chkGuarded = CreateWindowW(L"BUTTON", L"Разрешить guarded-пути", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 530, y + 2, 185, 20, hwnd, (HMENU)IDC_CHK_GUARDED, nullptr, nullptr);
            g_app.chkHideGuarded = CreateWindowW(L"BUTTON", L"Скрыть guarded", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 722, y + 2, 130, 20, hwnd, (HMENU)IDC_CHK_HIDE_GUARDED, nullptr, nullptr);

            g_app.listFiles = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | WS_BORDER,
                0, 140, 1000, 400, hwnd, (HMENU)IDC_LIST_FILES, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(g_app.listFiles, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_GRIDLINES);

            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH;
            const wchar_t* headers[] = { L"", L"Риск", L"Источник", L"Размер", L"Дней", L"Путь" };
            int widths[] = { 42, 150, 155, 105, 65, 620 };
            for (int i = 0; i < 6; ++i) {
                col.pszText = (LPWSTR)headers[i];
                col.cx = widths[i];
                ListView_InsertColumn(g_app.listFiles, i, &col);
            }

            g_app.edtDetail = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                0, 550, 1000, 140, hwnd, (HMENU)IDC_EDT_DETAIL, nullptr, nullptr);

            g_app.lblStats = CreateWindowW(L"STATIC", L"Готово", WS_CHILD | WS_VISIBLE, 16, 700, 700, 20, hwnd, (HMENU)IDC_LBL_STATS, nullptr, nullptr);
            g_app.progress = CreateWindowW(PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE, 740, 700, 220, 20, hwnd, (HMENU)IDC_PROGRESS, nullptr, nullptr);

            HWND children[] = {
                g_app.cmbDrive, g_app.btnRefresh, g_app.cmbProfile, g_app.btnScan, g_app.btnCancel,
                g_app.btnClean, g_app.btnCheckSafe, g_app.btnUncheck, g_app.edtFilter, g_app.chkDryRun,
                g_app.chkAge, g_app.chkGuarded, g_app.chkHideGuarded, g_app.listFiles, g_app.edtDetail,
                g_app.lblStats
            };
            for (HWND c : children) SendMessageW(c, WM_SETFONT, (WPARAM)hFont, TRUE);

            RefreshDrives();
            RECT rc{};
            GetClientRect(hwnd, &rc);
            LayoutControls(rc.right, rc.bottom);
            RunScan();
            return 0;
        }
        case WM_SIZE:
            LayoutControls(LOWORD(lParam), HIWORD(lParam));
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == IDC_BTN_REFRESH) RefreshDrives();
            else if (id == IDC_BTN_SCAN) RunScan();
            else if (id == IDC_BTN_CANCEL) g_app.cancelScan = true;
            else if (id == IDC_BTN_CLEAN) RunClean();
            else if (id == IDC_BTN_CHECK_SAFE) {
                for (int idx : g_app.filteredIndices) {
                    auto& it = g_app.allItems[idx];
                    it.checked = (it.risk.find(L"Осторожно") == std::wstring::npos);
                }
                InvalidateRect(g_app.listFiles, nullptr, TRUE);
                UpdateStats();
            } else if (id == IDC_BTN_UNCHECK) {
                for (int idx : g_app.filteredIndices) g_app.allItems[idx].checked = false;
                InvalidateRect(g_app.listFiles, nullptr, TRUE);
                UpdateStats();
            } else if (id == IDC_EDT_FILTER && code == EN_CHANGE) {
                ApplyFilterAndSort();
            } else if (id == IDC_CHK_HIDE_GUARDED) {
                ApplyFilterAndSort();
            } else if ((id == IDC_CMB_PROFILE || id == IDC_CMB_DRIVE) && code == CBN_SELCHANGE) {
                RunScan();
            }
            return 0;
        }
        case WM_NOTIFY: {
            NMHDR* hdr = (NMHDR*)lParam;
            if (hdr->idFrom == IDC_LIST_FILES) {
                if (hdr->code == LVN_GETDISPINFO) {
                    NMLVDISPINFOW* di = (NMLVDISPINFOW*)lParam;
                    int row = di->item.iItem;
                    if (row < 0 || row >= (int)g_app.filteredIndices.size()) return 0;
                    const auto& it = g_app.allItems[g_app.filteredIndices[row]];
                    static std::wstring tmpText;
                    if (di->item.mask & LVIF_TEXT) {
                        switch (di->item.iSubItem) {
                            case 1: tmpText = it.risk; break;
                            case 2: tmpText = it.source; break;
                            case 3: tmpText = FormatSize(it.size); break;
                            case 4: tmpText = std::to_wstring(it.ageDays); break;
                            case 5: tmpText = it.path; break;
                            default: tmpText.clear(); break;
                        }
                        di->item.pszText = (LPWSTR)tmpText.c_str();
                    }
                    if (di->item.mask & LVIF_STATE) {
                        di->item.stateMask = LVIS_STATEIMAGEMASK;
                        di->item.state = INDEXTOSTATEIMAGEMASK(it.checked ? 2 : 1);
                    }
                } else if (hdr->code == LVN_ITEMCHANGED) {
                    NMLISTVIEW* lv = (NMLISTVIEW*)lParam;
                    if ((lv->uChanged & LVIF_STATE) && ((lv->uNewState ^ lv->uOldState) & LVIS_STATEIMAGEMASK)) {
                        int row = lv->iItem;
                        if (row >= 0 && row < (int)g_app.filteredIndices.size()) {
                            bool newChk = (((lv->uNewState & LVIS_STATEIMAGEMASK) >> 12) - 1) != 0;
                            auto& it = g_app.allItems[g_app.filteredIndices[row]];
                            if (newChk && it.risk.find(L"Осторожно") != std::wstring::npos &&
                                SendMessageW(g_app.chkGuarded, BM_GETCHECK, 0, 0) != BST_CHECKED) {
                                it.checked = false;
                                ListView_SetItemState(g_app.listFiles, row, INDEXTOSTATEIMAGEMASK(1), LVIS_STATEIMAGEMASK);
                                MessageBoxW(hwnd, L"Guarded-путь защищён. Включите «Разрешить guarded-пути».", L"SysSweep C++", MB_OK | MB_ICONINFORMATION);
                            } else {
                                it.checked = newChk;
                            }
                            UpdateStats();
                        }
                    }
                    if (lv->iItem >= 0) ShowDetail(lv->iItem);
                } else if (hdr->code == LVN_COLUMNCLICK) {
                    NMLISTVIEW* lv = (NMLISTVIEW*)lParam;
                    if (lv->iSubItem >= 1 && lv->iSubItem <= 5) {
                        if (g_app.sortCol == lv->iSubItem) g_app.sortDesc = !g_app.sortDesc;
                        else { g_app.sortCol = lv->iSubItem; g_app.sortDesc = true; }
                        ApplyFilterAndSort();
                    }
                } else if (hdr->code == NM_DBLCLK) {
                    NMITEMACTIVATE* ia = (NMITEMACTIVATE*)lParam;
                    if (ia->iItem >= 0 && ia->iItem < (int)g_app.filteredIndices.size()) {
                        const auto& it = g_app.allItems[g_app.filteredIndices[ia->iItem]];
                        std::wstring args = L"/select,\"" + it.path + L"\"";
                        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                    }
                }
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        if (msg == WM_ERASEBKGND) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, GuardedTheme::BrushMain());
            return 1;
        }
        if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORBTN) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, GuardedTheme::FgText);
            SetBkColor(hdc, GuardedTheme::BgPanel);
            return reinterpret_cast<LRESULT>(GuardedTheme::BrushPanel());
        }
        if (msg == WM_NOTIFY) {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (hdr && hdr->code == NM_CUSTOMDRAW) {
                if (hdr->hwndFrom == g_app.listFiles) {
                 return GuardedTheme::HandleListCustomDraw(g_app.listFiles, lParam);
                }
                // if (hdr->idFrom == IDC_BTN_SCAN || hdr->idFrom == IDC_BTN_CLEAN) {
//     return GuardedTheme::HandleBtnCustomDraw(hwnd, static_cast<UINT>(hdr->idFrom), lParam);
// }
            }
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

WNDCLASSEXW wc{};
wc.cbSize = sizeof(wc);
wc.lpfnWndProc = WndProc;
wc.hInstance = hInstance;
wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
wc.hbrBackground = GuardedTheme::BrushMain();
wc.lpszClassName = L"SysSweepCppWnd";
RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"SysSweep C++ Native — Win32 Portable",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1220, 760,
        nullptr, nullptr, hInstance, nullptr
    );
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
