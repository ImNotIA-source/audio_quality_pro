/*
 * gui.c — Fenêtre principale et contrôles
 * Interface Windows native (Win32 API) — Unicode
 */

#pragma execution_character_set("utf-8")

#include "gui.h"
#include "parallel.h"
#include "export.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>  /* HDROP, DragQueryFileW, DragFinish */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/* Hauteur des controles superieurs (titre + Entree + Progression) -
   doit rester coherente avec create_controls() : 10 + 46 + 110 + 64 = 230 */
#define GUI_TOP_AREA_H     230

/* ─── État global ────────────────────────────────────────────────── */
AppState g_app;

/* ─── Couleurs selon score ───────────────────────────────────────── */
COLORREF score_to_color(float score)
{
    if (score >= 75.0f) return RGB(200, 255, 200);   /* Vert */
    if (score >= 55.0f) return RGB(255, 255, 150);   /* Jaune */
    return RGB(255, 180, 180);                         /* Rouge */
}

/* ─── Helpers ────────────────────────────────────────────────────── */
static HWND create_control(const wchar_t *classname, const wchar_t *text,
                           DWORD style, int x, int y, int w, int h,
                           HWND parent, UINT id)
{
    return CreateWindowExW(0, classname, text, style,
                           x, y, w, h, parent, (HMENU)id,
                           (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
}

static void set_font(HWND hwnd, const wchar_t *face, int size_pts, bool bold)
{
    HFONT hFont = CreateFontW(
        -MulDiv(size_pts, GetDeviceCaps(GetDC(hwnd), LOGPIXELSY), 72),
        0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_DONTCARE,
        face);
    ReleaseDC(hwnd, GetDC(hwnd));
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
}

/* ─── Conversion UTF-8 → wchar ──────────────────────────────────── */
static void utf8_to_wchar(const char *src, wchar_t *dst, int dst_size)
{
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (needed > dst_size) needed = dst_size;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, needed);
}

/* ─── Création des contrôles ─────────────────────────────────────── */
static void create_controls(HWND hwnd)
{
    int margin = 10;
    int ctrl_h = 28;
    int y = margin;
    int content_w = 0; /* Sera calculé */

    /* Titre */
    {
        wchar_t title[256];
        wchar_t name[256], ver[32];
        utf8_to_wchar(AQP_APP_NAME, name, _countof(name));
        utf8_to_wchar(AQP_VERSION, ver, _countof(ver));
        swprintf(title, _countof(title), L"%s v%s", name, ver);

        HWND hTitle = create_control(L"STATIC", title,
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            margin, y, 800, 36, hwnd, 0);
        set_font(hTitle, L"Segoe UI", 16, true);
    }

    /* Bouton « À propos » (coin haut-droit, repositionné au WM_SIZE) */
    {
        RECT rc;
        GetClientRect(hwnd, &rc);
        HWND hBtnAbout = create_control(L"BUTTON", L"À propos",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            rc.right - 108, y + 3, 96, 28, hwnd, IDC_BTN_ABOUT);
        set_font(hBtnAbout, L"Segoe UI", 9, false);
    }
    y += 46;

    /* ─── Zone d'entrée ────────────────────────────────────────── */
    HWND hGroupInput = create_control(L"BUTTON", L"Entrée",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        margin, y, 780, 100, hwnd, 0);

    /* Champ chemin */
    g_app.hwndMain = hwnd; /* Pour les callbacks */
    HWND hPathEdit = create_control(L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
        margin + 10, y + 25, 560, ctrl_h, hwnd, IDC_PATH_INPUT);
    set_font(hPathEdit, L"Segoe UI", 9, false);

    /* Bouton parcourir */
    HWND hBtnBrowse = create_control(L"BUTTON", L"Parcourir",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        580, y + 25, 90, ctrl_h, hwnd, IDC_BTN_BROWSE);
    set_font(hBtnBrowse, L"Segoe UI", 9, false);

    /* Bouton Analyser + exports à côté */
    HWND hBtnAnalyze = create_control(L"BUTTON", L"Analyser",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        margin + 10, y + 60, 100, 30, hwnd, IDC_BTN_ANALYZE);
    set_font(hBtnAnalyze, L"Segoe UI", 10, true);

    HWND hBtnCSV = create_control(L"BUTTON", L"CSV",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        margin + 118, y + 60, 50, 30, hwnd, IDC_BTN_EXPORT_CSV);
    EnableWindow(hBtnCSV, FALSE);
    set_font(hBtnCSV, L"Segoe UI", 9, false);

    HWND hBtnJSON = create_control(L"BUTTON", L"JSON",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        margin + 174, y + 60, 50, 30, hwnd, IDC_BTN_EXPORT_JSON);
    EnableWindow(hBtnJSON, FALSE);
    set_font(hBtnJSON, L"Segoe UI", 9, false);

    HWND hBtnBoth = create_control(L"BUTTON", L"Tout",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        margin + 230, y + 60, 50, 30, hwnd, IDC_BTN_EXPORT_BOTH);
    EnableWindow(hBtnBoth, FALSE);
    set_font(hBtnBoth, L"Segoe UI", 9, false);

    y += 110;


    /* ─── Progression + Palette ────────────────────────────────── */
    HWND hGroupProgress = create_control(L"BUTTON", L"Progression",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        margin, y, 780, 54, hwnd, 0);

    HWND hProgressBar = create_control(PROGRESS_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        margin + 10, y + 18, 510, 20, hwnd, IDC_PROGRESS_BAR);
    SendMessageW(hProgressBar, PBM_SETRANGE32, 0, 100);

    HWND hProgressLabel = create_control(L"STATIC", L"En attente...",
        WS_CHILD | WS_VISIBLE,
        margin + 10, y + 40, 495, 16, hwnd, IDC_PROGRESS_LABEL);
    set_font(hProgressLabel, L"Segoe UI", 8, false);

    /* Sélecteur de palette (colormap) du spectrogramme */
    HWND hLblPal = create_control(L"STATIC", L"Palette:",
        WS_CHILD | WS_VISIBLE,
        548, y + 40, 42, 16, hwnd, 0);
    set_font(hLblPal, L"Segoe UI", 8, false);

    HWND hPalette = create_control(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
        592, y + 38, 150, 160, hwnd, IDC_CB_PALETTE);
    SendMessageW(hPalette, CB_ADDSTRING, 0, (LPARAM)L"Inferno");
    SendMessageW(hPalette, CB_ADDSTRING, 0, (LPARAM)L"Magma");
    SendMessageW(hPalette, CB_ADDSTRING, 0, (LPARAM)L"Turbo");
    SendMessageW(hPalette, CB_ADDSTRING, 0, (LPARAM)L"Viridis");
    SendMessageW(hPalette, CB_SETCURSEL, 2, 0);  /* Turbo par défaut */
    set_font(hPalette, L"Segoe UI", 8, false);

    y += 64;

    /* ─── Zone principale : spectrogramme (haut) + badges (bas) ──
       La barre de badges est ANCRÉE en bas de la zone (toujours visible,
       bottom_gap px au-dessus de la barre de statut). Le spectrogramme
       prend tout le reste. Aucun clamp vers le haut : la barre de badges
       ne doit JAMAIS être poussée hors de la fenêtre. */
    RECT rcClient;
    GetClientRect(hwnd, &rcClient);
    int status_h = 20;
    int bottom_gap = 18; /* espace entre badges et barre de statut */
    int status_y = (int)rcClient.bottom - 24; /* barre de statut, 4 px du bord */
    int area_y = y;
    int area_h = status_y - bottom_gap - area_y;
    if (area_h < 140) area_h = 140;
    int area_w = 780;

    int mid_gap = 8;          /* entre spectrogramme et badges */
    int badge_h_init = 80;   /* assez pour 2 lignes de badges */
    int spectro_h = area_h - badge_h_init - mid_gap;
    if (spectro_h < 80) {    /* fenêtre très petite : rétrécir les badges */
        spectro_h = 80;
        badge_h_init = area_h - spectro_h - mid_gap;
        if (badge_h_init < 44) badge_h_init = 44;
    }

    /* Contrôle spectrogramme (rendu dans WM_PAINT via SpecWndProc) —
       affiché automatiquement après l'analyse (plus d'onglets) */
    HWND hSpecLabel = create_control(AQPS_SPECTRO_CLASS, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        margin + 5, area_y, area_w - 5, spectro_h, hwnd, IDC_SPECTRO_LABEL);

    /* Barre de badges colorés (sous le spectrogramme) — contrôle custom,
       centré dans la barre (rendu gui_table.c), marge bottom_gap du bas */
    HWND hBadge = create_control(AQPS_BADGE_CLASS, L"",
        WS_CHILD | WS_VISIBLE,
        margin + 5, area_y + spectro_h + 8, area_w - 5, badge_h_init, hwnd, IDC_BADGE_BAR);

    /* Status bar (bas de fenêtre) */
    HWND hStatus = create_control(L"STATIC", L"Prêt",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, status_y, 800, status_h, hwnd, IDC_STATUS_BAR);
    set_font(hStatus, L"Segoe UI", 8, false);
}

/* ─── Gestionnaire de messages principal ──────────────────────────── */
LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        create_controls(hwnd);

        /* Activer Drag & Drop de fichiers */
        DragAcceptFiles(hwnd, TRUE);

        /* Initialiser l'état */
        g_app.palette_idx = 2;  /* Turbo par défaut */
        g_app.all_results = NULL;
        g_app.all_count = 0;
        g_app.filtered_results = NULL;
        g_app.filtered_count = 0;
        g_app.analyzing = false;
        g_app.selected_result_idx = -1;
        g_app.path_buffer[0] = '\0';

        return 0;
    }

    case WM_SIZE: {
        /* Redimensionnement dynamique : le spectrogramme s'étire avec la
           fenêtre, le tableau suit, et exports + statut restent ancrés en bas */
        int w = LOWORD(lParam);
        int h = HIWORD(lParam);
        if (w < 10) w = 10;
        if (h < 10) h = 10;
        int content_w = w - 10;
        if (content_w < 400) content_w = 400;

        /* Bouton « À propos » ancré en haut à droite */
        HWND hBtnAbout = GetDlgItem(hwnd, IDC_BTN_ABOUT);
        if (hBtnAbout) SetWindowPos(hBtnAbout, NULL, w - 108, 13, 96, 28, SWP_NOZORDER);

        /* Bloc bas ancré en bas de la fenêtre */
        int status_y = h - 24;
        int bottom_gap = 18; /* espace entre badges et barre de statut */
        /* Zone principale : entre le haut fixe et la barre de statut */
        int area_y = GUI_TOP_AREA_H;
        int area_h = status_y - bottom_gap - area_y;
        if (area_h < 140) area_h = 140;

        /* Badges ancrés en bas de la zone ; spectrogramme = reste */
        int mid_gap = 8;
        int badge_h = 80;
        int spectro_h = area_h - badge_h - mid_gap;
        if (spectro_h < 80) {
            spectro_h = 80;
            badge_h = area_h - spectro_h - mid_gap;
            if (badge_h < 44) badge_h = 44;
        }

        HWND hSpec = GetDlgItem(hwnd, IDC_SPECTRO_LABEL);
        if (hSpec) {
            SetWindowPos(hSpec, NULL, 15, area_y, content_w - 5, spectro_h, SWP_NOZORDER);
            InvalidateRect(hSpec, NULL, TRUE);
        }
        HWND hBadge = GetDlgItem(hwnd, IDC_BADGE_BAR);
        if (hBadge)
            SetWindowPos(hBadge, NULL, 15, area_y + spectro_h + mid_gap, content_w - 5, badge_h, SWP_NOZORDER);

        /* Barre de statut en bas */
        HWND hStatus = GetDlgItem(hwnd, IDC_STATUS_BAR);
        if (hStatus) SetWindowPos(hStatus, NULL, 0, status_y, w, 20, SWP_NOZORDER);
        return 0;
    }

    case WM_GETMINMAXINFO: {
        /* Taille minimale : le layout (spectro + tableau + exports) reste lisible */
        MINMAXINFO *mmi = (MINMAXINFO *)lParam;
        mmi->ptMinTrackSize.x = 400;
        mmi->ptMinTrackSize.y = 250;
        return 0;
    }

    case WM_NOTIFY:
        return 0;

    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        UINT notif = HIWORD(wParam);

        switch (id) {
        case IDC_BTN_BROWSE:
            if (notif == 0 || notif == BN_CLICKED)
                gui_on_browse(hwnd);
            break;
        case IDC_BTN_ANALYZE:
            if (notif == 0 || notif == BN_CLICKED)
                gui_on_analyze(hwnd);
            break;
        case IDC_BTN_ABOUT:
            if (notif == 0 || notif == BN_CLICKED)
                gui_show_about(hwnd);
            break;

        case IDC_BTN_EXPORT_CSV:
            if (notif == 0 || notif == BN_CLICKED)
                gui_on_export_csv(hwnd);
            break;
        case IDC_BTN_EXPORT_JSON:
            if (notif == 0 || notif == BN_CLICKED)
                gui_on_export_json(hwnd);
            break;
        case IDC_BTN_EXPORT_BOTH:
            if (notif == 0 || notif == BN_CLICKED)
                gui_on_export_both(hwnd);
            break;
        case IDC_CB_PALETTE:
            if (notif == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(GetDlgItem(hwnd, IDC_CB_PALETTE), CB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    g_app.palette_idx = sel;
                    gui_refresh_spectrogram();
                }
            }
            break;
        default:
            return 0;
        }
        return 0;
    }

    case WM_PROGRESS_UPDATE: {
        /* Mise à jour de progression depuis le thread worker (thread-safe) */
        ProgressMsg *pm = (ProgressMsg *)lParam;
        if (pm) {
            HWND hProgress = GetDlgItem(hwnd, IDC_PROGRESS_BAR);
            if (hProgress)
                SendMessageW(hProgress, PBM_SETPOS, pm->percentage, 0);

            if (pm->message[0] != L'\0') {
                SetDlgItemTextW(hwnd, IDC_PROGRESS_LABEL, pm->message);
            }
            /* Libérer le message alloué par on_progress() (VirtualAlloc) */
            VirtualFree(pm, 0, MEM_RELEASE);
        }
        return 0;
    }

    case WM_USER + 1: {
        /*
         * Mise à jour post-analyse (sur le thread UI).
         * wParam = nombre de fichiers analysés (informationnel).
         */
        log_msg("\n[UI] WM_USER+1 reçu (thread %lu)\n",
                (unsigned long)GetCurrentThreadId());
        (void)wParam; /* result_count disponible si besoin */

        /* Mettre à jour le label de progression */
        wchar_t msg[256];
        swprintf(msg, _countof(msg), L"Analyse terminée — %d fichier(s)", g_app.all_count);
        SetDlgItemTextW(hwnd, IDC_PROGRESS_LABEL, msg);
        log_msg("[UI] Label mis à jour\n");

        HWND hProgress = GetDlgItem(hwnd, IDC_PROGRESS_BAR);
        if (hProgress)
            SendMessageW(hProgress, PBM_SETPOS, 100, 0);

        /* Mettre à jour le tableau de résultats */
        log_msg("[UI] Mise à jour du tableau...\n");
        gui_update_results_table();
        log_msg("[UI] Tableau mis à jour OK\n");

        /* Affichage automatique du spectrogramme (fichier unique) */
        int first_ok = -1;
        for (int i = 0; i < g_app.all_count; i++) {
            if (g_app.all_results[i].spec_buffer) { first_ok = i; break; }
        }
        if (first_ok >= 0) {
            gui_show_spectrogram_from_all(first_ok);
            log_msg("[UI] Spectrogramme affiché automatiquement (idx=%d)\n", first_ok);
        } else {
            gui_clear_spectrogram();
            log_msg("[UI] Aucun spectrogramme disponible\n");
        }

        /* Mettre à jour la barre de badges */
        gui_refresh_badges();

        /* Réactiver les boutons */
        EnableWindow(GetDlgItem(hwnd, IDC_BTN_ANALYZE), TRUE);
        log_msg("[UI] Boutons réactivés\n");
        return 0;
    }

    case WM_DROPFILES: {
        HDROP hDrop = (HDROP)wParam;
        UINT num_files = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
        if (num_files > 0) {
            wchar_t wpath[MAX_PATH_LEN];
            DragQueryFileW(hDrop, 0, wpath, MAX_PATH_LEN);

            /* Convertir wchar en char UTF-8 */
            char path[MAX_PATH_LEN];
            WideCharToMultiByte(CP_UTF8, 0, wpath, -1, path, MAX_PATH_LEN, NULL, NULL);
            SetDlgItemTextW(hwnd, IDC_PATH_INPUT, wpath);
        }
        DragFinish(hDrop);
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        /* Nettoyage */
        if (g_app.all_results) {
            for (int i = 0; i < g_app.all_count; i++)
                free_analysis_result(&g_app.all_results[i]);
            free(g_app.all_results);
        }
        if (g_app.filtered_results) {
            for (int i = 0; i < g_app.filtered_count; i++)
                free_analysis_result(&g_app.filtered_results[i]);
            free(g_app.filtered_results);
        }
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ─── Initialisation ─────────────────────────────────────────────── */
void gui_init(HINSTANCE hInstance)
{
    /* Enregistrer les classes des contrôles custom (WndProc dédié) */
    gui_register_spectro_class(hInstance);
    gui_register_badge_class(hInstance);

    /* Initialiser Common Controls */
    INITCOMMONCONTROLSEX icex = {
        .dwSize = sizeof(INITCOMMONCONTROLSEX),
        .dwICC = ICC_PROGRESS_CLASS | ICC_UPDOWN_CLASS |
                 ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES | ICC_STANDARD_CLASSES
    };
    InitCommonControlsEx(&icex);
}

HWND gui_create_main_window(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex = {0};
    wcex.cbSize = sizeof(WNDCLASSEXW);
    wcex.lpfnWndProc = MainWndProc;
    wcex.hInstance = hInstance;
    wcex.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcex.lpszClassName = L"AudioQualityProMain";
    HICON hCustomIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    if (hCustomIcon) {
        wcex.hIcon = hCustomIcon;
        wcex.hIconSm = hCustomIcon;
    } else {
        wcex.hIcon = LoadIconW(NULL, IDI_APPLICATION);
        wcex.hIconSm = wcex.hIcon;
    }

    RegisterClassExW(&wcex);

    /* Taille adaptative : 40 % de la zone de travail */
    int w = 512;
    int h = 360;
    {
        RECT workRect = { 0 };
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workRect, 0)) {
            int workW = (int)(workRect.right - workRect.left);
            int workH = (int)(workRect.bottom - workRect.top);
            w = (int)(workW * 0.4f);
            h = (int)(workH * 0.4f);
            /* Spectrogramme 1,5x plus haut : les zones fixes (haut 230 +
               badges 80 + inter/bas ~50) consument ~360 px de hauteur de
               fenêtre. On ajoute 0,5x la hauteur du spectrogramme initiale
               pour la multiplier par 1,5. */
            int spectro0 = h - 360;
            if (spectro0 < 100) spectro0 = 100;
            h += (int)(spectro0 * 0.5f);
            /* Bornes : min 400×550, max = zone de travail */
            if (w < 400) w = 400;
            if (h < 550) h = 550;
            if (w > workW) w = workW;
            if (h > workH) h = workH;
        }
    }
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

    wchar_t wtitle[256];
    wchar_t wname[256], wver[32];
    utf8_to_wchar(AQP_APP_NAME, wname, _countof(wname));
    utf8_to_wchar(AQP_VERSION, wver, _countof(wver));
    swprintf(wtitle, _countof(wtitle), L"%s v%s", wname, wver);

    HWND hwnd = CreateWindowExW(
        0, L"AudioQualityProMain",
        wtitle,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        x, y, w, h,
        NULL, NULL, hInstance, NULL);

    return hwnd;
}