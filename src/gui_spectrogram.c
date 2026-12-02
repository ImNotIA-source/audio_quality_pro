/*
 * gui_spectrogram.c — Affichage du spectrogramme dans la GUI
 *
 * - WndProc dédié (classe AQPS_SPECTRO_CLASS) : rendu dans WM_PAINT, double-buffer.
 *   Un dessin « immédiat » sur un STATIC standard est effacé par le WM_PAINT différé.
 * - Le buffer est une intensité grise (1 octet/px) ; le COLOMAP est appliqué ici,
 *   à l'affichage, selon g_app.palette_idx → le changement de palette est instantané.
 * - L'état affiché est stocké en index (mode + idx) et résolu au repaint depuis g_app.
 * - Rendu : image + échelles fréquence (Hz, gauche) et temps (s, bas) +
 *   colorbar dB (0…-FLOOR) à droite, fidèle à la palette choisie.
 */

#include "gui.h"
#include "palettes.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>
#include <math.h>

/* Plancher dynamique (dB) — doit correspondre au FLOOR_DB de spectrogram.c
   (référence = P99.9 robuste, cf. brief §12) */
#define SPEC_FLOOR_DB 72

/* ─── Helpers conversion ────────────────────────────────────────── */
static void utf8_to_wchar(const char *src, wchar_t *dst, int dst_size)
{
    if (!src) { dst[0] = L'\0'; return; }
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (needed > dst_size) needed = dst_size;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, needed);
}

/* ─── État du spectrogramme à afficher (résolu au repaint) ────────── */
/* mode 0 : aucun ; 1 : filtered[idx] (owner = all_results[all_idx]) ; 2 : all[idx] */
static int  g_display_mode = 0;
static int  g_display_idx  = -1;

static const AnalysisResult *resolve_display_result(void)
{
    if (g_display_mode == 1) {
        if (g_app.filtered_results && g_display_idx >= 0 && g_display_idx < g_app.filtered_count) {
            const AnalysisResult *r = &g_app.filtered_results[g_display_idx];
            if (g_app.all_results && r->all_idx >= 0 && r->all_idx < g_app.all_count)
                return &g_app.all_results[r->all_idx];
            return r;
        }
        return NULL;
    }
    if (g_display_mode == 2) {
        if (g_app.all_results && g_display_idx >= 0 && g_display_idx < g_app.all_count)
            return &g_app.all_results[g_display_idx];
    }
    return NULL;
}

/* ─── LUT de couleurs pour la palette courante (256 entrées) ──────── */
static uint8_t g_lut[256][3];
static int     g_lut_palette = -1;
static void ensure_lut(void)
{
    int pal = g_app.palette_idx;
    if (pal < 0) pal = 0;
    if (pal > 3) pal = 3;
    if (g_lut_palette == pal) return;
    /* Gamma appliqué ICI (thread UI, où powf est sûr) — pas dans le thread d'analyse
       où les fonctions math UCRT plantent après FFmpeg.
       NB : gamma 1.0 (neutre) depuis le 13/11/2026 — la LUT dB de spectrogram.c
       fournit déjà la courbe correcte ; l'ancien gamma 0.7 était un correctif pour
       le plancher effectif cassé (~-27 dB) qui surexposait l'image. */
    const float GAMMA = 1.0f;
    for (int i = 0; i < 256; i++) {
        float t = (float)i / 255.0f;
        t = powf(t, GAMMA);
        int idx = (int)(t * 255.0f + 0.5f);
        if (idx > 255) idx = 255;
        pal_rgb(idx, pal, g_lut[i]);
    }
    g_lut_palette = pal;
}

/* ─── Cache DIB : l'image colorée est construite UNE SEULE FOIS par
   (buffer, palette). Un simple redimensionnement de la fenêtre devient
   alors un StretchBlt bon marché (plus de reconstruction de ~1,3 M de
   pixels à chaque repaint) → redimensionnement dynamique fluide. */
static HBITMAP       g_dib_cache = NULL;
static const uint8_t *g_dib_src  = NULL;
static int           g_dib_sw = 0, g_dib_sh = 0, g_dib_pal = -1;

static HBITMAP       g_bar_cache = NULL;
static int           g_bar_pal = -1;

static void dib_cache_invalidate(void)
{
    if (g_dib_cache) { DeleteObject(g_dib_cache); g_dib_cache = NULL; }
    if (g_bar_cache) { DeleteObject(g_bar_cache); g_bar_cache = NULL; }
    g_dib_src = NULL; g_dib_sw = 0; g_dib_sh = 0; g_dib_pal = -1;
    g_bar_pal = -1;
}

static HBITMAP dib_get_or_build(HDC ref, const uint8_t *buffer, int sw, int sh)
{
    int pal = g_app.palette_idx;
    if (pal < 0) pal = 0;
    if (pal > 3) pal = 3;
    if (g_dib_cache && g_dib_src == buffer && g_dib_sw == sw &&
        g_dib_sh == sh && g_dib_pal == pal)
        return g_dib_cache;

    if (g_dib_cache) { DeleteObject(g_dib_cache); g_dib_cache = NULL; }
    g_dib_src = NULL; g_dib_sw = 0; g_dib_sh = 0; g_dib_pal = -1;
    ensure_lut();

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sw;
    bmi.bmiHeader.biHeight = -sh; /* Top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;

    uint8_t *bits = NULL;
    HBITMAP h = CreateDIBSection(ref, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (h && bits) {
        /* Row stride réel du DIB (aligné à 4 octets) — OBLIGATOIRE pour éviter
           le décalage diagonal quand sw*3 n'est pas divisible par 4. */
        int stride = ((sw * 24 + 31) / 32) * 4;
        /* buffer grise (ligne 0 = basse fréquence) → DIB BGR (basse fréquence en bas) */
        for (int y = 0; y < sh; y++) {
            uint8_t *row_dst = bits + (size_t)(sh - 1 - y) * stride;
            const uint8_t *row_src = buffer + (size_t)y * sw;
            for (int x = 0; x < sw; x++) {
                const uint8_t *c = g_lut[row_src[x]];
                row_dst[x * 3]     = c[2]; /* B */
                row_dst[x * 3 + 1] = c[1]; /* G */
                row_dst[x * 3 + 2] = c[0]; /* R */
            }
        }
        g_dib_cache = h;
        g_dib_src = buffer; g_dib_sw = sw; g_dib_sh = sh; g_dib_pal = pal;
    } else {
        if (h) DeleteObject(h);
        h = NULL;
    }
    return h;
}

/* Colorbar (12×256, palette courante) — aussi mis en cache */
static HBITMAP bar_get_or_build(HDC ref, int pal)
{
    if (g_bar_cache && g_bar_pal == pal) return g_bar_cache;
    if (g_bar_cache) { DeleteObject(g_bar_cache); g_bar_cache = NULL; }
    g_bar_pal = -1;
    ensure_lut();

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 12;
    bmi.bmiHeader.biHeight = -256;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;

    uint8_t *bits = NULL;
    HBITMAP h = CreateDIBSection(ref, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (h && bits) {
        for (int i = 0; i < 256; i++) {
            const uint8_t *c = g_lut[255 - i]; /* haut = intensité max */
            bits[i * 36]     = c[2];
            bits[i * 36 + 1] = c[1];
            bits[i * 36 + 2] = c[0];
        }
        g_bar_cache = h;
        g_bar_pal = pal;
    } else if (h) {
        DeleteObject(h);
        h = NULL;
    }
    return h;
}

/* ─── Helpers échelles ──────────────────────────────────────────── */
static float nice_step(float range, int target)
{
    if (range <= 0.0f) return 1.0f;
    if (target < 1) target = 1;
    float raw = range / (float)target;
    if (raw <= 0.0f) return range;
    float mag = powf(10.0f, (float)floorf(log10f(raw)));
    float n = raw / mag;
    float nice;
    if (n < 1.5f)      nice = 1.0f;
    else if (n < 3.5f) nice = 2.0f;
    else if (n < 7.5f) nice = 5.0f;
    else               nice = 10.0f;
    return nice * mag;
}

static void fmt_freq(float v, wchar_t *buf, int bufc)
{
    if (v >= 1000.0f) swprintf(buf, bufc, L"%gk", v / 1000.0f);
    else              swprintf(buf, bufc, L"%g", v);
}

static void fmt_time(float v, wchar_t *buf, int bufc)
{
    swprintf(buf, bufc, L"%g", v);
}

/* ─── Rendu complet (titre + image colorée + échelles + colorbar) ─── */
static void render_spectrogram(HDC hdc, int cw, int ch)
{
    RECT rc = { 0, 0, cw, ch };
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));

    ensure_lut();

    const AnalysisResult *owner = resolve_display_result();
    const uint8_t *buffer = owner ? owner->spec_buffer : NULL;
    int sw = owner ? owner->spec_width : 0;
    int sh = owner ? owner->spec_height : 0;

    /* Polices */
    LOGFONTW lf = { 0 };
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy(lf.lfFaceName, L"Segoe UI");
    lf.lfHeight = -14; lf.lfWeight = FW_BOLD;
    HFONT hTitle = CreateFontIndirectW(&lf);
    lf.lfHeight = -11; lf.lfWeight = FW_NORMAL;
    HFONT hAxis  = CreateFontIndirectW(&lf);
    lf.lfHeight = -16; lf.lfWeight = FW_BOLD;
    HFONT hMsg   = CreateFontIndirectW(&lf);

    /* ─── Pas de spectrogramme : message ─────────────────────────── */
    if (!buffer || sw <= 0 || sh <= 0) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(128, 128, 128));
        HFONT old = (HFONT)SelectObject(hdc, hMsg);
        DrawTextW(hdc,
                  L"Aucun spectrogramme disponible.\n"
                  L"(Erreur d'analyse du fichier ?)",
                  -1, &rc, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        SelectObject(hdc, old);
        DeleteObject(hTitle); DeleteObject(hAxis); DeleteObject(hMsg);
        return;
    }

    /* ─── Titre ──────────────────────────────────────────────────── */
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(20, 20, 20));
    HFONT old = (HFONT)SelectObject(hdc, hTitle);
    wchar_t wname[MAX_NAME_LEN], wgrade[MAX_NAME_LEN];
    utf8_to_wchar(owner->name, wname, _countof(wname));
    utf8_to_wchar(owner->global_grade, wgrade, _countof(wgrade));
    /* Format : extension sans le point, en majuscules */
    wchar_t ext[16];
    utf8_to_wchar(owner->extension + (owner->extension[0] == '.' ? 1 : 0), ext, _countof(ext));
    for (int ei = 0; ext[ei]; ei++) {
        if (ext[ei] >= L'a' && ext[ei] <= L'z') ext[ei] -= 32;
    }
    wchar_t title[512];
    swprintf(title, _countof(title), L"Spectrogramme — %s  (Score: %.1f/100 — %s — %s)",
             wname, owner->global_score, wgrade, ext);
    TextOutW(hdc, 54, 4, title, (int)wcslen(title));

    /* ─── Zones de tracé ─────────────────────────────────────────── */
    int left_margin   = 54;
    int top_margin    = 30;
    int bottom_margin = 42;
    int right_margin  = 56;

    int plot_w = cw - left_margin - right_margin;
    int plot_h = ch - top_margin - bottom_margin;
    if (plot_w < 60) plot_w = 60;
    if (plot_h < 60) plot_h = 60;

    float nyquist = (owner->sample_rate > 0) ? (owner->sample_rate * 0.5f) : 22050.0f;
    if (nyquist <= 0.0f) nyquist = 22050.0f;
    float duration = (owner->spec_duration > 0.0f) ? owner->spec_duration
                                                   : ((float)sw / 30.0f);
    if (duration <= 0.0f) duration = 1.0f;

    /* ─── Image (DIB 24 bits, intensité → palette) ──────────────
       Remplit TOUTE la zone de tracé (comme Spek) : le buffer est une grille
       de données (bandes de fréquence × colonnes de temps), son « aspect »
       n'a pas de sens visuel. L'étirement rend l'échelle Hz plus haute
       et lisible (au lieu d'une bande courte centrée pour les pistes longues). */
    int plot_x = left_margin, plot_y = top_margin;
    int draw_w = plot_w;
    int draw_h = plot_h;
    int draw_x = plot_x;
    int draw_y = plot_y;
    if (draw_w < 1) draw_w = 1;
    if (draw_h < 1) draw_h = 1;

    /* Image en cache (construite une seule fois par buffer/palette) —
       le redimensionnement ne fait qu'un StretchBlt. */
    HBITMAP hSrcBmp = dib_get_or_build(hdc, buffer, sw, sh);
    if (hSrcBmp) {
        HDC hdcSrc = CreateCompatibleDC(hdc);
        SelectObject(hdcSrc, hSrcBmp);

        /* HALFTONE (moyenne 2x2 itérative) — PAS COLORONCOLOR (plus proche du voisin) :
           le downscale du buffer (2582×512 → zone d'affichage) avec COLORONCOLOR produit
           du moiré/« neige » ; HALFTONE moyenne les pixels et lisse l'image. */
        SetStretchBltMode(hdc, HALFTONE);
        StretchBlt(hdc, draw_x, draw_y, draw_w, draw_h, hdcSrc, 0, 0, sw, sh, SRCCOPY);
        DeleteDC(hdcSrc);
    }
    /* NB : hSrcBmp est en CACHE — ne pas DeleteObject ici */

    /* ─── Cadre du tracé ─────────────────────────────────────────── */
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(110, 110, 110));
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBr  = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, draw_x, draw_y, draw_x + draw_w, draw_y + draw_h);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);

    /* ─── Échelle fréquence (gauche, 0 → Nyquist) ────────────────── */
    old = (HFONT)SelectObject(hdc, hAxis);
    SetTextColor(hdc, RGB(40, 40, 40));

    float fstep = nice_step(nyquist, 5);
    int fguard = 0;
    for (float v = 0.0f; v <= nyquist + fstep * 0.01f && fguard < 64; v += fstep, fguard++) {
        int yy = draw_y + draw_h - (int)((v / nyquist) * (float)draw_h);
        MoveToEx(hdc, draw_x - 4, yy, NULL);
        LineTo(hdc, draw_x, yy);
        wchar_t lbl[32]; fmt_freq(v, lbl, _countof(lbl));
        RECT lr = { draw_x - 50, yy - 8, draw_x - 5, yy + 8 };
        DrawTextW(hdc, lbl, -1, &lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    TextOutW(hdc, draw_x - 50, draw_y - 15, L"Hz", 2);

    /* ─── Échelle temps (bas, 0 → durée) ─────────────────────────── */
    float tstep = nice_step(duration, 6);
    int tguard = 0;
    for (float t = 0.0f; t <= duration + tstep * 0.01f && tguard < 64; t += tstep, tguard++) {
        int xx = draw_x + (int)((t / duration) * (float)draw_w);
        MoveToEx(hdc, xx, draw_y + draw_h, NULL);
        LineTo(hdc, xx, draw_y + draw_h + 4);
        wchar_t lbl[32]; fmt_time(t, lbl, _countof(lbl));
        RECT lr = { xx - 26, draw_y + draw_h + 6, xx + 26, draw_y + draw_h + 19 };
        DrawTextW(hdc, lbl, -1, &lr, DT_CENTER | DT_TOP | DT_SINGLELINE);
    }
    TextOutW(hdc, draw_x + draw_w + 6, draw_y + draw_h + 6, L"s", 1);

    /* ─── Colorbar (droite, verticale : 0 dB haut → -FLOOR bas) ──── */
    int bar_x = cw - 44;
    int bar_w = 12;
    int bar_y = draw_y;
    int bar_h = draw_h;
    {
        /* Colorbar en cache (12×256) étiré — plus de ~1000 brosses par repaint */
        int pal = g_app.palette_idx;
        if (pal < 0) pal = 0;
        if (pal > 3) pal = 3;
        HBITMAP hbar = bar_get_or_build(hdc, pal);
        if (hbar) {
            HDC hdcb = CreateCompatibleDC(hdc);
            SelectObject(hdcb, hbar);
            SetStretchBltMode(hdc, HALFTONE);
            StretchBlt(hdc, bar_x, bar_y, bar_w, bar_h, hdcb, 0, 0, 12, 256, SRCCOPY);
            DeleteDC(hdcb);
        }
    }
    SelectObject(hdc, pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, bar_x, bar_y, bar_x + bar_w, bar_y + bar_h);
    SelectObject(hdc, hAxis);
    SetTextColor(hdc, RGB(40, 40, 40));
    wchar_t flbl[16];
    swprintf(flbl, _countof(flbl), L"-%d", SPEC_FLOOR_DB);
    RECT cr = { bar_x + bar_w + 3, bar_y - 2, bar_x + bar_w + 44, bar_y + 10 };
    DrawTextW(hdc, L"0", -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    cr = (RECT){ bar_x + bar_w + 3, bar_y + bar_h - 10, bar_x + bar_w + 60, bar_y + bar_h + 2 };
    DrawTextW(hdc, flbl, -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    cr = (RECT){ bar_x - 6, bar_y - 16, bar_x + bar_w + 6, bar_y - 3 };
    DrawTextW(hdc, L"dB", -1, &cr, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);

    DeleteObject(pen);

    SelectObject(hdc, old);
    DeleteObject(hTitle);
    DeleteObject(hAxis);
    DeleteObject(hMsg);
}

/* ─── WndProc dédié : rendu dans WM_PAINT (double-buffering) ───────── */
static LRESULT CALLBACK SpecWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        /* NB : l'hdc de BeginPaint est CLIPÉ à la zone sale (dirty rect).
           Après un redimensionnement, seule la bande exposée est invalide :
           un BitBlt normal ne copierait que cette bande et laisserait le
           contenu obsolète en place (artefacts / « copies » empilées).
           On lève le clip pour que la copie couvre TOUJOURS le contrôle. */
        SelectClipRgn(hdc, NULL); /* NULL = aucune région de clip */
        RECT rc;
        GetClientRect(hwnd, &rc);
        int cw = rc.right - rc.left;
        int ch = rc.bottom - rc.top;
        if (cw <= 0) cw = 1;
        if (ch <= 0) ch = 1;

        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
        HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

        render_spectrogram(mem, cw, ch);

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

/* ─── Enregistrement de la classe du contrôle spectrogramme ────────── */
void gui_register_spectro_class(HINSTANCE hInstance)
{
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = SpecWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = AQPS_SPECTRO_CLASS;
    RegisterClassW(&wc);
}

/* ─── Redessiner le contrôle spectrogramme (après changement palette) ── */
void gui_refresh_spectrogram(void)
{
    /* Données ou palette changées → le cache DIB n'est plus valable */
    dib_cache_invalidate();
    HWND hSpec = GetDlgItem(g_app.hwndMain, IDC_SPECTRO_LABEL);
    if (hSpec) InvalidateRect(hSpec, NULL, TRUE);
}

/* ─── Signaler un spectrogramme à afficher (résultats filtrés) ─────── */
void gui_show_spectrogram(int idx)
{
    if (idx < 0 || idx >= g_app.filtered_count || !g_app.filtered_results) return;
    g_display_mode = 1;
    g_display_idx = idx;
    gui_refresh_spectrogram();
}

/* ─── Signaler un spectrogramme à afficher (all_results, fallback) ──── */
void gui_show_spectrogram_from_all(int idx)
{
    if (idx < 0 || idx >= g_app.all_count || !g_app.all_results) return;
    g_display_mode = 2;
    g_display_idx = idx;
    gui_refresh_spectrogram();
}

/* ─── Effacer le spectrogramme affiché ─────────────────────────── */
void gui_clear_spectrogram(void)
{
    g_display_mode = 0;
    g_display_idx = -1;
    gui_refresh_spectrogram();
}
