/*
 * gui_table.c — Barre de résultats : badges colorés (remplace le ListView)
 *
 * Rendu dans un contrôle custom (classe AQPS_BADGE_CLASS) via WM_PAINT.
 * Chaque badge est un rectangle coloré avec titre + valeur, la couleur
 * dépendant du seuil de la métrique.
 */

#pragma execution_character_set("utf-8")

#include "gui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

/* ─── Helpers conversion ────────────────────────────────────────── */
static void utf8_to_wchar(const char *src, wchar_t *dst, int dst_size)
{
    if (!src) { dst[0] = L'\0'; return; }
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (needed > dst_size) needed = dst_size;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, needed);
}

/* ─── Structure d'un badge ────────────────────────────────────────── */
typedef struct {
    wchar_t title[32];      /* ex: L"Score" */
    wchar_t value[64];      /* ex: L"84.4" */
    COLORREF bg;            /* couleur de fond */
    COLORREF fg;            /* couleur du texte */
} Badge;

static Badge g_badges[NUM_BADGES];
static int   g_badge_count = 0;
static HWND  g_hwnd_badges = NULL;

/* ─── Couleurs par niveau ─────────────────────────────────────────── */
#define COL_GOOD    RGB(46, 125, 50)     /* Vert foncé */
#define COL_WARN    RGB(245, 127, 23)    /* Orange/ambre */
#define COL_BAD     RGB(198, 40, 40)     /* Rouge foncé */
#define COL_NEUTRAL RGB(21, 101, 192)    /* Bleu neutre */
#define COL_TEXT    RGB(255, 255, 255)   /* Texte blanc */

/* ─── Mise à jour des badges depuis les résultats ──────────────────── */
static void update_badges_from_result(const AnalysisResult *r)
{
    g_badge_count = 0;
    wchar_t buf[64];

    /* 1. Score */
    swprintf(buf, _countof(buf), L"%.1f", r->global_score);
    wcscpy(g_badges[0].title, L"Score");
    wcscpy(g_badges[0].value, buf);
    g_badges[0].bg = (r->global_score >= 80.0f) ? COL_GOOD
                     : (r->global_score >= 60.0f) ? COL_WARN : COL_BAD;
    g_badges[0].fg = COL_TEXT;
    g_badge_count++;

    /* 2. Bitrate */
    swprintf(buf, _countof(buf), L"%.0f kbps", r->m_bitrate.value);
    wcscpy(g_badges[1].title, L"Birate");
    wcscpy(g_badges[1].value, buf);
    g_badges[1].bg = COL_NEUTRAL;
    g_badges[1].fg = COL_TEXT;
    g_badge_count++;

    /* 3. Sample Rate */
    swprintf(buf, _countof(buf), L"%d Hz", r->sample_rate);
    wcscpy(g_badges[2].title, L"SR");
    wcscpy(g_badges[2].value, buf);
    g_badges[2].bg = COL_NEUTRAL;
    g_badges[2].fg = COL_TEXT;
    g_badge_count++;

    /* 4. Cutoff */
    swprintf(buf, _countof(buf), L"%.0f Hz", r->m_cutoff.value);
    wcscpy(g_badges[3].title, L"Cutoff");
    wcscpy(g_badges[3].value, buf);
    g_badges[3].bg = COL_NEUTRAL;
    g_badges[3].fg = COL_TEXT;
    g_badge_count++;

    /* 5. Bande Passante % */
    swprintf(buf, _countof(buf), L"%.1f%%", r->m_bandwidth.value);
    wcscpy(g_badges[4].title, L"BW");
    wcscpy(g_badges[4].value, buf);
    g_badges[4].bg = (r->m_bandwidth.value >= 98.0f) ? COL_GOOD
                     : (r->m_bandwidth.value >= 95.0f) ? COL_WARN : COL_BAD;
    g_badges[4].fg = COL_TEXT;
    g_badge_count++;

    /* 6. Crest Factor */
    swprintf(buf, _countof(buf), L"%.2f dB", r->m_crest_factor.value);
    wcscpy(g_badges[5].title, L"CF");
    wcscpy(g_badges[5].value, buf);
    g_badges[5].bg = (r->m_crest_factor.value >= 12.0f) ? COL_GOOD
                     : (r->m_crest_factor.value >= 8.0f) ? COL_WARN : COL_BAD;
    g_badges[5].fg = COL_TEXT;
    g_badge_count++;

    /* 7. Clipping % */
    swprintf(buf, _countof(buf), L"%.4f%%", r->m_clipping.value);
    wcscpy(g_badges[6].title, L"Clip");
    wcscpy(g_badges[6].value, buf);
    g_badges[6].bg = (r->m_clipping.value < 0.01f) ? COL_GOOD
                     : (r->m_clipping.value < 0.1f) ? COL_WARN : COL_BAD;
    g_badges[6].fg = COL_TEXT;
    g_badge_count++;

    /* 8. Noise Floor */
    swprintf(buf, _countof(buf), L"%.2f dB", r->m_noise_floor.value);
    wcscpy(g_badges[7].title, L"Noise");
    wcscpy(g_badges[7].value, buf);
    /* Plus le bruit est bas (très négatif), mieux c'est */
    g_badges[7].bg = (r->m_noise_floor.value <= -40.0f) ? COL_GOOD
                     : (r->m_noise_floor.value <= -25.0f) ? COL_WARN : COL_BAD;
    g_badges[7].fg = COL_TEXT;
    g_badge_count++;

    /* 9. Loudness */
    swprintf(buf, _countof(buf), L"%.2f LUFS", r->p_loudness.value);
    wcscpy(g_badges[8].title, L"Loud");
    wcscpy(g_badges[8].value, buf);
    g_badges[8].bg = COL_NEUTRAL;
    g_badges[8].fg = COL_TEXT;
    g_badge_count++;

    /* 10. Compression % */
    swprintf(buf, _countof(buf), L"%.1f%%", r->m_compression.value);
    wcscpy(g_badges[9].title, L"Comp");
    wcscpy(g_badges[9].value, buf);
    g_badges[9].bg = (r->m_compression.value < 15.0f) ? COL_GOOD
                     : (r->m_compression.value < 35.0f) ? COL_WARN : COL_BAD;
    g_badges[9].fg = COL_TEXT;
    g_badge_count++;
}

/* ─── Rendu de la barre de badges (1 ou 2 lignes selon la largeur) ── */
static void render_badges(HDC hdc, int cw, int ch)
{
    /* Fond blanc */
    RECT rc = { 0, 0, cw, ch };
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));

    if (g_badge_count == 0) {
        /* Message « pas encore de résultats » */
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(160, 160, 160));
        LOGFONTW lf = { 0 };
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy(lf.lfFaceName, L"Segoe UI");
        lf.lfHeight = -13;
        lf.lfWeight = FW_NORMAL;
        HFONT hFont = CreateFontIndirectW(&lf);
        HFONT old = (HFONT)SelectObject(hdc, hFont);
        DrawTextW(hdc, L"En attente d'analyse...", -1, &rc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, old);
        DeleteObject(hFont);
        return;
    }

    /* Déterminer le nombre de lignes : 1 si assez large, sinon 2 */
    int min_badge_w = 70;  /* largeur minimale pour que texte soit lisible */
    int max_badge_w = 112; /* largeur confortable — le groupe reste centré */
    int gap = 6;
    int need_w_1row = g_badge_count * min_badge_w + (g_badge_count - 1) * gap + 8;
    int num_rows = (cw >= need_w_1row) ? 1 : 2;

    int per_row = (num_rows == 1) ? g_badge_count : (g_badge_count + 1) / 2;
    int row_sep = 8;

    /* Hauteur des badges : 56 px si la barre le permet, bloc centré verticalement */
    int badge_h = 56;
    int block_h = num_rows * badge_h + (num_rows - 1) * row_sep;
    int y0 = (ch - block_h) / 2;
    if (y0 < 4) {
        y0 = 4;
        badge_h = (ch - 8 - (num_rows - 1) * row_sep) / num_rows;
        if (badge_h < 26) badge_h = 26;
    }

    /* Polices (adaptatives) */
    LOGFONTW lf = { 0 };
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy(lf.lfFaceName, L"Segoe UI");
    int title_size = (badge_h >= 48) ? 10 : 9;
    int value_size = (badge_h >= 48) ? 14 : 12;
    lf.lfHeight = -title_size;
    lf.lfWeight = FW_NORMAL;
    HFONT hFontTitle = CreateFontIndirectW(&lf);

    lf.lfHeight = -value_size;
    lf.lfWeight = FW_BOLD;
    HFONT hFontValue = CreateFontIndirectW(&lf);

    int idx = 0;
    for (int row = 0; row < num_rows && idx < g_badge_count; row++) {
        int row_start = idx;
        int row_end = (row < num_rows - 1) ? per_row : (g_badge_count - row_start);
        int row_count = row_end;
        if (row_count < 1) row_count = 1;

        int row_gap = gap * (row_count - 1);
        int badge_w = (cw - row_gap - 8) / row_count;
        if (badge_w > max_badge_w) badge_w = max_badge_w;
        if (badge_w < min_badge_w) badge_w = min_badge_w;

        /* Groupe de badges centré horizontalement dans la barre */
        int total_w = row_count * badge_w + row_gap;
        int x = (cw - total_w) / 2;
        if (x < 4) x = 4;
        int y = y0 + row * (badge_h + row_sep);
        for (int r = 0; r < row_count && idx < g_badge_count; r++, idx++) {
            RECT br = { x, y, x + badge_w, y + badge_h };

            /* Fond coloré */
            HBRUSH brush = CreateSolidBrush(g_badges[idx].bg);
            FillRect(hdc, &br, brush);
            DeleteObject(brush);

            /* Bordure fine */
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(60, 60, 60));
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            HGDIOBJ oldBr  = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, br.left, br.top, br.right - 1, br.bottom - 1);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBr);
            DeleteObject(pen);

            /* Titre (petit, en haut) */
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(220, 220, 220));
            HFONT oldF = (HFONT)SelectObject(hdc, hFontTitle);
            RECT tr = { br.left + 3, br.top + 1, br.right - 3, br.top + 14 };
            DrawTextW(hdc, g_badges[idx].title, -1, &tr,
                      DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Valeur (gros, en bas) */
            SetTextColor(hdc, COL_TEXT);
            SelectObject(hdc, hFontValue);
            RECT vr = { br.left + 2, br.top + 15, br.right - 2, br.bottom - 2 };
            DrawTextW(hdc, g_badges[idx].value, -1, &vr,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            SelectObject(hdc, oldF);

            x += badge_w + gap;
        }
    }

    DeleteObject(hFontTitle);
    DeleteObject(hFontValue);
}

/* ─── WndProc de la barre de badges ───────────────────────────────── */
static LRESULT CALLBACK BadgeWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1; /* Géré par WM_PAINT */

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int cw = rc.right - rc.left;
        int ch = rc.bottom - rc.top;
        if (cw <= 0) cw = 1;
        if (ch <= 0) ch = 1;

        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
        HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

        render_badges(mem, cw, ch);

        BitBlt(hdc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);

        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

/* ─── Enregistrement de la classe ─────────────────────────────────── */
void gui_register_badge_class(HINSTANCE hInstance)
{
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = BadgeWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = AQPS_BADGE_CLASS;
    RegisterClassW(&wc);
}

/* ─── API publique : mise à jour + refresh ─────────────────────────── */
void gui_refresh_badges(void)
{
    const AnalysisResult *r = NULL;
    if (g_app.all_results && g_app.all_count > 0)
        r = &g_app.all_results[0];

    if (r) {
        update_badges_from_result(r);
    } else {
        g_badge_count = 0;
    }

    HWND hBadge = GetDlgItem(g_app.hwndMain, IDC_BADGE_BAR);
    if (hBadge) InvalidateRect(hBadge, NULL, TRUE);

    /* Activer/désactiver les boutons d'export */
    bool has_results = (g_badge_count > 0);
    if (g_app.hwndMain) {
        EnableWindow(GetDlgItem(g_app.hwndMain, IDC_BTN_EXPORT_CSV), has_results);
        EnableWindow(GetDlgItem(g_app.hwndMain, IDC_BTN_EXPORT_JSON), has_results);
        EnableWindow(GetDlgItem(g_app.hwndMain, IDC_BTN_EXPORT_BOTH), has_results);
    }
}

/* Back-compat : l'ancienne fonction gui_update_results_table est maintenant
   un simple appel à gui_refresh_badges() — maintenu pour compatibilité. */
void gui_update_results_table(void)
{
    gui_refresh_badges();
}