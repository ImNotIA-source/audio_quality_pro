/*
 * gui_about.c — Boîte de dialogue « À propos »
 * 3 onglets : À propos / Calculs du score / Licences
 *
 * Copyright (c) 2026 ImNotIA Production — MIT
 */

#pragma execution_character_set("utf-8")

#include "gui.h"
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>   /* _countof */

/* ─── IDs ─────────────────────────────────────────────────────────── */
#define IDA_BTN0           4001   /* À propos      */
#define IDA_BTN1           4002   /* Calculs       */
#define IDA_BTN2           4003   /* Licences      */
#define IDA_PAGE0          4004
#define IDA_PAGE1          4005
#define IDA_PAGE2          4006

#define NUM_TABS           3

#define ABOUT_W            700
#define ABOUT_H            500
#define BTN_BAR_H          34
#define PAGE_X             10
#define PAGE_Y             (10 + BTN_BAR_H + 6)
#define PAGE_W             (ABOUT_W - 20)
#define PAGE_H             (ABOUT_H - PAGE_Y - 10)

/* ─── Helpers ────────────────────────────────────────────────────── */
static void u2w(const char *src, wchar_t *dst, int dst_size)
{
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (needed > dst_size) needed = dst_size;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, needed);
}

static HFONT mk_font(int pts, int bold)
{
    HWND tmp = GetDesktopWindow();
    HDC dc = GetDC(tmp);
    HFONT hf = CreateFontW(
        -MulDiv(pts, GetDeviceCaps(dc, LOGPIXELSY), 72),
        0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_DONTCARE, L"Segoe UI");
    ReleaseDC(tmp, dc);
    return hf;
}

static HWND mk_static(HWND parent, const char *text, int x, int y, int w, int h,
                      int font_pts, bool bold, DWORD style)
{
    wchar_t buf[1024];
    u2w(text, buf, _countof(buf));
    HWND s = CreateWindowExW(0, L"STATIC", buf,
        WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, NULL,
        (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
    SendMessageW(s, WM_SETFONT, (WPARAM)mk_font(font_pts, bold), TRUE);
    return s;
}

static void lv_add_col(HWND lv, int col, const char *text, int width)
{
    wchar_t w[256];
    u2w(text, w, _countof(w));
    LVCOLUMNW c = {0};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = w;
    c.cx = width;
    SendMessageW(lv, LVM_INSERTCOLUMNW, col, (LPARAM)&c);
}

static void lv_set_text(HWND lv, int row, int sub, const wchar_t *text)
{
    LVITEMW it = {0};
    it.mask = LVIF_TEXT;   /* Requis, sinon le texte est ignoré (brief §9.5) */
    it.iItem = row;
    it.iSubItem = sub;
    it.pszText = (LPWSTR)text;
    SendMessageW(lv, LVM_SETITEMW, 0, (LPARAM)&it);
}

static void lv_add_row(HWND lv, int row, const char *c0, const char *c1, const char *c2)
{
    wchar_t w0[256], w1[256], w2[256];
    u2w(c0, w0, _countof(w0));
    u2w(c1, w1, _countof(w1));
    u2w(c2, w2, _countof(w2));

    LVITEMW it = {0};
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.pszText = w0;
    SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
    lv_set_text(lv, row, 1, w1);
    lv_set_text(lv, row, 2, w2);
}

static HWND mk_listview(HWND parent, int x, int y, int w, int h,
                        const char *cols[3], const int colw[3])
{
    HWND lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
        x, y, w, h, parent, NULL,
        (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
    for (int i = 0; i < 3; i++)
        lv_add_col(lv, i, cols[i], colw[i]);
    SendMessageW(lv, LVM_SETEXTENDEDLISTVIEWSTYLE, (WPARAM)(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES), 0);
    SendMessageW(lv, WM_SETFONT, (WPARAM)mk_font(9, false), TRUE);
    return lv;
}

/* ─── Contenu des pages ──────────────────────────────────────────── */
static void build_page0(HWND page)
{
    int y = 20;
    mk_static(page, AQP_APP_NAME, 20, y, PAGE_W - 40, 30, 16, true, 0);
    y += 40;
    mk_static(page, "Version " AQP_VERSION, 20, y, PAGE_W - 40, 22, 10, false, 0);
    y += 28;
    mk_static(page, "© 2024–2026 ImNotIA Production", 20, y, PAGE_W - 40, 22, 10, false, 0);
    y += 30;
    mk_static(page, "Licence du programme : MIT", 20, y, PAGE_W - 40, 22, 10, true, 0);
    y += 36;
    mk_static(page,
        "Analyse la qualité d'un fichier audio : 8 métriques pondérées, 3 détections "
        "de problèmes (DC offset, phase, loudness) et un spectrogramme haute résolution. "
        "Formats : MP3, WAV, FLAC, M4A/AAC, OGG, Opus…",
        20, y, PAGE_W - 40, 58, 9, false, SS_LEFT);
    y += 64;
    mk_static(page,
        "Dépendances : FFmpeg 9.0 (LGPL, DLL remplaçables) · KissFFT (BSD-3) · "
        "stb_image_write (MIT / domaine public) · Colormaps matplotlib (BSD-3).",
        20, y, PAGE_W - 40, 44, 9, false, SS_LEFT);
    y += 50;
    mk_static(page,
        "Licences complètes des dépendances : fichier THIRD_PARTY_LICENSES.md "
        "(à joindre à toute distribution).",
        20, y, PAGE_W - 40, 40, 9, false, SS_LEFT);
}

static void build_page1(HWND page)
{
    const char *cols[3] = { "Métrique", "Poids", "Calcul" };
    const int colw[3] = { 200, 45, 420 };
    HWND lv = mk_listview(page, 10, 10, PAGE_W - 20, 248, cols, colw);

    lv_add_row(lv, 0, "Bitrate", "15", "kbps effectif (CBR/VBR) ; 96 kbps = 30 pts, 320 kbps = 100 pts");
    lv_add_row(lv, 1, "Fréquence d'échantillonnage", "10", "Hz ; 22 050 Hz = 30 pts, 96 000 Hz = 100 pts");
    lv_add_row(lv, 2, "Fréquence de coupure", "10", "FFT 8192 + fenêtre Hanning, seuil −25 dB");
    lv_add_row(lv, 3, "Bande passante", "10", "Coupure / Nyquist × 100 %");
    lv_add_row(lv, 4, "Facteur de crête", "10", "20·log₁₀(peak / RMS)");
    lv_add_row(lv, 5, "Clipping", "20", "% d'échantillons ≥ 0.98 (score inversé)");
    lv_add_row(lv, 6, "Plancher de bruit", "10", "RMS du 10e percentile, fenêtre 50 ms");
    lv_add_row(lv, 7, "Compression", "15", "Bitrate effectif / théorique");

    int y = 272;
    mk_static(page,
        "Score global = Σ (score × poids) / Σ poids   (total des poids = 100)",
        10, y, PAGE_W - 20, 22, 10, true, 0);
    y += 28;
    mk_static(page,
        "Notation :  ≥ 90 Excellent · ≥ 75 Bon · ≥ 55 Moyen · ≥ 35 Médiocre · < 35 Insuffisant",
        10, y, PAGE_W - 20, 22, 9, false, 0);
    y += 26;
    mk_static(page,
        "Détections (non pondérées) : DC offset · Phase L/R (corrélation) · Loudness (LUFS, filtres Butterworth)",
        10, y, PAGE_W - 20, 40, 9, false, SS_LEFT);
}

static void build_page2(HWND page)
{
    const char *cols[3] = { "Composant", "Licence", "Usage" };
    const int colw[3] = { 190, 155, 170 };
    HWND lv = mk_listview(page, 10, 10, PAGE_W - 20, 208, cols, colw);

    lv_add_row(lv, 0, "Code de l'application", "MIT", "Analyseur");
    lv_add_row(lv, 1, "FFmpeg 9.0.2", "LGPL 2.1+ (DLL)", "Décodage audio");
    lv_add_row(lv, 2, "KissFFT (M. Borgerding)", "BSD-3-Clause", "FFT");
    lv_add_row(lv, 3, "stb_image_write (S. Barrett)", "MIT / Unlicense", "Écriture PNG");
    lv_add_row(lv, 4, "Colormaps (matplotlib)", "BSD-3-Clause", "Palettes spectrogramme");
    lv_add_row(lv, 5, "API Windows / UCRT / MSVC", "Microsoft (propriétaire)", "Système");

    int y = 232;
    mk_static(page,
        "L'exécutable est distribué avec les DLL FFmpeg : l'utilisateur peut les remplacer "
        "par sa propre version (conformité LGPL).",
        10, y, PAGE_W - 20, 44, 9, false, SS_LEFT);
    y += 48;
    mk_static(page,
        "Détails complets : fichier THIRD_PARTY_LICENSES.md (à joindre à toute distribution).",
        10, y, PAGE_W - 20, 30, 9, false, 0);
}

/* ─── WndProcs ───────────────────────────────────────────────────── */
static void switch_tab(HWND hwnd, int sel)
{
    for (int i = 0; i < NUM_TABS; i++) {
        HWND p = GetDlgItem(hwnd, IDA_PAGE0 + i);
        if (p) ShowWindow(p, i == sel ? SW_SHOW : SW_HIDE);
    }
}

static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK AboutDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_DESTROY:
        /* Réactiver la fenêtre propriétaire (fermeture de la boîte) */
        {
            HWND owner = (HWND)GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT);
            if (owner) EnableWindow(owner, TRUE);
        }
        break;
    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        if (id >= IDA_BTN0 && id <= IDA_BTN2)
            switch_tab(hwnd, (int)(id - IDA_BTN0));
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ─── API publique ───────────────────────────────────────────────── */
void gui_show_about(HWND hwndParent)
{
    HINSTANCE hinst = (HINSTANCE)GetWindowLongPtrW(hwndParent, GWLP_HINSTANCE);

    /* Ne pas empiler plusieurs boîtes (mono-instance de la boîte) */
    if (FindWindowW(L"AQPSAboutDlg", NULL)) {
        SetForegroundWindow(FindWindowW(L"AQPSAboutDlg", NULL));
        return;
    }

    /* Classes (enregistrées une fois) */
    static int classes_ok = 0;
    if (!classes_ok) {
        WNDCLASSEXW wc = {0};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = AboutDlgProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"AQPSAboutDlg";
        RegisterClassExW(&wc);

        WNDCLASSEXW wp = {0};
        wp.cbSize = sizeof(wp);
        wp.lpfnWndProc = PageProc;
        wp.hInstance = hinst;
        wp.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wp.lpszClassName = L"AQPSAboutPage";
        RegisterClassExW(&wp);
        classes_ok = 1;
    }

    /* Fenêtre TOP-LEVEL avec la fenêtre principale comme PROPRIÉTAIRE
       (WS_OVERLAPPED + parent = propriétaire ; pas WS_CHILD : WS_OVERLAPPED
        est incompatible avec les fenêtres enfants → parent ignoré). */
    RECT pr;
    GetWindowRect(hwndParent, &pr);
    int wx = pr.left + (pr.right - pr.left) / 2 - ABOUT_W / 2;
    int wy = pr.top + (pr.bottom - pr.top) / 2 - ABOUT_H / 2;

    /* Désactiver la fenêtre principale tant que la boîte est ouverte */
    EnableWindow(hwndParent, FALSE);

    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"AQPSAboutDlg", L"À propos",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        wx, wy, ABOUT_W, ABOUT_H, hwndParent, NULL, hinst, NULL);
    if (!hwnd) {
        EnableWindow(hwndParent, TRUE);
        return;
    }

    /* Barre de navigation : 3 boutons (plus robuste qu'un SysTabControl32,
       dont le comportement TCM_* s'est révélé capricieux — voir brief §17) */
    {
        const char *btnnames[NUM_TABS] = { "À propos", "Calculs du score", "Licences" };
        int bx = 10, bw[NUM_TABS] = { 90, 150, 90 };
        for (int i = 0; i < NUM_TABS; i++) {
            wchar_t w[64];
            u2w(btnnames[i], w, _countof(w));
            HWND b = CreateWindowExW(0, L"BUTTON", w,
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                bx, 10, bw[i], BTN_BAR_H - 6, hwnd, (HMENU)(IDA_BTN0 + i), hinst, NULL);
            SendMessageW(b, WM_SETFONT, (WPARAM)mk_font(9, false), TRUE);
            bx += bw[i] + 6;
        }
    }

    /* Pages (conteneurs) */
    HWND p0 = CreateWindowExW(0, L"AQPSAboutPage", L"",
        WS_CHILD | WS_VISIBLE, PAGE_X, PAGE_Y, PAGE_W, PAGE_H, hwnd, (HMENU)IDA_PAGE0, hinst, NULL);
    HWND p1 = CreateWindowExW(0, L"AQPSAboutPage", L"",
        WS_CHILD, PAGE_X, PAGE_Y, PAGE_W, PAGE_H, hwnd, (HMENU)IDA_PAGE1, hinst, NULL);
    HWND p2 = CreateWindowExW(0, L"AQPSAboutPage", L"",
        WS_CHILD, PAGE_X, PAGE_Y, PAGE_W, PAGE_H, hwnd, (HMENU)IDA_PAGE2, hinst, NULL);

    build_page0(p0);
    build_page1(p1);
    build_page2(p2);

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}
