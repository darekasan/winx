// winx95_ini.c - Win95 compatible "Win+X-like" menu (hotkey only) + INI custom items
// MinGW.org GCC (ANSI, no Unicode)
// Build: gcc -Os -s -mwindows -o winx95.exe winx95_ini.c
//
// Features:
//  - Hidden resident window
//  - Ctrl+Alt+X shows a popup menu
//  - Menu has built-in items + custom items loaded from INI
//
// INI format (winx95.ini next to exe):
// [Menu]
// Notepad=notepad.exe
// Windows Folder=explorer.exe C:\WINDOWS
// FDISK (DOS)=command.com /k fdisk
//
// Notes:
//  - Uses GetPrivateProfileSectionA (<= about 32KB per section)
//  - Commands executed via CreateProcess (fallback to WinExec)

#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#define APP_CLASS "WinX95MenuClass"
#define APP_TITLE "WinX95Menu"

#define HOTKEY_ID 1

// Built-in menu IDs
#define IDM_APPWIZ 1101
#define IDM_CPANEL 1102
#define IDM_SYSDM 1103
#define IDM_NET 1104
#define IDM_CMD 1105
#define IDM_CMDK 1106
#define IDM_TASKMAN 1107
#define IDM_SCANDISK 1108
#define IDM_DEFRAG 1109
#define IDM_FDISK 1110
#define IDM_EXPLORER 1111
#define IDM_STARTMENU 1113
#define IDM_SHOWDESKTOP 1114
#define IDM_EXITAPP 1199

#define IDM_RELOADINI 1120
#define IDM_OPENINI 1121

// Dynamic custom command base
#define IDM_CUSTOM_BASE 3000
#define MAX_CUSTOM 256

typedef struct _CUSTOM_ITEM
{
    UINT id;
    char *name;    // menu label
    char *cmdline; // command line
} CUSTOM_ITEM;

static HINSTANCE g_hInst = NULL;

static CUSTOM_ITEM g_custom[MAX_CUSTOM];
static int g_customCount = 0;
static char g_iniPath[MAX_PATH];

// ---------- helpers ----------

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

// '=' or fullwidth '＝' (Shift-JIS 0x81 0x81)
static char *FindEquals(char *s)
{
    unsigned char *p = (unsigned char *)s;
    while (*p)
    {
        if (*p == (unsigned char)'=')
            return (char *)p;
        if (p[0] == 0x81 && p[1] == 0x81)
            return (char *)p;
        p++;
    }
    return NULL;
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

static void BuildIniPathNextToExe(void)
{
    char exe[MAX_PATH];
    char *p;

    exe[0] = 0;
    GetModuleFileName(NULL, exe, sizeof(exe));

    // strip filename
    p = strrchr(exe, '\\');
    if (p)
        *(p + 1) = '\0';

    lstrcpyn(g_iniPath, exe, sizeof(g_iniPath));
    lstrcat(g_iniPath, "winx95.ini");
}

static void LaunchCmdLine(const char *cmdline)
{
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    char buf[1024];

    if (!cmdline || !cmdline[0])
        return;

    // CreateProcess requires writable buffer for lpCommandLine
    lstrcpyn(buf, cmdline, sizeof(buf));

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (CreateProcess(
            NULL, // application name (parsed from command line)
            buf,  // command line (mutable)
            NULL, NULL,
            FALSE,
            0,
            NULL, NULL,
            &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return;
    }

    // Fallback
    WinExec(cmdline, SW_SHOWNORMAL);
}

static void OpenStartMenu(void)
{
    keybd_event(VK_CONTROL, 0, 0, 0);
    keybd_event(VK_ESCAPE, 0, 0, 0);
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
}

// ----- Show Desktop minimize-all (your fixed version should be here) -----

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

// ---------- INI load ----------

static void LoadCustomItemsFromIni_Manual(void)
{
    FILE *fp;
    char line[1024];
    int inMenu = 0;

    FreeCustomItems();

    fp = fopen(g_iniPath, "rb");
    if (!fp)
        return;

    // (保険) UTF-8 BOM があれば飛ばす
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
                Trim(p); // [ Menu ] も許容
                inMenu = IEquals(p, "Menu");
            }
            continue;
        }

        if (!inMenu)
            continue;

        // key=value
        {
            char *eq = FindEquals(p);
            if (!eq)
                continue;

            if ((unsigned char)eq[0] == 0x81 && (unsigned char)eq[1] == 0x81)
            {
                *eq = 0;
                eq += 2; // 全角＝
            }
            else
            {
                *eq = 0;
                eq += 1; // 半角=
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
        return;

    buf[0] = 0;
    got = GetPrivateProfileSectionA("Menu", buf, 32768, g_iniPath);

    if (got <= 1)
    {
        free(buf);
        LoadCustomItemsFromIni_Manual(); // ★フォールバック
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

static void EnsureIniExistsWithDefault(void)
{
    // If INI doesn't exist, create it with a default [Menu] section.
    DWORD attr = GetFileAttributesA(g_iniPath);
    if (attr != 0xFFFFFFFF)
    {
        // Exists (or at least path is valid)
        return;
    }

    {
        FILE *fp = fopen(g_iniPath, "wb");
        if (!fp)
            return; // If we can't create, just continue without INI.

        // Write default content (CRLF for Windows)
        fputs("[Menu]\r\n", fp);
        fputs("Notepad=notepad.exe\r\n", fp);

        fclose(fp);
    }
}

// ---------- menu ----------

static HMENU BuildPowerMenu(void)
{
    HMENU hMenu = CreatePopupMenu();
    int i;

    if (!hMenu)
        return NULL;

    // Built-ins
    AppendMenu(hMenu, MF_STRING, IDM_APPWIZ, "Installed &Apps...");
    AppendMenu(hMenu, MF_STRING, IDM_CPANEL, "&Control Panel");
    AppendMenu(hMenu, MF_STRING, IDM_SYSDM, "S&ystem");
    AppendMenu(hMenu, MF_STRING, IDM_NET, "&Network");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    AppendMenu(hMenu, MF_STRING, IDM_CMD, "MS-&DOS Prompt");
    AppendMenu(hMenu, MF_STRING, IDM_CMDK, "MS-DOS Prompt (&Keep)");
    AppendMenu(hMenu, MF_STRING, IDM_TASKMAN, "&Close Program...");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    AppendMenu(hMenu, MF_STRING, IDM_SCANDISK, "Scan&Disk");
    AppendMenu(hMenu, MF_STRING, IDM_DEFRAG, "De&frag");
    AppendMenu(hMenu, MF_STRING, IDM_FDISK, "&FDISK (DOS)");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);

    AppendMenu(hMenu, MF_STRING, IDM_EXPLORER, "&Explorer");
    AppendMenu(hMenu, MF_STRING, IDM_STARTMENU, "Start &Menu");
    AppendMenu(hMenu, MF_STRING, IDM_SHOWDESKTOP, "Show &Desktop");

    // Custom items (cached)
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, IDM_RELOADINI, "&Reload INI");
    AppendMenu(hMenu, MF_STRING, IDM_OPENINI, "Open &INI...");

    if (g_customCount > 0)
    {
        AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenu(hMenu, MF_STRING | MF_GRAYED, 0, "-- Custom --");
        for (i = 0; i < g_customCount; i++)
        {
            AppendMenu(hMenu, MF_STRING, g_custom[i].id, g_custom[i].name);
        }
    }

    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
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

// ---------- command handling ----------

static void OnCommand(HWND hwnd, UINT id)
{
    int idx;

    // Custom?
    if (id >= IDM_CUSTOM_BASE && id < (IDM_CUSTOM_BASE + MAX_CUSTOM))
    {
        idx = (int)(id - IDM_CUSTOM_BASE);
        if (idx >= 0 && idx < g_customCount)
        {
            LaunchCmdLine(g_custom[idx].cmdline);
        }
        return;
    }

    switch (id)
    {
    case IDM_APPWIZ:
        LaunchCmdLine("control.exe appwiz.cpl");
        break;
    case IDM_CPANEL:
        LaunchCmdLine("control.exe");
        break;
    case IDM_SYSDM:
        LaunchCmdLine("control.exe sysdm.cpl");
        break;
    case IDM_NET:
        LaunchCmdLine("control.exe netcpl.cpl");
        break;

    case IDM_CMD:
        LaunchCmdLine("command.com");
        break;
    case IDM_CMDK:
        LaunchCmdLine("command.com /k");
        break;
    case IDM_TASKMAN:
        LaunchCmdLine("taskman.exe");
        break;

    case IDM_SCANDISK:
        LaunchCmdLine("scandskw.exe");
        break;
    case IDM_DEFRAG:
        LaunchCmdLine("defrag.exe");
        break;
    case IDM_FDISK:
        LaunchCmdLine("command.com /k fdisk");
        break;

    case IDM_EXPLORER:
        LaunchCmdLine("explorer.exe");
        break;
    case IDM_STARTMENU:
        OpenStartMenu();
        break;
    case IDM_SHOWDESKTOP:
        ShowDesktopMinimizeAll(hwnd);
        break;

    case IDM_RELOADINI:
        LoadCustomItemsFromIni();
        break;
    case IDM_OPENINI:
    {
        char cmd[1024];
        // notepad.exe "C:\path\to\winx95.ini"
        lstrcpyn(cmd, "notepad.exe \"", sizeof(cmd));
        lstrcat(cmd, g_iniPath);
        lstrcat(cmd, "\"");
        LaunchCmdLine(cmd);
        break;
    }

    case IDM_EXITAPP:
        DestroyWindow(hwnd);
        break;
    default:
        break;
    }
}

// ---------- window ----------

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
        RegisterHotKey(hwnd, HOTKEY_ID, MOD_CONTROL | MOD_ALT, 'X');
        return 0;

    case WM_HOTKEY:
        if (wParam == HOTKEY_ID)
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
        UnregisterHotKey(hwnd, HOTKEY_ID);
        FreeCustomItems();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int nShowCmd)
{
    WNDCLASS wc;
    HWND hwnd;
    MSG msg;

    (void)hPrev;
    (void)lpCmdLine;
    (void)nShowCmd;
    g_hInst = hInst;

    BuildIniPathNextToExe();
    EnsureIniExistsWithDefault();
    LoadCustomItemsFromIni(); // 手動リロード方式ならここで1回だけ読み込む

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
