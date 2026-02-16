// winx_vista7.c - Vista/7 "Win+X-like" launcher (NO tray, Ctrl+Alt+X only)
// ANSI build
//
// Features:
//  - Hidden resident window
//  - Hotkey: Ctrl+Alt+X only (Win+X not used)
//  - Built-in admin tools (mmc/cpl) + INI custom items (cached, manual reload)
//  - Open INI in notepad
//  - If INI missing, create default:
//      [Menu]
//      Notepad=notepad.exe
//
// Build (MinGW):
//   gcc -Os -s -mwindows -o winx_vista7.exe winx_vista7.c -lshell32

#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_CLASS "WinXVista7MenuClass"
#define APP_TITLE "WinXVista7Menu"

#define HOTKEY_CAX_ID 1

// Built-in menu IDs
#define IDM_APPWIZ 1101
#define IDM_SYSDM 1102
#define IDM_NCPA 1103
#define IDM_CPANEL 1104

#define IDM_DEVMGMT 1111
#define IDM_DISKMGMT 1112
#define IDM_COMPMGMT 1113
#define IDM_EVENTVWR 1114
#define IDM_SERVICES 1115

#define IDM_TASKMGR 1121
#define IDM_CMD 1122
#define IDM_CMD_ADMIN 1123
#define IDM_EXPLORER 1124
#define IDM_SHOWDESKTOP 1125

#define IDM_RELOADINI 1130
#define IDM_OPENINI 1131

#define IDM_EXITAPP 1199

// Custom
#define IDM_CUSTOM_BASE 3000
#define MAX_CUSTOM 256

typedef struct _CUSTOM_ITEM
{
    UINT id;
    char *name;
    char *cmdline;
} CUSTOM_ITEM;

static CUSTOM_ITEM g_custom[MAX_CUSTOM];
static int g_customCount = 0;
static char g_iniPath[MAX_PATH];

// ---------------- memory helpers ----------------

static char *DupStr(const char *s)
{
    size_t n;
    char *p;
    if (!s)
        return NULL;
    n = strlen(s);
    p = (char *)malloc(n + 1);
    if (!p)
        return NULL;
    memcpy(p, s, n + 1);
    return p;
}

static void FreeCustomItems(void)
{
    int i;
    for (i = 0; i < g_customCount; i++)
    {
        if (g_custom[i].name)
            free(g_custom[i].name);
        if (g_custom[i].cmdline)
            free(g_custom[i].cmdline);
        g_custom[i].name = NULL;
        g_custom[i].cmdline = NULL;
        g_custom[i].id = 0;
    }
    g_customCount = 0;
}

// ---------------- INI path + default create ----------------

static void BuildIniPathNextToExe(void)
{
    char exe[MAX_PATH];
    char *p;

    exe[0] = 0;
    GetModuleFileName(NULL, exe, sizeof(exe));
    p = strrchr(exe, '\\');
    if (p)
        *(p + 1) = '\0';

    lstrcpyn(g_iniPath, exe, sizeof(g_iniPath));
    lstrcat(g_iniPath, "winx_vista7.ini");
}

static void EnsureIniExistsWithDefault(void)
{
    DWORD attr = GetFileAttributesA(g_iniPath);
    if (attr != 0xFFFFFFFF)
        return;

    {
        FILE *fp = fopen(g_iniPath, "wb");
        if (!fp)
            return;
        fputs("[Menu]\r\n", fp);
        fputs("Notepad=notepad.exe\r\n", fp);
        fclose(fp);
    }
}

// ---------------- command launch ----------------

static void LaunchCmdLine(const char *cmdline)
{
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    char buf[2048];

    if (!cmdline || !cmdline[0])
        return;

    lstrcpyn(buf, cmdline, sizeof(buf));
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcess(NULL, buf, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        DWORD e = GetLastError();
        char m[128];
        wsprintf(m, "CreateProcess failed: %lu", (unsigned long)e);
        MessageBox(NULL, m, "WinX", MB_OK | MB_ICONERROR);
        WinExec(cmdline, SW_SHOWNORMAL);
        return;
    }

    WinExec(cmdline, SW_SHOWNORMAL);
}

static void LaunchMscFromSystem32(const char *mscName)
{
    char sysdir[MAX_PATH];
    char mmcPath[MAX_PATH * 2];
    char mscPath[MAX_PATH * 2];
    char cmd[MAX_PATH * 4];

    if (GetSystemDirectoryA(sysdir, sizeof(sysdir)) == 0)
        return;

    lstrcpyn(mmcPath, sysdir, sizeof(mmcPath));
    lstrcat(mmcPath, "\\mmc.exe");

    lstrcpyn(mscPath, sysdir, sizeof(mscPath));
    lstrcat(mscPath, "\\");
    lstrcat(mscPath, mscName);

    // "...\mmc.exe" "...\devmgmt.msc"
    lstrcpyn(cmd, "\"", sizeof(cmd));
    lstrcat(cmd, mmcPath);
    lstrcat(cmd, "\" \"");
    lstrcat(cmd, mscPath);
    lstrcat(cmd, "\"");

    LaunchCmdLine(cmd);
}

static void ShellOpenFile(const char *verb, const char *file, const char *params)
{
    SHELLEXECUTEINFOA sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = verb;         // "open" or "runas"
    sei.lpFile = file;         // full path
    sei.lpParameters = params; // optional
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExA(&sei);
}

static void OpenMscFromSystem32_Shell(const char *mscName, int elevate)
{
    char sysdir[MAX_PATH];
    char mscPath[MAX_PATH * 2];

    if (GetSystemDirectoryA(sysdir, sizeof(sysdir)) == 0)
        return;

    lstrcpyn(mscPath, sysdir, sizeof(mscPath));
    lstrcat(mscPath, "\\");
    lstrcat(mscPath, mscName);

    // "open" だとそのまま、必要な場合は elevate=1 で UAC 昇格
    ShellOpenFile(elevate ? "runas" : "open", mscPath, NULL);
}

static void OpenIniInNotepad(void)
{
    char cmd[2048];
    lstrcpyn(cmd, "notepad.exe \"", sizeof(cmd));
    lstrcat(cmd, g_iniPath);
    lstrcat(cmd, "\"");
    LaunchCmdLine(cmd);
}

static void LaunchAsAdmin(const char *file, const char *params)
{
    // Vista/7 UAC elevation
    SHELLEXECUTEINFO sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = "runas";
    sei.lpFile = file;
    sei.lpParameters = params;
    sei.nShow = SW_SHOWNORMAL;

    ShellExecuteEx(&sei);
}

// ---------------- Show Desktop (minimize all) ----------------

typedef struct _MINCTX
{
    HWND self;
} MINCTX;

static BOOL CALLBACK EnumMinimizeProc(HWND hwnd, LPARAM lParam)
{
    MINCTX *ctx = (MINCTX *)lParam;

    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd))
        return TRUE;

    if (hwnd == ctx->self)
        return TRUE;

    // Exclude shell windows
    {
        char cls[64];
        cls[0] = 0;
        GetClassName(hwnd, cls, sizeof(cls));
        if (lstrcmp(cls, "Shell_TrayWnd") == 0)
            return TRUE;
        if (lstrcmp(cls, "Progman") == 0)
            return TRUE;
        if (lstrcmp(cls, "WorkerW") == 0)
            return TRUE;
    }

    if (GetWindow(hwnd, GW_OWNER) != NULL)
        return TRUE;

    if (IsIconic(hwnd))
        return TRUE;

    // filter to "normal app windows"
    {
        LONG ex = GetWindowLong(hwnd, GWL_EXSTYLE);
        LONG st = GetWindowLong(hwnd, GWL_STYLE);

        if (ex & WS_EX_TOOLWINDOW)
            return TRUE;
        if (st & WS_DISABLED)
            return TRUE;
        if (!(st & WS_CAPTION))
            return TRUE;
        if (!(st & WS_SYSMENU))
            return TRUE;
        if (!(st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))
            return TRUE;

        if (!(ex & WS_EX_APPWINDOW))
        {
            if (!(st & WS_OVERLAPPEDWINDOW))
                return TRUE;
        }
    }

    ShowWindow(hwnd, SW_MINIMIZE);
    return TRUE;
}

static void ShowDesktopMinimizeAll(HWND self)
{
    MINCTX ctx;
    ctx.self = self;
    EnumWindows(EnumMinimizeProc, (LPARAM)&ctx);
}

// ---------------- INI load (API -> fallback manual) ----------------

static void Trim(char *s)
{
    char *p, *e;
    if (!s)
        return;
    p = s;
    while (*p && (*p == ' ' || *p == '\t'))
        p++;
    if (p != s)
        memmove(s, p, lstrlen(p) + 1);
    e = s + lstrlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
        e--;
    *e = 0;
}

static int IEquals(const char *a, const char *b)
{
    char ca, cb;
    while (*a && *b)
    {
        ca = *a++;
        cb = *b++;
        if (ca >= 'a' && ca <= 'z')
            ca = (char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z')
            cb = (char)(cb - 'a' + 'A');
        if (ca != cb)
            return 0;
    }
    return (*a == 0 && *b == 0);
}

static char *FindEquals(char *s)
{
    unsigned char *p = (unsigned char *)s;
    while (*p)
    {
        if (*p == (unsigned char)'=')
            return (char *)p;
        if (p[0] == 0x81 && p[1] == 0x81)
            return (char *)p; // SJIS fullwidth '='
        p++;
    }
    return NULL;
}

static void LoadCustomItemsFromIni_Manual(void)
{
    FILE *fp;
    char line[1024];
    int inMenu = 0;

    FreeCustomItems();

    fp = fopen(g_iniPath, "rb");
    if (!fp)
        return;

    // skip UTF-8 BOM if any (harmless)
    {
        unsigned char bom[3];
        size_t n = fread(bom, 1, 3, fp);
        if (!(n == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF))
            fseek(fp, 0, SEEK_SET);
    }

    while (fgets(line, sizeof(line), fp))
    {
        char *p = line;
        char *q;

        if ((q = strchr(p, '\n')) != NULL)
            *q = 0;
        if ((q = strchr(p, '\r')) != NULL)
            *q = 0;

        Trim(p);
        if (!p[0])
            continue;
        if (p[0] == ';' || p[0] == '#')
            continue;

        if (p[0] == '[')
        {
            char *r = strchr(p, ']');
            if (r)
            {
                *r = 0;
                p++;
                Trim(p);
                inMenu = IEquals(p, "Menu");
            }
            continue;
        }

        if (!inMenu)
            continue;

        {
            char *eq = FindEquals(p);
            if (!eq)
                continue;

            if ((unsigned char)eq[0] == 0x81 && (unsigned char)eq[1] == 0x81)
            {
                *eq = 0;
                eq += 2;
            }
            else
            {
                *eq = 0;
                eq += 1;
            }

            Trim(p);
            Trim(eq);
            if (!p[0] || !eq[0])
                continue;

            if (g_customCount < MAX_CUSTOM)
            {
                g_custom[g_customCount].id = IDM_CUSTOM_BASE + g_customCount;
                g_custom[g_customCount].name = DupStr(p);
                g_custom[g_customCount].cmdline = DupStr(eq);
                if (g_custom[g_customCount].name && g_custom[g_customCount].cmdline)
                {
                    g_customCount++;
                }
                else
                {
                    if (g_custom[g_customCount].name)
                        free(g_custom[g_customCount].name);
                    if (g_custom[g_customCount].cmdline)
                        free(g_custom[g_customCount].cmdline);
                    g_custom[g_customCount].name = NULL;
                    g_custom[g_customCount].cmdline = NULL;
                }
            }
        }
    }

    fclose(fp);
}

static void LoadCustomItemsFromIni(void)
{
    char *buf;
    DWORD got;
    char *p;

    FreeCustomItems();

    buf = (char *)malloc(32768);
    if (!buf)
    {
        LoadCustomItemsFromIni_Manual();
        return;
    }

    buf[0] = 0;
    got = GetPrivateProfileSectionA("Menu", buf, 32768, g_iniPath);
    if (got <= 1)
    {
        free(buf);
        LoadCustomItemsFromIni_Manual();
        return;
    }

    p = buf;
    while (*p && g_customCount < MAX_CUSTOM)
    {
        char *eq = strchr(p, '=');
        if (eq && eq != p)
        {
            *eq = 0;
            {
                const char *name = p;
                const char *cmd = eq + 1;
                if (cmd[0])
                {
                    g_custom[g_customCount].id = IDM_CUSTOM_BASE + g_customCount;
                    g_custom[g_customCount].name = DupStr(name);
                    g_custom[g_customCount].cmdline = DupStr(cmd);
                    if (g_custom[g_customCount].name && g_custom[g_customCount].cmdline)
                    {
                        g_customCount++;
                    }
                    else
                    {
                        if (g_custom[g_customCount].name)
                            free(g_custom[g_customCount].name);
                        if (g_custom[g_customCount].cmdline)
                            free(g_custom[g_customCount].cmdline);
                        g_custom[g_customCount].name = NULL;
                        g_custom[g_customCount].cmdline = NULL;
                    }
                }
            }
        }
        p += lstrlen(p) + 1;
    }

    free(buf);
}

// ---------------- menu build/show ----------------

static HMENU BuildPowerMenu(void)
{
    HMENU hMenu = CreatePopupMenu();
    int i;
    if (!hMenu)
        return NULL;

    // Apps/Settings
    AppendMenu(hMenu, MF_STRING, IDM_APPWIZ, "&Programs and Features...");
    AppendMenu(hMenu, MF_STRING, IDM_SYSDM, "S&ystem");
    AppendMenu(hMenu, MF_STRING, IDM_NCPA, "&Network Connections");
    AppendMenu(hMenu, MF_STRING, IDM_CPANEL, "&Control Panel");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    // Admin Tools
    AppendMenu(hMenu, MF_STRING, IDM_DEVMGMT, "&Device Manager");
    AppendMenu(hMenu, MF_STRING, IDM_DISKMGMT, "Disk &Management");
    AppendMenu(hMenu, MF_STRING, IDM_COMPMGMT, "&Computer Management");
    AppendMenu(hMenu, MF_STRING, IDM_EVENTVWR, "&Event Viewer");
    AppendMenu(hMenu, MF_STRING, IDM_SERVICES, "&Services");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    // Utilities
    AppendMenu(hMenu, MF_STRING, IDM_TASKMGR, "Task &Manager");
    AppendMenu(hMenu, MF_STRING, IDM_CMD, "&Command Prompt");
    AppendMenu(hMenu, MF_STRING, IDM_CMD_ADMIN, "Command Prompt (&Admin)...");
    AppendMenu(hMenu, MF_STRING, IDM_EXPLORER, "&Explorer");
    AppendMenu(hMenu, MF_STRING, IDM_SHOWDESKTOP, "Show &Desktop");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    // INI ops
    AppendMenu(hMenu, MF_STRING, IDM_RELOADINI, "&Reload INI");
    AppendMenu(hMenu, MF_STRING, IDM_OPENINI, "Open &INI...");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    // Custom items (cached)
    if (g_customCount > 0)
    {
        AppendMenu(hMenu, MF_STRING | MF_GRAYED, 0, "-- Custom --");
        for (i = 0; i < g_customCount; i++)
        {
            AppendMenu(hMenu, MF_STRING, g_custom[i].id, g_custom[i].name);
        }
        AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    }

    AppendMenu(hMenu, MF_STRING, IDM_EXITAPP, "E&xit");
    return hMenu;
}

static void ShowPopupMenu(HWND hwnd, HMENU hMenu)
{
    POINT pt;
    if (!hMenu)
        return;

    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);

    TrackPopupMenu(
        hMenu,
        TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON,
        pt.x, pt.y,
        0,
        hwnd,
        NULL);

    PostMessage(hwnd, WM_NULL, 0, 0);
}

// ---------------- command handling ----------------

static void LaunchBuiltIn(UINT id, HWND hwnd)
{
    (void)hwnd;

    switch (id)
    {
    case IDM_APPWIZ:
        LaunchCmdLine("appwiz.cpl");
        break; // opens Programs and Features
    case IDM_SYSDM:
        LaunchCmdLine("control.exe sysdm.cpl");
        break;
    case IDM_NCPA:
        LaunchCmdLine("control.exe ncpa.cpl");
        break;
    case IDM_CPANEL:
        LaunchCmdLine("control.exe");
        break;

    case IDM_DEVMGMT:
        OpenMscFromSystem32_Shell("devmgmt.msc", 0);
        break;
    case IDM_EVENTVWR:
        OpenMscFromSystem32_Shell("eventvwr.msc", 0);
        break;
    case IDM_SERVICES:
        OpenMscFromSystem32_Shell("services.msc", 0);
        break;

    // これらは環境によって昇格が必要になりやすいので runas 推奨
    case IDM_DISKMGMT:
        OpenMscFromSystem32_Shell("diskmgmt.msc", 1);
        break;
    case IDM_COMPMGMT:
        OpenMscFromSystem32_Shell("compmgmt.msc", 1);
        break;

    case IDM_TASKMGR:
        LaunchCmdLine("taskmgr.exe");
        break;
    case IDM_CMD:
        LaunchCmdLine("cmd.exe");
        break;

    case IDM_CMD_ADMIN:
        // Elevate cmd.exe
        LaunchAsAdmin("cmd.exe", NULL);
        break;

    case IDM_EXPLORER:
        LaunchCmdLine("explorer.exe");
        break;

    default:
        break;
    }
}

static void OnCommand(HWND hwnd, UINT id)
{
    // Custom?
    if (id >= IDM_CUSTOM_BASE && id < (IDM_CUSTOM_BASE + MAX_CUSTOM))
    {
        int idx = (int)(id - IDM_CUSTOM_BASE);
        if (idx >= 0 && idx < g_customCount)
        {
            LaunchCmdLine(g_custom[idx].cmdline);
        }
        return;
    }

    switch (id)
    {
    case IDM_SHOWDESKTOP:
        ShowDesktopMinimizeAll(hwnd);
        break;

    case IDM_RELOADINI:
        LoadCustomItemsFromIni();
        break;

    case IDM_OPENINI:
        OpenIniInNotepad();
        break;

    case IDM_EXITAPP:
        DestroyWindow(hwnd);
        break;

    default:
        LaunchBuiltIn(id, hwnd);
        break;
    }
}

// ---------------- window proc ----------------

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
        RegisterHotKey(hwnd, HOTKEY_CAX_ID, MOD_CONTROL | MOD_ALT, 'X'); // Ctrl+Alt+X only
        return 0;

    case WM_HOTKEY:
        if (wParam == HOTKEY_CAX_ID)
        {
            HMENU m = BuildPowerMenu();
            ShowPopupMenu(hwnd, m);
            DestroyMenu(m);
        }
        return 0;

    case WM_COMMAND:
        OnCommand(hwnd, LOWORD(wParam));
        return 0;

    case WM_DESTROY:
        UnregisterHotKey(hwnd, HOTKEY_CAX_ID);
        FreeCustomItems();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ---------------- entry ----------------

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int nShowCmd)
{
    WNDCLASS wc;
    HWND hwnd;
    MSG msg;

    (void)hPrev;
    (void)lpCmdLine;
    (void)nShowCmd;

    BuildIniPathNextToExe();
    EnsureIniExistsWithDefault();
    LoadCustomItemsFromIni();

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = APP_CLASS;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    if (!RegisterClass(&wc))
        return 0;

    hwnd = CreateWindow(
        APP_CLASS, APP_TITLE,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 200, 120,
        NULL, NULL, hInst, NULL);
    if (!hwnd)
        return 0;

    ShowWindow(hwnd, SW_HIDE);
    UpdateWindow(hwnd);

    while (GetMessage(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return (int)msg.wParam;
}
