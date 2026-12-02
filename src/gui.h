/*
 * gui.h — Interface graphique Windows native
 */

#ifndef GUI_H
#define GUI_H

#include <windows.h>
#include "audio_quality.h"

/* ─── Messages personnalisés ─────────────────────────────────────── */
#define WM_PROGRESS_UPDATE   (WM_USER + 100)

/* ─── Classes des contrôles custom (rendu dans WM_PAINT) ────────── */
#define AQPS_SPECTRO_CLASS   L"AQPSpectroCtrl"
#define AQPS_BADGE_CLASS     L"AQPSBadgeBar"

/* ─── Données de progression (allouées par on_progress, libérées par MainWndProc) ── */
typedef struct {
    int percentage;
    wchar_t message[512];
} ProgressMsg;

/* ─── IDs des contrôles ──────────────────────────────────────────── */
#define IDC_PATH_INPUT       1001
#define IDC_BTN_BROWSE       1002
#define IDC_BTN_ANALYZE      1003
#define IDC_PROGRESS_BAR     1008
#define IDC_PROGRESS_LABEL   1009
#define IDC_BADGE_BAR        1011
#define IDC_SPECTRO_LABEL    1012
#define IDC_BTN_EXPORT_CSV   1013
#define IDC_BTN_EXPORT_JSON  1014
#define IDC_BTN_EXPORT_BOTH  1015
#define IDC_CB_PALETTE       1023
#define IDC_BTN_ABOUT        1016
#define IDC_STATUS_BAR       2000

/* ─── Métriques affichées dans la barre de badges ────────────────── */
#define NUM_BADGES 10

/* ─── État global de l'application ───────────────────────────────── */
typedef struct {
    /* Fenêtre principale */
    HWND hwndMain;

    /* Résultats */
    AnalysisResult *all_results;
    int all_count;
    AnalysisResult *filtered_results;
    int filtered_count;

    /* Options */
    int palette_idx;   /* 0 Inferno, 1 Magma, 2 Turbo (défaut), 3 Viridis */

    /* Analyse en cours */
    bool analyzing;
    HANDLE hAnalyzeThread;

    /* Spectrogramme sélectionné */
    int selected_result_idx;

    /* Chemin saisi */
    char path_buffer[MAX_PATH_LEN];
} AppState;

/* ─── Fonctions GUI ──────────────────────────────────────────────── */
void gui_init(HINSTANCE hInstance);
HWND gui_create_main_window(HINSTANCE hInstance);
LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void gui_update_results_table(void);
void gui_show_spectrogram(int idx);
void gui_show_spectrogram_from_all(int idx);
void gui_register_spectro_class(HINSTANCE hInstance);
void gui_register_badge_class(HINSTANCE hInstance);
void gui_refresh_spectrogram(void);
void gui_clear_spectrogram(void);
void gui_refresh_badges(void);
DWORD WINAPI gui_analyze_thread(LPVOID lpParam);

/* ─── Callbacks d'action (définis dans gui_dialogs.c / gui_table.c) ─ */
void gui_on_browse(HWND hwnd);
void gui_on_analyze(HWND hwnd);
void gui_on_export_csv(HWND hwnd);
void gui_on_export_json(HWND hwnd);
void gui_on_export_both(HWND hwnd);
void gui_show_about(HWND hwnd);  /* Boîte « À propos » (gui_about.c) */

/* ─── Helpers partagés ──────────────────────────────────────────── */
COLORREF score_to_color(float score);

/* ─── État global ────────────────────────────────────────────────── */
extern AppState g_app;

#endif /* GUI_H */
