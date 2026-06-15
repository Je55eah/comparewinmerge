// comparewinmerge.cpp
#include "pch.h"
#include "PluginInterface.h"
#include <windows.h>
#include <string>
#include <vector>
#include <shlwapi.h>
#include <commctrl.h>

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "comctl32.lib")

const wchar_t PLUGIN_NAME[] = L"Compare with WinMerge";
FuncItem funcItem[2];
NppData nppData;

#define IDC_FILELIST  1001
#define IDC_WINMERGE  1002
#define IDC_CANCEL    1003
#define IDC_LABEL     1004

struct DialogState {
    std::vector<std::wstring> files;
    int checked[2] = { -1, -1 };
    std::wstring result1, result2;
    bool initializing = false;   // suppresses LVN_ITEMCHANGED during init
};

// ── helpers ───────────────────────────────────────────────────────────────────

std::wstring getWinMergePath()
{
    const wchar_t* paths[] = {
        L"C:\\Program Files\\WinMerge\\WinMergeU.exe",
        L"C:\\Program Files (x86)\\WinMerge\\WinMergeU.exe"
    };
    for (const auto& p : paths)
        if (PathFileExistsW(p)) return p;

    HKEY hKey;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\WinMergeU.exe",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t path[MAX_PATH]; DWORD size = sizeof(path);
        if (RegQueryValueExW(hKey, L"", NULL, NULL, (LPBYTE)path, &size) == ERROR_SUCCESS) {
            RegCloseKey(hKey); return path;
        }
        RegCloseKey(hKey);
    }
    return L"";
}

void launchWinMerge(const std::wstring& f1, const std::wstring& f2)
{
    std::wstring wm = getWinMergePath();
    if (wm.empty()) {
        MessageBoxW(NULL, L"WinMerge not found.\n\nInstall it from: https://winmerge.org",
                    PLUGIN_NAME, MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring cmd = L"\"" + wm + L"\"";
    if (!f1.empty()) cmd += L" \"" + f1 + L"\"";
    if (!f2.empty()) cmd += L" \"" + f2 + L"\"";
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(NULL, (LPWSTR)cmd.c_str(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    } else {
        MessageBoxW(NULL, L"Failed to launch WinMerge.", PLUGIN_NAME, MB_OK | MB_ICONERROR);
    }
}

std::wstring lowerFilename(const std::wstring& path)
{
    std::wstring s = path;
    size_t pos = s.find_last_of(L"\\/");
    if (pos != std::wstring::npos) s = s.substr(pos + 1);
    for (auto& c : s) c = towlower(c);
    return s;
}

std::vector<std::wstring> getOpenFiles()
{
    std::vector<std::wstring> files;
    int views[] = { MAIN_VIEW, SUB_VIEW };
    for (int view : views) {
        int count = (int)::SendMessage(nppData._nppHandle, NPPM_GETNBOPENFILES, 0,
            view == MAIN_VIEW ? PRIMARY_VIEW : SECOND_VIEW);
        for (int i = 0; i < count; i++) {
            UINT_PTR bufID = (UINT_PTR)::SendMessage(nppData._nppHandle,
                NPPM_GETBUFFERIDFROMPOS, (WPARAM)i, (LPARAM)view);
            if (!bufID) continue;
            wchar_t path[MAX_PATH] = {};
            ::SendMessage(nppData._nppHandle, NPPM_GETFULLPATHFROMBUFFERID,
                (WPARAM)bufID, (LPARAM)path);
            if (wcslen(path) > 0) files.push_back(path);
        }
    }
    return files;
}

// Returns full clipboard text as a single wstring (for the clipboard-content command)
std::wstring getClipboardText()
{
    std::wstring result;
    if (!OpenClipboard(NULL)) return result;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        wchar_t* text = (wchar_t*)GlobalLock(h);
        if (text) { result = text; GlobalUnlock(h); }
    }
    CloseClipboard();
    return result;
}

// Returns clipboard lines that might be file paths (for the file-select command)
std::vector<std::wstring> getClipboardPaths()
{
    std::vector<std::wstring> result;
    std::wstring full = getClipboardText();
    std::wstring current;
    for (wchar_t c : full) {
        if (c == L'\n' || c == L'\r' || c == L'\t' || c == L'|' || c == L';') {
            if (!current.empty()) { result.push_back(current); current.clear(); }
        } else {
            current += c;
        }
    }
    if (!current.empty()) result.push_back(current);
    return result;
}

int findInFiles(const std::vector<std::wstring>& files, const std::wstring& needle)
{
    std::wstring nl = needle;
    for (auto& c : nl) c = towlower(c);
    for (int i = 0; i < (int)files.size(); i++) {
        std::wstring fl = files[i];
        for (auto& c : fl) c = towlower(c);
        if (fl == nl) return i;
    }
    std::wstring needleName = lowerFilename(needle);
    for (int i = 0; i < (int)files.size(); i++) {
        if (lowerFilename(files[i]) == needleName) return i;
    }
    return -1;
}

// ── dialog ────────────────────────────────────────────────────────────────────

void applyChecks(DialogState* ds, HWND hList)
{
    int n = (int)ds->files.size();
    for (int i = 0; i < n; i++) {
        bool sel = (ds->checked[0] == i || ds->checked[1] == i);
        ListView_SetCheckState(hList, i, sel ? TRUE : FALSE);
    }
}

// Called whenever the user toggles a checkbox (not during init)
void onUserToggle(DialogState* ds, HWND hList, int idx, bool nowChecked)
{
    if (!nowChecked) {
        // Uncheck - always allowed
        if      (ds->checked[0] == idx) { ds->checked[0] = ds->checked[1]; ds->checked[1] = -1; }
        else if (ds->checked[1] == idx) { ds->checked[1] = -1; }
    } else {
        // Check - only if a slot is free; otherwise snap back
        if      (ds->checked[0] == -1) ds->checked[0] = idx;
        else if (ds->checked[1] == -1) ds->checked[1] = idx;
        else {
            // Snap back without re-entering this handler
            ds->initializing = true;
            ListView_SetCheckState(hList, idx, FALSE);
            ds->initializing = false;
            return;
        }
    }
    // Sync - suppress the resulting LVN_ITEMCHANGED notifications
    ds->initializing = true;
    applyChecks(ds, hList);
    ds->initializing = false;
}

INT_PTR CALLBACK DlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    static DialogState* ds = nullptr;

    switch (msg) {
    case WM_INITDIALOG: {
        ds = (DialogState*)lParam;
        HWND hList = GetDlgItem(hDlg, IDC_FILELIST);

        ListView_SetExtendedListViewStyle(hList,
            LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);

        LVCOLUMN col = {};
        col.mask = LVCF_WIDTH | LVCF_TEXT;
        RECT rc; GetClientRect(hList, &rc);
        col.cx = rc.right - GetSystemMetrics(SM_CXVSCROLL) - 2;
        col.pszText = (LPWSTR)L"File";
        ListView_InsertColumn(hList, 0, &col);

        // Insert items with notifications suppressed, then set checks all at once
        ds->initializing = true;
        for (int i = 0; i < (int)ds->files.size(); i++) {
            LVITEM item = {};
            item.mask = LVIF_TEXT;
            item.iItem = i;
            item.pszText = (LPWSTR)ds->files[i].c_str();
            ListView_InsertItem(hList, &item);
        }
        applyChecks(ds, hList);
        ds->initializing = false;

        EnableWindow(GetDlgItem(hDlg, IDC_WINMERGE), TRUE);
        return TRUE;
    }

    case WM_NOTIFY: {
        if (!ds || ds->initializing) break;
        NMHDR* nm = (NMHDR*)lParam;
        if (nm->idFrom != IDC_FILELIST) break;

        if (nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW* nml = (NMLISTVIEW*)lParam;
            if ((nml->uChanged & LVIF_STATE) &&
                ((nml->uNewState ^ nml->uOldState) & LVIS_STATEIMAGEMASK)) {
                bool nowChecked = ((nml->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
                onUserToggle(ds, nm->hwndFrom, nml->iItem, nowChecked);
            }
        }

        // Clicking anywhere on a row (not just the checkbox) toggles it
        if (nm->code == NM_CLICK) {
            NMITEMACTIVATE* nma = (NMITEMACTIVATE*)lParam;
            int idx = nma->iItem;
            if (idx >= 0) {
                HWND hList = nm->hwndFrom;
                bool cur = ListView_GetCheckState(hList, idx) != 0;
                ds->initializing = true;
                ListView_SetCheckState(hList, idx, cur ? FALSE : TRUE);
                ds->initializing = false;
                onUserToggle(ds, hList, idx, !cur);
            }
        }
        break;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_WINMERGE:
            if (ds->checked[0] != -1) ds->result1 = ds->files[ds->checked[0]];
            if (ds->checked[1] != -1) ds->result2 = ds->files[ds->checked[1]];
            EndDialog(hDlg, IDOK);
            break;
        case IDC_CANCEL:
        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;
    }
    return FALSE;
}

static std::vector<WORD> buildDialogTemplate()
{
    std::vector<BYTE> buf;
    auto push = [&](auto val) {
        const BYTE* p = (const BYTE*)&val;
        buf.insert(buf.end(), p, p + sizeof(val));
    };
    auto align4 = [&]() { while (buf.size() % 4) buf.push_back(0); };
    auto pushWStr = [&](const wchar_t* s) {
        while (*s) { push((WORD)*s); s++; }
        push((WORD)0);
    };
    auto pushEmpty = [&]() { push((WORD)0); };

    // Dialog: 600 wide x 300 tall dialog units
    push((DWORD)(DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU));
    push((DWORD)0);
    push((WORD)4);   // 4 controls
    push((short)0); push((short)0); push((short)600); push((short)300);
    pushEmpty();     // menu
    pushEmpty();     // class
    pushWStr(L"Compare with WinMerge");
    push((WORD)9);
    pushWStr(L"Segoe UI");
    align4();

    auto addControl = [&](DWORD style, DWORD exStyle,
                          short x, short y, short cx, short cy,
                          WORD id, const wchar_t* cls, const wchar_t* text) {
        align4();
        push((DWORD)(WS_CHILD | WS_VISIBLE | style));
        push((DWORD)exStyle);
        push(x); push(y); push(cx); push(cy);
        push((WORD)id);
        pushWStr(cls);
        pushWStr(text);
        push((WORD)0);
    };

    // Label
    addControl(SS_LEFT, 0,
               10, 8, 580, 10, IDC_LABEL,
               L"STATIC", L"Select up to 2 files to compare:");
    // ListView
    addControl(LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_VSCROLL,
               WS_EX_CLIENTEDGE,
               10, 22, 580, 240, IDC_FILELIST,
               L"SysListView32", L"");
    // WinMerge button
    addControl(BS_PUSHBUTTON | BS_DEFPUSHBUTTON, 0,
               420, 270, 80, 14, IDC_WINMERGE, L"BUTTON", L"WinMerge");
    // Cancel button
    addControl(BS_PUSHBUTTON, 0,
               510, 270, 80, 14, IDC_CANCEL, L"BUTTON", L"Cancel");

    std::vector<WORD> result(buf.size() / 2 + 1, 0);
    memcpy(result.data(), buf.data(), buf.size());
    return result;
}

void showFileSelectDialog(const std::vector<std::wstring>& files,
                          int presel0, int presel1)
{
    DialogState ds;
    ds.files    = files;
    ds.checked[0] = presel0;
    ds.checked[1] = presel1;

    auto tmpl = buildDialogTemplate();
    INT_PTR ret = DialogBoxIndirectParamW(
        (HINSTANCE)GetModuleHandleW(NULL),
        (LPCDLGTEMPLATEW)tmpl.data(),
        nppData._nppHandle,
        DlgProc,
        (LPARAM)&ds);

    if (ret == IDOK)
        launchWinMerge(ds.result1, ds.result2);
}

// ── command 1: compare open files ─────────────────────────────────────────────

void compareFiles()
{
    std::vector<std::wstring> files = getOpenFiles();
    if (files.empty()) {
        MessageBoxW(NULL, L"No files are open in Notepad++.",
                    PLUGIN_NAME, MB_OK | MB_ICONINFORMATION);
        return;
    }

    wchar_t currentPath[MAX_PATH] = {};
    ::SendMessage(nppData._nppHandle, NPPM_GETFULLCURRENTPATH, MAX_PATH, (LPARAM)currentPath);
    int focusIdx = findInFiles(files, currentPath);

    std::vector<std::wstring> clipPaths = getClipboardPaths();

    std::vector<int> clipMatches;
    for (auto& cp : clipPaths) {
        int idx = findInFiles(files, cp);
        if (idx != -1) {
            bool already = false;
            for (int m : clipMatches) if (m == idx) { already = true; break; }
            if (!already) clipMatches.push_back(idx);
        }
    }

    int presel0 = -1, presel1 = -1;

    if (clipMatches.size() >= 2) {
        launchWinMerge(files[clipMatches[0]], files[clipMatches[1]]);
        return;
    } else if (clipMatches.size() == 1) {
        presel0 = clipMatches[0];
        if (focusIdx != -1 && focusIdx != presel0)
            presel1 = focusIdx;
    } else {
        presel0 = focusIdx;
    }

    showFileSelectDialog(files, presel0, presel1);
}

// ── command 2: compare active file with clipboard content ─────────────────────

void compareWithClipboard()
{
    // Get the active file path
    wchar_t currentPath[MAX_PATH] = {};
    ::SendMessage(nppData._nppHandle, NPPM_GETFULLCURRENTPATH, MAX_PATH, (LPARAM)currentPath);
    if (wcslen(currentPath) == 0) {
        MessageBoxW(NULL, L"No active file in Notepad++.",
                    PLUGIN_NAME, MB_OK | MB_ICONWARNING);
        return;
    }

    // Get clipboard text — may be empty, which is fine: WinMerge opens with one pane
    std::wstring clipText = getClipboardText();

    // If clipboard is empty, open WinMerge with just the active file
    if (clipText.empty()) {
        launchWinMerge(currentPath, L"");
        return;
    }

    // Write clipboard content to a temp file with the same extension
    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tempDir);

    // Derive an extension from the active file
    std::wstring activePath = currentPath;
    std::wstring ext;
    size_t dotPos = activePath.find_last_of(L'.');
    if (dotPos != std::wstring::npos)
        ext = activePath.substr(dotPos); // e.g. ".cpp"

    wchar_t tempFile[MAX_PATH] = {};
    GetTempFileNameW(tempDir, L"wmc", 0, tempFile);

    // GetTempFileNameW creates a .tmp file; rename to correct extension
    std::wstring tempPath = tempFile;
    if (!ext.empty() && ext != L".tmp") {
        std::wstring newPath = tempPath.substr(0, tempPath.find_last_of(L'.')) + ext;
        // Try to rename; if it fails just use the .tmp name
        if (MoveFileW(tempPath.c_str(), newPath.c_str()))
            tempPath = newPath;
    }

    // Write as UTF-8 (WinMerge handles it well)
    HANDLE hFile = CreateFileW(tempPath.c_str(), GENERIC_WRITE, 0, NULL,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        MessageBoxW(NULL, L"Could not create temporary file for clipboard content.",
                    PLUGIN_NAME, MB_OK | MB_ICONERROR);
        return;
    }

    // Convert wstring to UTF-8
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, clipText.c_str(), -1,
                                      NULL, 0, NULL, NULL);
    std::vector<char> utf8(utf8Len);
    WideCharToMultiByte(CP_UTF8, 0, clipText.c_str(), -1,
                        utf8.data(), utf8Len, NULL, NULL);

    DWORD written = 0;
    // Write without the null terminator
    WriteFile(hFile, utf8.data(), utf8Len > 0 ? utf8Len - 1 : 0, &written, NULL);
    CloseHandle(hFile);

    launchWinMerge(currentPath, tempPath);
    // Note: temp file is intentionally left for WinMerge to open;
    // it will be cleaned up by the OS on next reboot or temp cleanup.
}

// ── exports ───────────────────────────────────────────────────────────────────

extern "C" __declspec(dllexport) const wchar_t* getName() {
    return PLUGIN_NAME;
}

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* nbF) {
    funcItem[0]._pFunc = compareFiles;
    lstrcpyW(funcItem[0]._itemName, L"Compare two files");

    funcItem[1]._pFunc = compareWithClipboard;
    lstrcpyW(funcItem[1]._itemName, L"Compare with clipboard");

    *nbF = 2;
    return funcItem;
}

extern "C" __declspec(dllexport) void setInfo(NppData data) { nppData = data; }
extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
extern "C" __declspec(dllexport) void beNotified(SCNotification*) {}
extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }