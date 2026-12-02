/*
 * main.c — Point d'entrée de l'application
 * Analyseur de Qualité Audio PRO — Version C
 *
 * Compile avec MSVC (Visual Studio) via CMake.
 * Exécutable Windows autonome (pas de console).
 */

#include <windows.h>
#include <tlhelp32.h>
#include <oaidl.h>  /* COINIT_APARTMENTTHREADED (exclu par WIN32_LEAN_AND_MEAN) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "gui.h"
#include "parallel.h"
#include "spectrogram.h"
#include "palettes.h"

/* ─── Console de débogage ─────────────────────────────────────────── */
static FILE *g_log_file = NULL;
static CRITICAL_SECTION g_log_cs;

static void debug_console_init(void)
{
    InitializeCriticalSection(&g_log_cs);
#ifdef _DEBUG
    AllocConsole();
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
    SetConsoleTitleW(L"Audio Quality Pro — Debug Console");
#endif

    /* Ouvrir un fichier de log en parallèle */
    g_log_file = fopen("aqp_debug.log", "w");
    if (g_log_file) {
        fprintf(g_log_file, "=== Audio Quality Pro v%s — Debug Log ===\n", AQP_VERSION);
        fprintf(g_log_file, "PID: %lu\n", (unsigned long)GetCurrentProcessId());
    }

#ifdef _DEBUG
    fprintf(stderr, "=== Audio Quality Pro v%s — Debug Console ===\n", AQP_VERSION);
    fprintf(stderr, "PID: %lu\n", (unsigned long)GetCurrentProcessId());
    fprintf(stderr, "Logs egalement dans aqp_debug.log\n");
#endif
}

/* ─── Logging dual (console + fichier) — thread-safe ──────────────── */
void log_msg(const char *fmt, ...)
{
    va_list args;
    char buf[1024];

    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    EnterCriticalSection(&g_log_cs);
    {
#ifdef _DEBUG
        /* Console (uniquement en Debug) */
        fprintf(stderr, "%s", buf);
        fflush(stderr);
#endif
        /* Fichier */
        if (g_log_file) {
            fprintf(g_log_file, "%s", buf);
            fflush(g_log_file);
        }
    }
    LeaveCriticalSection(&g_log_cs);
}

/* ─── Cleanup ─────────────────────────────────────────────────────── */
static void debug_console_cleanup(void)
{
    EnterCriticalSection(&g_log_cs);
    {
        if (g_log_file) {
            fclose(g_log_file);
            g_log_file = NULL;
        }
    }
    LeaveCriticalSection(&g_log_cs);
    DeleteCriticalSection(&g_log_cs);
}

/* Override WinMain cleanup to call debug_console_cleanup */
#define LOG_CLEANUP debug_console_cleanup()

/* ─── Handler d'exception global ──────────────────────────────────── */
static LONG WINAPI crash_handler(EXCEPTION_POINTERS *ep)
{
    const char *exc_name = "UNKNOWN";
    DWORD code = ep->ExceptionRecord->ExceptionCode;

    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:  exc_name = "ACCESS_VIOLATION"; break;
        case EXCEPTION_STACK_OVERFLOW:    exc_name = "STACK_OVERFLOW"; break;
        case 0xE06D7363:                  exc_name = "CPP_EXCEPTION"; break;
        default: break;
    }

    const DWORD64 fault_addr = (DWORD64)ep->ExceptionRecord->ExceptionAddress;

    /* ─── Liste des modules chargés + identification du module du crash ── */
    FILE *mf = fopen("aqp_modules.log", "w");
    if (mf) {
        fprintf(mf, "=== Modules chargés (crash à 0x%llX) ===\n", (unsigned long long)fault_addr);
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me;
            me.dwSize = sizeof(me);
            if (Module32FirstW(snap, &me)) {
                do {
                    DWORD64 base = (DWORD64)me.modBaseAddr;
                    SIZE_T size = me.modBaseSize;
                    int hit = (fault_addr >= base && fault_addr < base + size) ? 1 : 0;
                    char modname[512];
                    WideCharToMultiByte(CP_UTF8, 0, me.szModule, -1, modname, (int)sizeof(modname), NULL, NULL);
                    fprintf(mf, "%s base=0x%012llX size=0x%08llX  %s\n",
                            hit ? "<<< FAULT" : "       ",
                            (unsigned long long)base,
                            (unsigned long long)size,
                            modname);
                    if (hit) {
                        DWORD64 off = fault_addr - base;
                        fprintf(mf, "        >>> RVA du crash dans ce module = 0x%llX\n",
                                (unsigned long long)off);
                    }
                } while (Module32NextW(snap, &me));
            }
            CloseHandle(snap);
        }
        fclose(mf);
    }

    char crash_buf[2048];
    snprintf(crash_buf, sizeof(crash_buf),
        "\n================================================================\n"
        "*** CRASH DETECTE ! ***\n"
        "Code: 0x%08lx (%s)\n"
        "Adresse: 0x%p\n"
        "Thread ID: %lu\n"
        "Modules: voir aqp_modules.log\n"
        "================================================================\n",
        (unsigned long)code, exc_name,
        ep->ExceptionRecord->ExceptionAddress,
        (unsigned long)GetCurrentThreadId());

    /* Ecrire dans le fichier de log */
    if (g_log_file) {
        fprintf(g_log_file, "%s", crash_buf);
        fflush(g_log_file);
        fclose(g_log_file);
        g_log_file = NULL;
    }

    /* Ecrire aussi dans un fichier crash dédié */
    FILE *f = fopen("aqp_crash.log", "a");
    if (f) {
        fprintf(f, "%s", crash_buf);
        fclose(f);
    }

    /* Afficher une MessageBox pour que l'utilisateur puisse lire */
    MessageBoxA(NULL, crash_buf, "Audio Quality Pro — CRASH",
                MB_ICONERROR | MB_OK | MB_TOPMOST);

    /* Attendre un peu pour que la console reste visible */
    Sleep(5000);

    return EXCEPTION_EXECUTE_HANDLER;  /* Terminer proprement */
}

/* ─── Boucle de messages ─────────────────────────────────────────── */
static int run_message_loop(void)
{
    MSG msg = {0};

    log_msg("[main] Boucle de messages demarree.\n");

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        /* Ne pas traduire les raccourcis clavier pour les dialogues */
        if (!IsDialogMessageW(msg.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    log_msg("[main] Boucle de messages terminee. Exit code: %d\n", (int)msg.wParam);
    return (int)msg.wParam;
}

/* ─── Mode headless (test) : analyse un fichier sans GUI ────────── */
typedef struct {
    char          *file;
    AnalysisResult *res;
} HLTask;

static DWORD WINAPI hl_worker(LPVOID lp)
{
    HLTask *t = (HLTask *)lp;
    do_analyze_file(t->file, true, t->res, NULL);   /* generate_spec = true */
    return 0;
}

/* ─── WinMain ────────────────────────────────────────────────────── */
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    /* Console de debogage */
    debug_console_init();
    log_msg("[main] WinMain demarree.\n");

    /* Handler d'exception global */
    SetUnhandledExceptionFilter(crash_handler);

    /* LUT dB→intensité du spectrogramme : construite ICI (thread principal,
       contexte sûr AVANT tout FFmpeg). Après audio_decode(), les fonctions math
       UCRT (log10f…) plantent dans le thread d'analyse — la LUT évite tout appel
       math dans la boucle de normalisation (voir brief_compilation.md §6.2/§9.2). */
    spectro_lut_init();

    /* ─── Mode headless (test) : audio_quality_pro.exe "<fichier>" ────
       Analyse dans un thread 32Mo (même contexte que l'app réelle) puis quitte. */
    {
        const wchar_t *cmd = GetCommandLineW();
        const wchar_t *p = cmd;
        if (*p == L'"') { p++; while (*p && *p != L'"') p++; if (*p == L'"') p++; }
        else { while (*p && *p != L' ') p++; }
        while (*p == L' ') p++;
        wchar_t filearg[1024];
        int n = 0;
        bool inq = (*p == L'"');
        if (inq) p++;
        while (*p && n < 1023) {
            if (inq)      { if (*p == L'"') break; filearg[n++] = *p++; }
            else          { if (*p == L' ')  break; filearg[n++] = *p++; }
        }
        filearg[n] = L'\0';
        if (n > 0) {
            char file[1024];
            WideCharToMultiByte(CP_UTF8, 0, filearg, -1, file, 1024, NULL, NULL);
            log_msg("[headless] analyser: %s\n", file);
            HLTask task = { _strdup(file), (AnalysisResult *)calloc(1, sizeof(AnalysisResult)) };
            if (!task.file || !task.res) { log_msg("[headless] alloc err\n"); LOG_CLEANUP; return 1; }
            HANDLE h = CreateThread(NULL, 32 * 1024 * 1024, hl_worker, &task, 0, NULL);
            if (h) { WaitForSingleObject(h, INFINITE); CloseHandle(h); }
            /* Statistiques du buffer d'intensité (vérifie qu'il n'est ni vide ni saturé) */
            if (task.res->spec_buffer && task.res->spec_width > 0 && task.res->spec_height > 0) {
                const uint8_t *sb = task.res->spec_buffer;
                size_t npix = (size_t)task.res->spec_width * (size_t)task.res->spec_height;
                int mn = 255, mx = 0; unsigned long sum = 0; unsigned long nz = 0;
                for (size_t i = 0; i < npix; i++) {
                    int v = sb[i];
                    if (v < mn) mn = v;
                    if (v > mx) mx = v;
                    sum += (unsigned long)v;
                    if (v > 0) nz++;
                }
                log_msg("[headless] spec stats: min=%d max=%d mean=%.1f non-zero=%.1f%% (%llu px)\n",
                        mn, mx, (double)(sum / (unsigned long)npix),
                        100.0 * (double)nz / (double)npix, (unsigned long long)npix);
            }
            /* Dump PNG optionnel (vérification visuelle) : AQP_PNG=<chemin> audio_quality_pro.exe <fichier>
               Rendu identique à la GUI : palette (AQP_PAL, défaut 1=Magma) + gamma (AQP_GAMMA, défaut 0.7),
               basse fréquence en bas. */
            if (task.res->spec_buffer && task.res->spec_width > 0 && task.res->spec_height > 0) {
                const char *png_env = getenv("AQP_PNG");
                if (png_env && png_env[0]) {
                    int w = task.res->spec_width, h = task.res->spec_height;
                    int pal = 1;
                    const char *pal_env = getenv("AQP_PAL");
                    if (pal_env && pal_env[0]) pal = atoi(pal_env);
                    uint8_t *rgb = (uint8_t *)calloc(1, (size_t)w * (size_t)h * 3u);
                    if (rgb) {
                        float GAMMA = 0.7f; /* identique à ensure_lut() de gui_spectrogram.c */
                        const char *gam_env = getenv("AQP_GAMMA");
                        if (gam_env && gam_env[0]) { GAMMA = (float)atof(gam_env); if (GAMMA <= 0.01f) GAMMA = 1.0f; }
                        for (int y = 0; y < h; y++) {
                            for (int x = 0; x < w; x++) {
                                float t = (float)task.res->spec_buffer[(size_t)y * (size_t)w + (size_t)x] / 255.0f;
                                t = powf(t, GAMMA);
                                int idx = (int)(t * 255.0f + 0.5f);
                                if (idx > 255) idx = 255;
                                uint8_t c[3];
                                pal_rgb(idx, pal, c);
                                size_t di = ((size_t)(h - 1 - y) * (size_t)w + (size_t)x) * 3u;
                                rgb[di]     = c[0];
                                rgb[di + 1] = c[1];
                                rgb[di + 2] = c[2];
                            }
                        }
                        int ok = save_spectrogram_png(rgb, w, h, png_env);
                        log_msg("[headless] PNG %s : %s (%dx%d)\n", png_env, ok ? "OK" : "ECHEC", w, h);
                        free(rgb);
                    }
                }
            }
            log_msg("[headless] FIN score=%.1f spec=%p w=%d h=%d dur=%.1fs\n",
                    task.res->global_score, (void *)task.res->spec_buffer,
                    task.res->spec_width, task.res->spec_height, task.res->spec_duration);
            free_analysis_result(task.res);
            free(task.res);
            free(task.file);
            LOG_CLEANUP;
            return 0;
        }
    }

    /* ─── Mono-instance ────────────────────────────────────────────
       Une seconde instance empilerait sa fenetre sur la premiere
       (spectrogrammes superposes, exe verrouille a la recompile).
       Le mode headless (au-dessus) n'est pas concerne. */
    {
        HANDLE hMutex = CreateMutexW(NULL, FALSE,
                                     L"AudioQualityPro_SingleInstance_v2");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            log_msg("[main] Instance deja ouverte — 2e lancement refuse.\n");
            MessageBoxW(NULL,
                        L"Audio Quality Pro est deja ouverte.\n"
                        L"Fenetre existante : reduire ou la fermer, puis relancer.",
                        L"Application deja ouverte",
                        MB_ICONINFORMATION | MB_OK);
            if (hMutex) CloseHandle(hMutex);
            LOG_CLEANUP;
            return 1;
        }
        /* NB : le handle est volontairement conserve (jamais ferme) :
           le mutex doit vivre aussi longtemps que le processus. */
    }

    /* Initialiser COM (necessaire pour SHBrowseForFolder) */
    log_msg("[main] Init COM...\n");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    /* Initialiser les controles communs */
    log_msg("[main] Init GUI...\n");
    gui_init(hInstance);

    /* Creer la fenetre principale */
    log_msg("[main] Creation fenetre principale...\n");
    HWND hwnd = gui_create_main_window(hInstance);
    if (!hwnd) {
        log_msg("[main] ERREUR: fenetre principale non creee.\n");
        MessageBoxW(NULL, L"Erreur lors de la creation de la fenetre principale.",
                    L"Erreur", MB_ICONERROR | MB_OK);
        CoUninitialize();
        return 1;
    }
    log_msg("[main] Fenetre creee OK (HWND=%p)\n", (void *)hwnd);

    /* Lancer la boucle de messages */
    int result = run_message_loop();

    /* Nettoyage COM */
    CoUninitialize();

    log_msg("[main] Fermeture normale.\n");
    log_msg("[main] WinMain terminee.\n");

#ifdef _DEBUG
    /* Garder la console ouverte pour lecture des logs */
    log_msg("\nAppuyez sur ENTREE pour fermer la console...\n");
    Sleep(3000);  /* 3 secondes de grace pour lire */
#endif

    /* Fermer le fichier de log et cleanup mutex */
    LOG_CLEANUP;

    return result;
}
