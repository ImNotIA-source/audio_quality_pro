/*
 * gui_dialogs.c — Dialogs et gestionnaires d'action — Unicode
 */

#pragma execution_character_set("utf-8")

#include "gui.h"
#include "parallel.h"
#include "export.h"
#include <commdlg.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

/* ─── Helpers conversion ────────────────────────────────────────── */
static void utf8_to_wchar(const char *src, wchar_t *dst, int dst_size)
{
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (needed > dst_size) needed = dst_size;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, needed);
}

/* ─── Callbacks de progression pour threads (thread-safe via PostMessage) ──── */
static void on_progress(int percentage, const char *message, void *user_data)
{
    HWND hwnd = (HWND)user_data;
    if (!hwnd) return;

    /* Allouer un message de progression et le poster sur le thread UI.
       NB : VirtualAlloc (pas HeapAlloc/malloc) — cette fonction est aussi
       appelee dans le thread d'analyse apres audio_decode() (FFmpeg corrompt
       le heap CRT) ; VirtualAlloc est l'allocation OS approuvee (brief §9.2). */
    ProgressMsg *pm = (ProgressMsg *)VirtualAlloc(NULL, sizeof(ProgressMsg),
                                                  MEM_COMMIT | MEM_RESERVE,
                                                  PAGE_READWRITE);
    if (!pm) return;

    pm->percentage = percentage;
    if (message) {
        int needed = MultiByteToWideChar(CP_UTF8, 0, message, -1, NULL, 0);
        if (needed > (int)_countof(pm->message)) needed = (int)_countof(pm->message);
        MultiByteToWideChar(CP_UTF8, 0, message, -1, pm->message, needed);
    } else {
        pm->message[0] = L'\0';
    }

    /* Poster sur le thread UI — le handler dans MainWndProc traitera la mise à jour */
    PostMessageW(hwnd, WM_PROGRESS_UPDATE, 0, (LPARAM)pm);
}

/* ─── Thread d'analyse ───────────────────────────────────────────── */
/* Version allergee : plus de tableau 532KB sur le heap. */
typedef struct {
    HWND hwnd;
    char **paths;              /* tableau heap de chaines heap (a liberer) */
    int num_files;
    bool parallel;
    int num_workers;
    bool generate_spec;
} AnalyzeParams;

static DWORD WINAPI do_analyze_thread(LPVOID lpParam)
{
    AnalyzeParams *params = (AnalyzeParams *)lpParam;

    log_msg("\n[analyze_thread %lu] === DÉBUT ===\n",
            (unsigned long)GetCurrentThreadId());

    /* Libérer anciens résultats (pas d'accès UI ici) */
    log_msg("[analyze_thread] Nettoyage anciens résultats...\n");
    if (g_app.all_results) {
        for (int i = 0; i < g_app.all_count; i++)
            free_analysis_result(&g_app.all_results[i]);
        free(g_app.all_results);
        g_app.all_results = NULL;
        g_app.all_count = 0;
    }
    if (g_app.filtered_results) {
        for (int i = 0; i < g_app.filtered_count; i++)
            free_analysis_result(&g_app.filtered_results[i]);
        free(g_app.filtered_results);
        g_app.filtered_results = NULL;
        g_app.filtered_count = 0;
    }

    log_msg("[analyze_thread] Lancement analyse...\n");

    /*
     * Mode SEQUENTIEL (cas courant : 1 fichier ou parallel=0) :
     * Appeler do_analyze DIRECTEMENT pour minimiser la profondeur de stack.
     * Le compilateur Debug (/RTC1) génère des stack frames énormes.
     */
    if (!params->parallel || params->num_files <= 1 || params->num_workers <= 1) {
        /* Allocation des résultats */
        g_app.all_results = (AnalysisResult *)calloc(params->num_files, sizeof(AnalysisResult));
        g_app.all_count = 0;
        if (!g_app.all_results) {
            log_msg("[analyze_thread] ERREUR: allocation echouee\n");
            g_app.filtered_count = 0;
            PostMessageW(params->hwnd, WM_USER + 1, 0, (LPARAM)1);
            for (int i = 0; i < params->num_files; i++) free(params->paths[i]);
            free(params->paths);
            free(params);
            g_app.analyzing = false;
            return 1;
        }

        /* Boucle séquentielle — do_analyze est appelé DIRECTEMENT.
           La progression par étape arrive depuis file_worker (report_progress). */
        for (int i = 0; i < params->num_files; i++) {
            log_msg("[analyze] Fichier %d/%d: '%s'\n",
                    i + 1, params->num_files, params->paths[i] ? params->paths[i] : "NULL");
            FileProgress prog;
            prog.cb = on_progress;
            prog.user = (void *)params->hwnd;
            prog.pct_base = i * 100 / params->num_files;
            prog.pct_span = 100 / params->num_files;
            do_analyze_file(params->paths[i], params->generate_spec,
                            &g_app.all_results[i], &prog);
            g_app.all_results[i].all_idx = i;
            g_app.all_count++;
        }
    } else {
        /* Mode PARALLELE : passer par analyze_batch (threads internes) */
        log_msg("[analyze] Mode PARALLELE (%d workers)\n", params->num_workers);
        analyze_batch((const char **)params->paths, params->num_files, 1,
                      params->num_workers, params->generate_spec,
                      &g_app.all_results, &g_app.all_count,
                      on_progress, (void *)params->hwnd);
    }

    /* Plus de filtres : le tableau affiche directement all_results */
    g_app.filtered_results = NULL;
    g_app.filtered_count = 0;

    /* Notifier le thread UI */
    log_msg("[analyze_thread] PostMessage WM_USER+1...\n");
    PostMessageW(params->hwnd, WM_USER + 1, (WPARAM)g_app.all_count, (LPARAM)1);
    log_msg("[analyze_thread] PostMessage OK\n");

    /* Nettoyage des chemins (chaques chaines + tableau) */
    for (int i = 0; i < params->num_files; i++)
        free(params->paths[i]);
    free(params->paths);
    free(params);
    g_app.analyzing = false;
    log_msg("[analyze_thread] === FIN ===\n\n");

    return 0;
}

/* ─── WM_USER + 1: mise à jour post-analyse ──────────────────────── */
/* Doit être traité dans MainWndProc — ajouté via un cas séparé */

/* ─── Parcourir ──────────────────────────────────────────────────── */
void gui_on_browse(HWND hwnd)
{
    /* Essayer d'abord un fichier */
    wchar_t filepath[MAX_PATH_LEN] = {0};
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = filepath;
    ofn.nMaxFile = MAX_PATH_LEN;
    ofn.lpstrFilter = L"Fichiers audio\0*.mp3;*.wav;*.flac;*.m4a;*.ogg;*.opus;*.aiff;*.wma;*.wv\0Tous fichiers\0*.*\0";
    ofn.lpstrTitle = L"Sélectionner un fichier audio";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&ofn)) {
        SetDlgItemTextW(hwnd, IDC_PATH_INPUT, filepath);
        /* Convertir pour usage interne UTF-8 */
        char utf8path[MAX_PATH_LEN];
        WideCharToMultiByte(CP_UTF8, 0, filepath, -1, utf8path, MAX_PATH_LEN, NULL, NULL);
        strncpy_s(g_app.path_buffer, MAX_PATH_LEN, utf8path, _TRUNCATE);
        return;
    }

}

/* ─── Analyser ───────────────────────────────────────────────────── */
void gui_on_analyze(HWND hwnd)
{
    log_msg("\n[gui] Bouton Analyser cliqué (thread UI %lu)\n",
            (unsigned long)GetCurrentThreadId());

    /* Lire le chemin */
    wchar_t wpath[MAX_PATH_LEN] = {0};
    GetWindowTextW(GetDlgItem(hwnd, IDC_PATH_INPUT), wpath, _countof(wpath));
    
    /* Convertir wchar → UTF-8 pour le traitement interne */
    char path[MAX_PATH_LEN];
    WideCharToMultiByte(CP_UTF8, 0, wpath, -1, path, MAX_PATH_LEN, NULL, NULL);

    log_msg("[gui] Chemin: %s\n", path);

    /* Un fichier unique uniquement (pas de dossier).
       NB : API W (wide) — 'path' est UTF-8 et les APIs 'A' utilisent CP_ACP :
       un chemin accentué (ex. « à ») serait mal résolu et rejeté à tort. */
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        MessageBoxW(hwnd, L"Veuillez sélectionner un FICHIER audio (un dossier n'est pas accepté).",
                    L"Chemin invalide", MB_ICONWARNING | MB_OK);
        return;
    }
    
    if (strlen(path) == 0) {
        MessageBoxW(hwnd, L"Veuillez entrer le chemin d'un fichier audio.",
                    L"Aucun chemin", MB_ICONWARNING | MB_OK);
        return;
    }

    /* Collecter les fichiers — allouer sur le heap pour ne pas saturer la stack UI (532KB) */
    log_msg("[gui] Collecte des fichiers...\n");
    char (*files)[MAX_PATH_LEN] = (char (*)[MAX_PATH_LEN])calloc(MAX_FILES, MAX_PATH_LEN);
    if (!files) {
        MessageBoxW(hwnd, L"Erreur d'allocation mémoire.", L"Erreur", MB_ICONERROR | MB_OK);
        return;
    }
    int num_files = collect_files(path, files);
    log_msg("[gui] %d fichier(s) trouvé(s)\n", num_files);
    if (num_files == 0) {
        free(files);
        MessageBoxW(hwnd, L"Le fichier sélectionné n'est pas un format audio supporté.",
                    L"Aucun fichier", MB_ICONWARNING | MB_OK);
        return;
    }

    /* Options fixes : fichier unique, spectrogramme toujours généré */

    /* Désactiver les contrôles pendant l'analyse */
    EnableWindow(GetDlgItem(hwnd, IDC_BTN_ANALYZE), FALSE);
    g_app.analyzing = true;

    /* Reset progression */
    SendMessageW(GetDlgItem(hwnd, IDC_PROGRESS_BAR), PBM_SETPOS, 0, 0);
    SetDlgItemTextW(hwnd, IDC_PROGRESS_LABEL, L"Analyse en cours...");

    /* Lancer le thread d'analyse */
    log_msg("[gui] Création thread d'analyse...\n");

    /* Construire un tableau de chaines dupliquees sur le heap */
    char **paths = (char **)calloc(num_files, sizeof(char *));
    if (!paths) {
        free(files);
        MessageBoxW(hwnd, L"Erreur d'allocation mémoire.", L"Erreur", MB_ICONERROR | MB_OK);
        return;
    }
    for (int i = 0; i < num_files; i++)
        paths[i] = _strdup(files[i]);
    free(files);  /* plus besoin du tableau brut */

    /* Struct allergee (plus de gros tableau 532KB) */
    AnalyzeParams *params = (AnalyzeParams *)calloc(1, sizeof(AnalyzeParams));
    if (!params) {
        for (int i = 0; i < num_files; i++) free(paths[i]);
        free(paths);
        MessageBoxW(hwnd, L"Erreur d'allocation mémoire.", L"Erreur", MB_ICONERROR | MB_OK);
        return;
    }
    params->hwnd = hwnd;
    params->paths = paths;
    params->num_files = num_files;
    params->parallel = false;
    params->num_workers = 1;
    params->generate_spec = true;

    /* Stack de 32Mo — le compilateur Debug (/RTC1) génère des stack frames énormes */
    g_app.hAnalyzeThread = CreateThread(NULL, 32 * 1024 * 1024, do_analyze_thread, params, 0, NULL);
    log_msg("[gui] Thread créé (handle=%p)\n", (void *)g_app.hAnalyzeThread);
}

/* ─── Export CSV ─────────────────────────────────────────────────── */
void gui_on_export_csv(HWND hwnd)
{
    const AnalysisResult *results = g_app.filtered_results && g_app.filtered_count > 0
        ? g_app.filtered_results : g_app.all_results;
    int count = g_app.filtered_count > 0 ? g_app.filtered_count : g_app.all_count;

    if (count == 0) return;

    wchar_t filepath[MAX_PATH_LEN] = L"rapport_qualite_pro.csv";
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = filepath;
    ofn.nMaxFile = MAX_PATH_LEN;
    ofn.lpstrDefExt = L"csv";
    ofn.lpstrFilter = L"Fichiers CSV\0*.csv\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn)) {
        char utf8path[MAX_PATH_LEN];
        WideCharToMultiByte(CP_UTF8, 0, filepath, -1, utf8path, MAX_PATH_LEN, NULL, NULL);
        if (export_csv(results, count, utf8path)) {
            MessageBoxW(hwnd, L"Rapport CSV exporté avec succès.", L"Export", MB_ICONINFORMATION | MB_OK);
        } else {
            MessageBoxW(hwnd, L"Erreur lors de l'export CSV.", L"Export", MB_ICONERROR | MB_OK);
        }
    }
}

/* ─── Export JSON ────────────────────────────────────────────────── */
void gui_on_export_json(HWND hwnd)
{
    const AnalysisResult *results = g_app.filtered_results && g_app.filtered_count > 0
        ? g_app.filtered_results : g_app.all_results;
    int count = g_app.filtered_count > 0 ? g_app.filtered_count : g_app.all_count;

    if (count == 0) return;

    wchar_t filepath[MAX_PATH_LEN] = L"rapport_qualite_pro.json";
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = filepath;
    ofn.nMaxFile = MAX_PATH_LEN;
    ofn.lpstrDefExt = L"json";
    ofn.lpstrFilter = L"Fichiers JSON\0*.json\0";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn)) {
        char utf8path[MAX_PATH_LEN];
        WideCharToMultiByte(CP_UTF8, 0, filepath, -1, utf8path, MAX_PATH_LEN, NULL, NULL);
        if (export_json(results, count, utf8path)) {
            MessageBoxW(hwnd, L"Rapport JSON exporté avec succès.", L"Export", MB_ICONINFORMATION | MB_OK);
        } else {
            MessageBoxW(hwnd, L"Erreur lors de l'export JSON.", L"Export", MB_ICONERROR | MB_OK);
        }
    }
}

/* ─── Export tout ────────────────────────────────────────────────── */
void gui_on_export_both(HWND hwnd)
{
    const AnalysisResult *results = g_app.filtered_results && g_app.filtered_count > 0
        ? g_app.filtered_results : g_app.all_results;
    int count = g_app.filtered_count > 0 ? g_app.filtered_count : g_app.all_count;

    if (count == 0) return;

    BROWSEINFOW bi = {0};
    bi.lpszTitle = L"Sélectionner un dossier pour l'export";
    bi.ulFlags = BIF_RETURNONLYFSDIRS;

    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t dirpath[MAX_PATH_LEN] = {0};
        SHGetPathFromIDListW(pidl, dirpath);
        CoTaskMemFree(pidl);

        char utf8dir[MAX_PATH_LEN];
        WideCharToMultiByte(CP_UTF8, 0, dirpath, -1, utf8dir, MAX_PATH_LEN, NULL, NULL);

        char csv_path[MAX_PATH_LEN + 32];
        char json_path[MAX_PATH_LEN + 32];
        snprintf(csv_path, sizeof(csv_path), "%s\\rapport_qualite_pro.csv", utf8dir);
        snprintf(json_path, sizeof(json_path), "%s\\rapport_qualite_pro.json", utf8dir);

        bool csv_ok = export_csv(results, count, csv_path);
        bool json_ok = export_json(results, count, json_path);

        if (csv_ok && json_ok) {
            MessageBoxW(hwnd, L"Rapports CSV et JSON exportés avec succès.",
                        L"Export", MB_ICONINFORMATION | MB_OK);
        } else {
            MessageBoxW(hwnd, L"Erreur lors d'un ou plusieurs exports.",
                        L"Export", MB_ICONWARNING | MB_OK);
        }
    }
}
