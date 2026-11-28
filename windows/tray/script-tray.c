#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <wchar.h>
#include <stdlib.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

#define WM_TRAYICON          (WM_APP + 1)
#define TRAY_ICON_ID         1
#define TIMER_CONFIRM_REBOOT 101

#define CMD_MENU_REFRESH     201
#define CMD_MENU_QUIT        202

#define MAX_MODES            4
#define MAX_DISPLAYS         3
#define MAX_HITBOXES         24

typedef struct {
    const wchar_t *label;
    DWORD width;
    DWORD height;
    DWORD hz;
} DisplayModeOpt;

typedef struct {
    const wchar_t *hwId;
    const wchar_t *title;
    const wchar_t *subtitle;
    int optCount;
    DisplayModeOpt opts[MAX_MODES];
} DisplayProfile;

typedef struct {
    int profileIdx;
    wchar_t gdiName[CCHDEVICENAME];
    int validCount;
    DisplayModeOpt validOpts[MAX_MODES];
    int activeOptIdx;
} ActiveDisplay;

typedef enum {
    HB_DISPLAY_OPT = 1,
    HB_DOTGIT,
    HB_CLASHSYNC,
    HB_CLASHGIT,
    HB_PGEN,
    HB_REBOOT
} HitKind;

typedef struct {
    RECT rc;
    HitKind kind;
    int dispIdx;
    int optIdx;
    const wchar_t *label;
    BOOL active;
} HitBox;

static const DisplayProfile kProfiles[MAX_DISPLAYS] = {
    {
        L"IVO8C45",
        L"IVO8C45",
        L"2240\u00D71400",
        2,
        {
            { L"75 Hz", 2240, 1400, 75 },
            { L"60 Hz", 2240, 1400, 60 }
        }
    },
    {
        L"ACR0335",
        L"V226HQL",
        L"1920\u00D71080",
        3,
        {
            { L"76 Hz", 1920, 1080, 76 },
            { L"70 Hz", 1920, 1080, 70 },
            { L"60 Hz", 1920, 1080, 60 }
        }
    },
    {
        L"GSM0001",
        L"LG TV",
        L"1920\u00D71080",
        3,
        {
            { L"68 Hz", 1920, 1080, 68 },
            { L"60 Hz", 1920, 1080, 60 },
            { L"30 Hz", 1920, 1080, 30 }
        }
    }
};

static HINSTANCE g_hInst = NULL;
static HWND g_hwnd = NULL;
static HICON g_trayIcon = NULL;
static NOTIFYICONDATAW g_nid = {0};
static UINT g_msgTaskbarCreated = 0;

static wchar_t g_winBinDir[MAX_PATH] = {0};

static ActiveDisplay g_activeDisplays[MAX_DISPLAYS];
static int g_activeDisplayCount = 0;

typedef struct {
    RECT titleRc;
    RECT subRc;
    RECT pillGroupRc;
    const wchar_t *title;
    const wchar_t *subtitle;
} DisplayRowLayout;

static DisplayRowLayout g_dispRows[MAX_DISPLAYS];
static int g_dispRowCount = 0;
static int g_divY[2] = { -1, -1 };
static int g_divCount = 0;

static HitBox g_hitBoxes[MAX_HITBOXES];
static int g_hitBoxCount = 0;

static int g_hoverIdx = -1;
static int g_pressIdx = -1;
static BOOL g_trackingMouse = FALSE;
static BOOL g_confirmingReboot = FALSE;
static ULONGLONG g_lastHideTick = 0;

static int g_popupW = 0;
static int g_popupH = 0;
static UINT g_dpi = 96;

static HFONT g_fontTitle = NULL;
static HFONT g_fontSub = NULL;
static HFONT g_fontBtn = NULL;
static HFONT g_fontBtnBold = NULL;
static HFONT g_fontPill = NULL;
static HFONT g_fontPillBold = NULL;

static int ScalePx(int dip) {
    return MulDiv(dip, (int)g_dpi, 96);
}

static void DestroyFonts(void) {
    if (g_fontTitle) { DeleteObject(g_fontTitle); g_fontTitle = NULL; }
    if (g_fontSub) { DeleteObject(g_fontSub); g_fontSub = NULL; }
    if (g_fontBtn) { DeleteObject(g_fontBtn); g_fontBtn = NULL; }
    if (g_fontBtnBold) { DeleteObject(g_fontBtnBold); g_fontBtnBold = NULL; }
    if (g_fontPill) { DeleteObject(g_fontPill); g_fontPill = NULL; }
    if (g_fontPillBold) { DeleteObject(g_fontPillBold); g_fontPillBold = NULL; }
}

static HFONT MakeFont(int dipSize, int weight) {
    HFONT f = CreateFontW(
        -ScalePx(dipSize), 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text"
    );
    if (!f) {
        f = CreateFontW(
            -ScalePx(dipSize), 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );
    }
    return f;
}

static void EnsureFonts(UINT dpi) {
    if (g_fontTitle && g_dpi == dpi) return;
    g_dpi = dpi ? dpi : 96;
    DestroyFonts();
    g_fontTitle    = MakeFont(13, FW_SEMIBOLD);
    g_fontSub      = MakeFont(11, FW_NORMAL);
    g_fontBtn      = MakeFont(13, FW_NORMAL);
    g_fontBtnBold  = MakeFont(13, FW_SEMIBOLD);
    g_fontPill     = MakeFont(12, FW_NORMAL);
    g_fontPillBold = MakeFont(12, FW_SEMIBOLD);
}

static BOOL ContainsCaseInsensitiveW(const wchar_t *haystack, const wchar_t *needle) {
    if (!haystack || !needle || !*needle) return FALSE;
    size_t nlen = wcslen(needle);
    for (const wchar_t *p = haystack; *p; p++) {
        if (_wcsnicmp(p, needle, nlen) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

static HICON CreateTrayIcon(void) {
    const int w = 32, h = 32;
    BITMAPV5HEADER bi = {0};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    DWORD *pixels = NULL;
    HDC hdc = GetDC(NULL);
    HBITMAP hColor = CreateDIBSection(hdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    ReleaseDC(NULL, hdc);
    if (!hColor || !pixels) return NULL;

    for (int i = 0; i < w * h; i++) pixels[i] = 0;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int dx = (x < 7) ? (7 - x) : (x > 24 ? x - 24 : 0);
            int dy = (y < 7) ? (7 - y) : (y > 24 ? y - 24 : 0);
            int inOuter = (x >= 3 && x <= 28 && y >= 3 && y <= 28 && (dx * dx + dy * dy <= 16));
            int inInner = (x >= 6 && x <= 25 && y >= 6 && y <= 25 && (dx * dx + dy * dy <= 2));

            if (inOuter && !inInner) {
                pixels[y * w + x] = 0xFFF2F2F7;
            } else if (inInner) {
                pixels[y * w + x] = 0x331E1E24;
            }
        }
    }

    // Two crisp horizontal bars + active accent dot inside frame
    for (int y = 11; y <= 13; y++) {
        for (int x = 9; x <= 22; x++) {
            pixels[y * w + x] = (x >= 18) ? 0xFF3B82F6 : 0xFFF2F2F7;
        }
    }
    for (int y = 18; y <= 20; y++) {
        for (int x = 9; x <= 22; x++) {
            pixels[y * w + x] = (x <= 13) ? 0xFF3B82F6 : 0xFFF2F2F7;
        }
    }

    BYTE maskBits[32 * 4] = {0};
    HBITMAP hMask = CreateBitmap(w, h, 1, 1, maskBits);
    ICONINFO ii = {0};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hMask);
    DeleteObject(hColor);
    return hIcon;
}

static void RefreshDisplays(void) {
    g_activeDisplayCount = 0;

    UINT32 numPaths = 0, numModes = 0;
    DISPLAYCONFIG_PATH_INFO *paths = NULL;
    DISPLAYCONFIG_MODE_INFO *modes = NULL;
    LONG status = ERROR_SUCCESS;

    for (int attempt = 0; attempt < 3; attempt++) {
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) != ERROR_SUCCESS) {
            return;
        }
        if (numPaths == 0) return;

        free(paths);
        free(modes);
        paths = (DISPLAYCONFIG_PATH_INFO *)calloc(numPaths, sizeof(DISPLAYCONFIG_PATH_INFO));
        modes = (DISPLAYCONFIG_MODE_INFO *)calloc(numModes ? numModes : 1, sizeof(DISPLAYCONFIG_MODE_INFO));
        if (!paths || !modes) {
            free(paths);
            free(modes);
            return;
        }

        status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &numPaths, paths, &numModes, modes, NULL);
        if (status == ERROR_SUCCESS) break;
        if (status != ERROR_INSUFFICIENT_BUFFER) {
            free(paths);
            free(modes);
            return;
        }
    }
    if (status != ERROR_SUCCESS) {
        free(paths);
        free(modes);
        return;
    }

    typedef struct {
        wchar_t gdiName[CCHDEVICENAME];
        wchar_t devicePath[128];
    } PathEntry;

    PathEntry *entries = (PathEntry *)calloc(numPaths, sizeof(PathEntry));
    UINT32 entryCount = 0;
    if (entries) {
        for (UINT32 i = 0; i < numPaths; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src = {0};
            src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            src.header.size = sizeof(src);
            src.header.adapterId = paths[i].sourceInfo.adapterId;
            src.header.id = paths[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS) continue;

            DISPLAYCONFIG_TARGET_DEVICE_NAME tgt = {0};
            tgt.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            tgt.header.size = sizeof(tgt);
            tgt.header.adapterId = paths[i].targetInfo.adapterId;
            tgt.header.id = paths[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&tgt.header) != ERROR_SUCCESS) continue;

            wcsncpy_s(entries[entryCount].gdiName, CCHDEVICENAME, src.viewGdiDeviceName, _TRUNCATE);
            wcsncpy_s(entries[entryCount].devicePath, 128, tgt.monitorDevicePath, _TRUNCATE);
            entryCount++;
        }
    }

    free(paths);
    free(modes);
    if (!entries) return;

    for (int p = 0; p < MAX_DISPLAYS; p++) {
        wchar_t needle[32];
        _snwprintf_s(needle, _countof(needle), _TRUNCATE, L"#%s#", kProfiles[p].hwId);

        const wchar_t *matchedGdi = NULL;
        for (UINT32 e = 0; e < entryCount; e++) {
            if (ContainsCaseInsensitiveW(entries[e].devicePath, needle)) {
                matchedGdi = entries[e].gdiName;
                break;
            }
        }
        if (!matchedGdi || !*matchedGdi) continue;

        DEVMODEW curDm = {0};
        curDm.dmSize = sizeof(curDm);
        if (!EnumDisplaySettingsExW(matchedGdi, ENUM_CURRENT_SETTINGS, &curDm, 0) || curDm.dmPelsWidth == 0) {
            continue;
        }

        BOOL optValid[MAX_MODES] = { FALSE };
        DEVMODEW dm = {0};
        dm.dmSize = sizeof(dm);
        for (DWORD m = 0; EnumDisplaySettingsExW(matchedGdi, m, &dm, 0); m++) {
            for (int o = 0; o < kProfiles[p].optCount; o++) {
                const DisplayModeOpt *opt = &kProfiles[p].opts[o];
                if (dm.dmPelsWidth == opt->width &&
                    dm.dmPelsHeight == opt->height &&
                    dm.dmDisplayFrequency == opt->hz) {
                    optValid[o] = TRUE;
                }
            }
            ZeroMemory(&dm, sizeof(dm));
            dm.dmSize = sizeof(dm);
        }

        ActiveDisplay ad = {0};
        ad.profileIdx = p;
        wcsncpy_s(ad.gdiName, CCHDEVICENAME, matchedGdi, _TRUNCATE);
        ad.activeOptIdx = -1;

        for (int o = 0; o < kProfiles[p].optCount; o++) {
            if (optValid[o]) {
                ad.validOpts[ad.validCount++] = kProfiles[p].opts[o];
            }
        }
        if (ad.validCount == 0) continue;

        for (int o = 0; o < ad.validCount; o++) {
            if (curDm.dmPelsWidth == ad.validOpts[o].width &&
                curDm.dmPelsHeight == ad.validOpts[o].height &&
                curDm.dmDisplayFrequency == ad.validOpts[o].hz) {
                ad.activeOptIdx = o;
                break;
            }
        }
        if (ad.activeOptIdx < 0) {
            for (int o = 0; o < ad.validCount; o++) {
                int diff = (int)curDm.dmDisplayFrequency - (int)ad.validOpts[o].hz;
                if (diff < 0) diff = -diff;
                if (curDm.dmPelsWidth == ad.validOpts[o].width &&
                    curDm.dmPelsHeight == ad.validOpts[o].height &&
                    diff == 1) {
                    ad.activeOptIdx = o;
                    break;
                }
            }
        }

        g_activeDisplays[g_activeDisplayCount++] = ad;
    }

    free(entries);
}

static void AddHitBox(RECT rc, HitKind kind, int dispIdx, int optIdx, const wchar_t *label, BOOL active) {
    if (g_hitBoxCount >= MAX_HITBOXES) return;
    HitBox *hb = &g_hitBoxes[g_hitBoxCount++];
    hb->rc = rc;
    hb->kind = kind;
    hb->dispIdx = dispIdx;
    hb->optIdx = optIdx;
    hb->label = label;
    hb->active = active;
}

static void BuildLayout(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    EnsureFonts(dpi);

    g_hitBoxCount = 0;
    g_dispRowCount = 0;
    g_divCount = 0;

    int pad = ScalePx(10);
    int cardW = ScalePx(312);
    int contentW = cardW - pad * 2;
    int y = pad;

    if (g_activeDisplayCount > 0) {
        int rowH = ScalePx(42);
        int pillW = ScalePx(48);
        int pillH = ScalePx(26);
        int pillGap = ScalePx(2);
        int groupPad = ScalePx(3);

        for (int d = 0; d < g_activeDisplayCount; d++) {
            ActiveDisplay *ad = &g_activeDisplays[d];
            const DisplayProfile *prof = &kProfiles[ad->profileIdx];

            int nOpts = ad->validCount;
            int groupW = groupPad * 2 + nOpts * pillW + (nOpts > 1 ? (nOpts - 1) * pillGap : 0);
            int groupH = pillH + groupPad * 2;
            int groupX = cardW - pad - groupW;
            int groupY = y + (rowH - groupH) / 2;

            DisplayRowLayout *dr = &g_dispRows[g_dispRowCount++];
            dr->title = prof->title;
            dr->subtitle = prof->subtitle;
            dr->titleRc = (RECT){ pad + ScalePx(4), y + ScalePx(4), groupX - ScalePx(8), y + ScalePx(22) };
            dr->subRc   = (RECT){ pad + ScalePx(4), y + ScalePx(22), groupX - ScalePx(8), y + ScalePx(38) };
            dr->pillGroupRc = (RECT){ groupX, groupY, groupX + groupW, groupY + groupH };

            int px = groupX + groupPad;
            int py = groupY + groupPad;
            for (int o = 0; o < nOpts; o++) {
                RECT pr = { px, py, px + pillW, py + pillH };
                AddHitBox(pr, HB_DISPLAY_OPT, d, o, ad->validOpts[o].label, (o == ad->activeOptIdx));
                px += pillW + pillGap;
            }

            y += rowH + ScalePx(4);
        }

        y += ScalePx(4);
        g_divY[g_divCount++] = y;
        y += ScalePx(9);
    }

    int btnH = ScalePx(34);
    int btnGap = ScalePx(6);

    AddHitBox((RECT){ pad, y, pad + contentW, y + btnH }, HB_DOTGIT, -1, -1, L"Dotgit", FALSE);
    y += btnH + btnGap;

    int halfW = (contentW - btnGap) / 2;
    AddHitBox((RECT){ pad, y, pad + halfW, y + btnH }, HB_CLASHSYNC, -1, -1, L"Clash Sync", FALSE);
    AddHitBox((RECT){ pad + halfW + btnGap, y, pad + contentW, y + btnH }, HB_CLASHGIT, -1, -1, L"Clash Git", FALSE);
    y += btnH + btnGap;

    AddHitBox((RECT){ pad, y, pad + contentW, y + btnH }, HB_PGEN, -1, -1, L"Pgen", FALSE);
    y += btnH + ScalePx(8);

    g_divY[g_divCount++] = y;
    y += ScalePx(9);

    AddHitBox((RECT){ pad, y, pad + contentW, y + btnH }, HB_REBOOT, -1, -1, L"Reboot to Linux", FALSE);
    y += btnH + pad;

    g_popupW = cardW;
    g_popupH = y;
}

static void HidePopup(HWND hwnd, BOOL recordTick) {
    KillTimer(hwnd, TIMER_CONFIRM_REBOOT);
    g_confirmingReboot = FALSE;
    g_hoverIdx = -1;
    g_pressIdx = -1;
    if (IsWindowVisible(hwnd)) {
        ShowWindow(hwnd, SW_HIDE);
        if (recordTick) {
            g_lastHideTick = GetTickCount64();
        }
    }
}

static void PositionPopup(HWND hwnd, int *outX, int *outY) {
    POINT anchor = {0};
    RECT rcIcon = {0};
    NOTIFYICONIDENTIFIER nii = {0};
    nii.cbSize = sizeof(nii);
    nii.hWnd = hwnd;
    nii.uID = TRAY_ICON_ID;

    if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &rcIcon))) {
        anchor.x = (rcIcon.left + rcIcon.right) / 2;
        anchor.y = (rcIcon.top + rcIcon.bottom) / 2;
    } else {
        GetCursorPos(&anchor);
    }

    HMONITOR hMon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);

    int margin = ScalePx(8);
    int x = anchor.x - g_popupW / 2;
    if (x < mi.rcWork.left + margin) x = mi.rcWork.left + margin;
    if (x + g_popupW > mi.rcWork.right - margin) x = mi.rcWork.right - margin - g_popupW;

    int y = mi.rcWork.bottom - margin - g_popupH;
    if (anchor.y < (mi.rcWork.top + mi.rcWork.bottom) / 2 && mi.rcWork.top > mi.rcMonitor.top) {
        y = mi.rcWork.top + margin;
    }
    if (y < mi.rcWork.top + margin) y = mi.rcWork.top + margin;

    *outX = x;
    *outY = y;
}

static void ShowPopup(HWND hwnd) {
    RefreshDisplays();
    BuildLayout(hwnd);

    int x = 0, y = 0;
    PositionPopup(hwnd, &x, &y);

    g_hoverIdx = -1;
    g_pressIdx = -1;
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, g_popupW, g_popupH, SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void ApplyDisplayMode(HWND hwnd, int dispIdx, int optIdx) {
    if (dispIdx < 0 || dispIdx >= g_activeDisplayCount) return;
    ActiveDisplay *ad = &g_activeDisplays[dispIdx];
    if (optIdx < 0 || optIdx >= ad->validCount) return;

    const DisplayModeOpt *opt = &ad->validOpts[optIdx];
    DEVMODEW dm = {0};
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsExW(ad->gdiName, ENUM_CURRENT_SETTINGS, &dm, 0)) return;

    dm.dmPelsWidth = opt->width;
    dm.dmPelsHeight = opt->height;
    dm.dmDisplayFrequency = opt->hz;
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;

    if (ChangeDisplaySettingsExW(ad->gdiName, &dm, NULL, CDS_TEST, NULL) != DISP_CHANGE_SUCCESSFUL) {
        return;
    }
    ChangeDisplaySettingsExW(ad->gdiName, &dm, NULL, CDS_UPDATEREGISTRY, NULL);

    RefreshDisplays();
    BuildLayout(hwnd);
    InvalidateRect(hwnd, NULL, FALSE);
}

static BOOL SpawnCommand(const wchar_t *cmdLine, DWORD creationFlags, WORD showWindow) {
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = showWindow;

    wchar_t mutableCmd[1024];
    wcsncpy_s(mutableCmd, _countof(mutableCmd), cmdLine, _TRUNCATE);

    BOOL ok = CreateProcessW(
        NULL, mutableCmd, NULL, NULL, FALSE,
        creationFlags, NULL, g_winBinDir[0] ? g_winBinDir : NULL,
        &si, &pi
    );
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return ok;
}

static void LaunchTerminalScript(const wchar_t *title, const wchar_t *scriptName) {
    wchar_t cmd[1024];
    _snwprintf_s(
        cmd, _countof(cmd), _TRUNCATE,
        L"wt.exe --title \"%s\" cmd.exe /c \"\"%s\\%s\"\"",
        title, g_winBinDir, scriptName
    );
    if (!SpawnCommand(cmd, 0, SW_SHOWNORMAL)) {
        _snwprintf_s(
            cmd, _countof(cmd), _TRUNCATE,
            L"cmd.exe /c \"\"%s\\%s\"\"",
            g_winBinDir, scriptName
        );
        SpawnCommand(cmd, 0, SW_SHOWNORMAL);
    }
}

static void LaunchConsoleScriptDirect(const wchar_t *scriptName) {
    wchar_t cmd[1024];
    _snwprintf_s(
        cmd, _countof(cmd), _TRUNCATE,
        L"cmd.exe /c \"\"%s\\%s\"\"",
        g_winBinDir, scriptName
    );
    SpawnCommand(cmd, 0, SW_SHOWNORMAL);
}

static void LaunchRebootToLinux(void) {
    wchar_t params[1024];
    _snwprintf_s(
        params, _countof(params), _TRUNCATE,
        L"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"%s\\reboot-linux.ps1\"",
        g_winBinDir
    );
    ShellExecuteW(
        NULL, L"runas", L"powershell.exe", params,
        g_winBinDir[0] ? g_winBinDir : NULL, SW_HIDE
    );
}

static int HitTestPoint(POINT pt) {
    for (int i = 0; i < g_hitBoxCount; i++) {
        if (PtInRect(&g_hitBoxes[i].rc, pt)) {
            return i;
        }
    }
    return -1;
}

static void HandleHitBoxClick(HWND hwnd, int idx) {
    if (idx < 0 || idx >= g_hitBoxCount) return;
    HitBox hb = g_hitBoxes[idx];

    if (hb.kind != HB_REBOOT && g_confirmingReboot) {
        KillTimer(hwnd, TIMER_CONFIRM_REBOOT);
        g_confirmingReboot = FALSE;
    }

    switch (hb.kind) {
        case HB_DISPLAY_OPT:
            ApplyDisplayMode(hwnd, hb.dispIdx, hb.optIdx);
            break;
        case HB_DOTGIT:
            HidePopup(hwnd, FALSE);
            LaunchTerminalScript(L"dotgit", L"dotgit.cmd");
            break;
        case HB_CLASHSYNC:
            HidePopup(hwnd, FALSE);
            LaunchConsoleScriptDirect(L"clashsync.cmd");
            break;
        case HB_CLASHGIT:
            HidePopup(hwnd, FALSE);
            LaunchTerminalScript(L"clashgit", L"clashgit.cmd");
            break;
        case HB_PGEN:
            HidePopup(hwnd, FALSE);
            LaunchConsoleScriptDirect(L"pgen.bat");
            break;
        case HB_REBOOT:
            if (!g_confirmingReboot) {
                g_confirmingReboot = TRUE;
                SetTimer(hwnd, TIMER_CONFIRM_REBOOT, 3000, NULL);
                InvalidateRect(hwnd, NULL, FALSE);
            } else {
                HidePopup(hwnd, FALSE);
                LaunchRebootToLinux();
            }
            break;
    }
}

static void FillRoundRect(HDC hdc, RECT rc, int radius, COLORREF fill, COLORREF border) {
    HBRUSH hBr = CreateSolidBrush(fill);
    HPEN hPen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, hBr);
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
    DeleteObject(hPen);
    DeleteObject(hBr);
}

static void PaintPopup(HWND hwnd, HDC targetDc) {
    RECT rcClient;
    GetClientRect(hwnd, &rcClient);
    int w = rcClient.right - rcClient.left;
    int h = rcClient.bottom - rcClient.top;
    if (w <= 0 || h <= 0) return;

    HDC hdc = CreateCompatibleDC(targetDc);
    HBITMAP hBmp = CreateCompatibleBitmap(targetDc, w, h);
    HGDIOBJ oldBmp = SelectObject(hdc, hBmp);

    HBRUSH bgBrush = CreateSolidBrush(RGB(28, 28, 32));
    FillRect(hdc, &rcClient, bgBrush);
    DeleteObject(bgBrush);

    SetBkMode(hdc, TRANSPARENT);
    int radPillGroup = ScalePx(8);
    int radPill = ScalePx(6);
    int radBtn = ScalePx(6);
    int pad = ScalePx(10);

    // Display labels and pill group frames
    for (int i = 0; i < g_dispRowCount; i++) {
        DisplayRowLayout *dr = &g_dispRows[i];

        FillRoundRect(hdc, dr->pillGroupRc, radPillGroup, RGB(20, 20, 24), RGB(44, 44, 52));

        SelectObject(hdc, g_fontTitle);
        SetTextColor(hdc, RGB(242, 242, 247));
        DrawTextW(hdc, dr->title, -1, &dr->titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        SelectObject(hdc, g_fontSub);
        SetTextColor(hdc, RGB(142, 142, 152));
        DrawTextW(hdc, dr->subtitle, -1, &dr->subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Dividers
    HPEN divPen = CreatePen(PS_SOLID, 1, RGB(50, 50, 58));
    HGDIOBJ oldPen = SelectObject(hdc, divPen);
    for (int i = 0; i < g_divCount; i++) {
        MoveToEx(hdc, pad, g_divY[i], NULL);
        LineTo(hdc, w - pad, g_divY[i]);
    }
    SelectObject(hdc, oldPen);
    DeleteObject(divPen);

    // Interactive pills & buttons
    for (int i = 0; i < g_hitBoxCount; i++) {
        HitBox *hb = &g_hitBoxes[i];
        BOOL hovered = (i == g_hoverIdx);
        BOOL pressed = (i == g_pressIdx && hovered);

        if (hb->kind == HB_DISPLAY_OPT) {
            COLORREF fill, border, fg;
            if (hb->active) {
                fill = pressed ? RGB(37, 99, 235) : (hovered ? RGB(72, 140, 248) : RGB(59, 130, 246));
                border = fill;
                fg = RGB(255, 255, 255);
            } else {
                fill = pressed ? RGB(58, 58, 68) : (hovered ? RGB(46, 46, 54) : RGB(20, 20, 24));
                border = fill;
                fg = hovered ? RGB(236, 236, 242) : RGB(176, 176, 186);
            }
            FillRoundRect(hdc, hb->rc, radPill, fill, border);
            SelectObject(hdc, hb->active ? g_fontPillBold : g_fontPill);
            SetTextColor(hdc, fg);
            RECT tr = hb->rc;
            DrawTextW(hdc, hb->label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else if (hb->kind == HB_REBOOT && g_confirmingReboot) {
            COLORREF fill = pressed ? RGB(108, 40, 50) : (hovered ? RGB(94, 36, 45) : RGB(74, 29, 36));
            COLORREF border = RGB(229, 72, 77);
            FillRoundRect(hdc, hb->rc, radBtn, fill, border);
            SelectObject(hdc, g_fontBtnBold);
            SetTextColor(hdc, RGB(255, 148, 152));
            RECT tr = hb->rc;
            DrawTextW(hdc, L"Click again to confirm", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            COLORREF fill = pressed ? RGB(64, 64, 75) : (hovered ? RGB(54, 54, 63) : RGB(40, 40, 46));
            COLORREF border = hovered ? RGB(74, 74, 86) : RGB(54, 54, 62);
            FillRoundRect(hdc, hb->rc, radBtn, fill, border);
            SelectObject(hdc, g_fontBtn);
            SetTextColor(hdc, RGB(242, 242, 247));
            RECT tr = hb->rc;
            DrawTextW(hdc, hb->label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    BitBlt(targetDc, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(hdc);
}

static void ShowTrayContextMenu(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, CMD_MENU_REFRESH, L"Refresh");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, CMD_MENU_QUIT, L"Quit");

    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(hMenu);

    if (cmd == CMD_MENU_REFRESH) {
        ShowPopup(hwnd);
    } else if (cmd == CMD_MENU_QUIT) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

static void RegisterTrayIcon(HWND hwnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = TRAY_ICON_ID;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = g_trayIcon;
    wcsncpy_s(g_nid.szTip, _countof(g_nid.szTip), L"Script Tray", _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_msgTaskbarCreated && msg == g_msgTaskbarCreated) {
        RegisterTrayIcon(hwnd);
        return 0;
    }

    switch (msg) {
        case WM_CREATE: {
            BOOL dark = TRUE;
            DWORD corner = DWMWCP_ROUND;
            COLORREF borderCol = RGB(56, 56, 64);
            DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
            DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderCol, sizeof(borderCol));

            g_trayIcon = CreateTrayIcon();
            RegisterTrayIcon(hwnd);
            return 0;
        }

        case WM_TRAYICON:
            if (lParam == WM_LBUTTONUP) {
                if (IsWindowVisible(hwnd)) {
                    HidePopup(hwnd, TRUE);
                } else if (GetTickCount64() - g_lastHideTick >= 250) {
                    ShowPopup(hwnd);
                }
            } else if (lParam == WM_RBUTTONUP) {
                HidePopup(hwnd, FALSE);
                ShowTrayContextMenu(hwnd);
            }
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                HidePopup(hwnd, TRUE);
            }
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                HidePopup(hwnd, FALSE);
            }
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_CONFIRM_REBOOT) {
                KillTimer(hwnd, TIMER_CONFIRM_REBOOT);
                g_confirmingReboot = FALSE;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_DISPLAYCHANGE:
            if (IsWindowVisible(hwnd)) {
                int oldH = g_popupH;
                RefreshDisplays();
                BuildLayout(hwnd);
                if (g_popupH != oldH) {
                    int x = 0, y = 0;
                    PositionPopup(hwnd, &x, &y);
                    SetWindowPos(hwnd, HWND_TOPMOST, x, y, g_popupW, g_popupH, SWP_NOACTIVATE);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_DPICHANGED: {
            BuildLayout(hwnd);
            if (IsWindowVisible(hwnd)) {
                int x = 0, y = 0;
                PositionPopup(hwnd, &x, &y);
                SetWindowPos(hwnd, HWND_TOPMOST, x, y, g_popupW, g_popupH, SWP_NOACTIVATE);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (!g_trackingMouse) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                g_trackingMouse = TRUE;
            }
            int nextHover = HitTestPoint(pt);
            if (nextHover != g_hoverIdx) {
                g_hoverIdx = nextHover;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            g_trackingMouse = FALSE;
            if (g_hoverIdx != -1 || g_pressIdx != -1) {
                g_hoverIdx = -1;
                g_pressIdx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && g_hoverIdx >= 0) {
                SetCursor(LoadCursorW(NULL, IDC_HAND));
                return TRUE;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_LBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            g_pressIdx = HitTestPoint(pt);
            SetCapture(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_LBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            int upIdx = HitTestPoint(pt);
            int pressed = g_pressIdx;
            g_pressIdx = -1;
            InvalidateRect(hwnd, NULL, FALSE);
            if (pressed >= 0 && pressed == upIdx) {
                HandleHitBoxClick(hwnd, upIdx);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintPopup(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            if (g_trayIcon) {
                DestroyIcon(g_trayIcon);
                g_trayIcon = NULL;
            }
            DestroyFonts();
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Local\\IvanDotfilesScriptTrayMutex");
    if (!hMutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    wchar_t userProfile[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"USERPROFILE", userProfile, MAX_PATH) > 0) {
        _snwprintf_s(g_winBinDir, _countof(g_winBinDir), _TRUNCATE, L"%s\\win\\bin", userProfile);
    }

    g_hInst = hInstance;
    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"DotfilesScriptTrayWnd";
    if (!RegisterClassExW(&wc)) {
        CloseHandle(hMutex);
        return 1;
    }

    g_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        wc.lpszClassName,
        L"Script Tray",
        WS_POPUP,
        0, 0, 100, 100,
        NULL, NULL, hInstance, NULL
    );
    if (!g_hwnd) {
        CloseHandle(hMutex);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CloseHandle(hMutex);
    return (int)msg.wParam;
}
