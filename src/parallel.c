/*
 * parallel.c — Analyse parallèle de fichiers
 *
 * PROBLEME IDENTIFIE : FFmpeg (audio_decode) corrompt le HEAP du thread.
 * Toute allocation heap (malloc/calloc) apres audio_decode() plante.
 *
 * SOLUTION : Chaque fichier est traite dans un thread dedie qui fait
 * TOUT le travail (decode + metriques). Le thread d'analyse ne fait que
 * creer les threads et attendre les resultats.
 */

#include "parallel.h"
#include "audio_decode.h"
#include "dsp_fft.h"
#include "dsp_metrics.h"
#include "dsp_problems.h"
#include "scoring.h"
#include "spectrogram.h"
#include <string.h>
#include <stdio.h>
#include <windows.h>

/* ─── Structure pour le thread de travail par fichier ─────────────── */
typedef struct {
    const char *filepath;
    bool generate_spec;
    AnalysisResult *out;
    int done;
    HANDLE event;
    const FileProgress *prog;   /* progression par etape (peut etre NULL) */
} FileTask;

/* Rapporte une etape a 0-100 % de la tranche allouee au fichier.
   NB : thread-safe (PostMessage dans le callback) et sans allocation CRT
   (le callback GUI utilise HeapAlloc, pas malloc). */
static void report_progress(FileTask *task, int step, const char *msg)
{
    const FileProgress *p = task->prog;
    if (!p || !p->cb) return;
    int pct = p->pct_base + (p->pct_span * step) / 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    p->cb(pct, msg, p->user);
}

/* ─── Fonction du thread de travail (decode + metriques) ─────────── */
/* Ce thread fait TOUT : audio_decode + toutes les metriques.
   FFmpeg corrompt la stack/heap de CE thread, mais c'est isole. */
static DWORD WINAPI file_worker(LPVOID lpParam)
{
    FileTask *task = (FileTask *)lpParam;
    const char *filepath = task->filepath;
    AnalysisResult *out = task->out;

    log_msg("  [worker] DEMARRAGE thread=%lu\n", (unsigned long)GetCurrentThreadId());

    /* Initialiser le resultat */
    memset(out, 0, sizeof(AnalysisResult));

    if (!filepath) {
        strcpy(out->global_grade, "Erreur");
        task->done = 1;
        if (task->event) SetEvent(task->event);
        return 1;
    }

    /* Copier le chemin */
    strncpy(out->file, filepath, MAX_PATH_LEN - 1);
    out->file[MAX_PATH_LEN - 1] = '\0';

    const char *slash = strrchr(filepath, '\\');
    const char *name = slash ? slash + 1 : filepath;
    strncpy(out->name, name, MAX_NAME_LEN - 1);
    out->name[MAX_NAME_LEN - 1] = '\0';

    out->extension[0] = '\0';
    const char *dot = strrchr(name, '.');
    if (dot) strilower(out->extension, dot, sizeof(out->extension));

    /* Initialiser les champs unit */
    strcpy(out->m_bitrate.unit, "kbps");
    strcpy(out->m_sample_rate.unit, "Hz");
    strcpy(out->m_cutoff.unit, "Hz");
    strcpy(out->m_bandwidth.unit, "%");
    strcpy(out->m_crest_factor.unit, "dB");
    strcpy(out->m_clipping.unit, "%");
    strcpy(out->m_noise_floor.unit, "dBFS");
    strcpy(out->m_compression.unit, "%");
    strcpy(out->p_dc_offset.dc_offset.severity, "none");
    strcpy(out->p_phase.phase.severity, "none");
    strcpy(out->p_loudness.loudness.severity, "none");

    log_msg("  [worker] Init OK: %s\n", name);

    /* LUT dB→intensité du spectrogramme : construite AVANT audio_decode()
       (contexte sûr). Après FFmpeg, les fonctions math UCRT plantent dans
       ce thread — la LUT évite tout appel math dans la boucle de normalisation.
       (Défensif : WinMain l'appelle déjà au démarrage ; idempotent.) */
    spectro_lut_init();

    /* ─── DECODE ────────────────────────────────────────────────── */
    log_msg("  [worker] Appel audio_decode...\n");
    report_progress(task, 0, "Decodage audio...");
    AudioData ad = audio_decode(filepath);
    log_msg("  [worker] audio_decode retourne, mono=%p samples=%d\n",
            (void *)ad.mono, ad.num_samples);

    if (!ad.mono || ad.num_samples == 0) {
        log_msg("  [worker] ERREUR decodage: %s\n", ad.error);
        strncpy(out->error, ad.error, MAX_NAME_LEN - 1);
        out->global_score = 0;
        strcpy(out->global_grade, "Erreur");
        audio_free(&ad);
        task->done = 1;
        if (task->event) SetEvent(task->event);
        return 1;
    }

    /* Infos techniques */
    out->sample_rate = ad.sr;
    out->channels = ad.channels;
    out->bit_depth = ad.bit_depth;
    out->duration = (float)ad.num_samples / (float)ad.sr;
    out->is_lossy = ad.is_lossy;

    /* ─── 8 metriques ──────────────────────────────────────────── */
    report_progress(task, 12, "Metrique 1/8 : bitrate");
    log_msg("  [worker] Metrique 1/8: bitrate\n");
    out->m_bitrate = metric_bitrate(filepath, ad.bitrate_kbps, ad.is_lossy, ad.vbr,
                                    ad.sr, ad.channels, ad.bit_depth, out->duration);

    report_progress(task, 18, "Metrique 2/8 : frequence echantillonnage");
    log_msg("  [worker] Metrique 2/8: sample_rate\n");
    out->m_sample_rate = metric_sample_rate(ad.sr);

    report_progress(task, 24, "Metrique 3/8 : frequence de coupure");
    log_msg("  [worker] Metrique 3/8: cutoff\n");
    out->m_cutoff = metric_cutoff_frequency(ad.mono, ad.num_samples, ad.sr);

    report_progress(task, 30, "Metrique 4/8 : bande passante");
    log_msg("  [worker] Metrique 4/8: bandwidth\n");
    out->m_bandwidth = metric_bandwidth(out->m_cutoff.value, ad.sr);

    report_progress(task, 36, "Metrique 5/8 : facteur de crete");
    log_msg("  [worker] Metrique 5/8: crest_factor\n");
    out->m_crest_factor = metric_crest_factor(ad.mono, ad.num_samples);

    report_progress(task, 42, "Metrique 6/8 : clipping");
    log_msg("  [worker] Metrique 6/8: clipping\n");
    out->m_clipping = metric_clipping(ad.mono, ad.num_samples);

    report_progress(task, 48, "Metrique 7/8 : plancher de bruit");
    log_msg("  [worker] Metrique 7/8: noise_floor\n");
    out->m_noise_floor = metric_noise_floor(ad.mono, ad.num_samples, ad.sr, ad.is_lossy);

    report_progress(task, 54, "Metrique 8/8 : compression");
    log_msg("  [worker] Metrique 8/8: compression\n");
    out->m_compression = metric_compression(ad.bitrate_kbps, ad.sr, ad.channels,
                                            ad.bit_depth, ad.is_lossy);

    /* ─── 3 detections problemes ───────────────────────────────── */
    report_progress(task, 62, "Detection 1/3 : offset DC");
    log_msg("  [worker] Detection 1/3: DC offset\n");
    out->p_dc_offset = detect_dc_offset(ad.mono, ad.num_samples);

    report_progress(task, 68, "Detection 2/3 : inversion de phase");
    log_msg("  [worker] Detection 2/3: phase\n");
    if (ad.stereo[0] && ad.stereo[1]) {
        out->p_phase = detect_phase_inversion(ad.stereo[0], ad.stereo[1], ad.num_samples);
    } else {
        memset(&out->p_phase, 0, sizeof(MetricResult));
        strcpy(out->p_phase.phase.severity, "none");
    }

    report_progress(task, 74, "Detection 3/3 : loudness");
    log_msg("  [worker] Detection 3/3: loudness\n");
    out->p_loudness = detect_loudness(ad.mono, ad.num_samples, ad.sr);

    /* ─── Spectrogramme ────────────────────────────────────────── */
    if (task->generate_spec) {
        report_progress(task, 80, "Generation du spectrogramme...");
        log_msg("  [worker] Generation spectrogramme...\n");
        bool spec_ok = generate_spectrogram_buffer(ad.mono, ad.num_samples, ad.sr,
                                    &out->spec_buffer, &out->spec_width, &out->spec_height,
                                    &out->spec_duration);
        log_msg("  [worker] Spectrogramme: ok=%d buf=%p w=%d h=%d dur=%.1fs\n",
                spec_ok ? 1 : 0, (void *)out->spec_buffer, out->spec_width, out->spec_height,
                out->spec_duration);
    }

    /* ─── Score global ─────────────────────────────────────────── */
    report_progress(task, 96, "Calcul du score global...");
    out->global_score = (float)((int)(compute_global_score(out) * 10)) / 10.0f;
    strcpy(out->global_grade, (char *)grade_label(out->global_score));
    out->all_idx = -1;

    log_msg("  [worker] Score: %.1f (%s)\n", out->global_score, out->global_grade);
    report_progress(task, 100, "Analyse terminee");

    audio_free(&ad);
    log_msg("  [worker] FIN thread=%lu\n", (unsigned long)GetCurrentThreadId());

    task->done = 1;
    if (task->event) SetEvent(task->event);
    return 0;
}

/* ─── API publique : analyse un fichier (inline, pas de sous-thread) ── */
/*
 * En mode sequentiel, le thread d'analyse a deja 32Mo de stack.
 * On appelle file_worker DIRECTEMENT (pas de CreateThread) pour :
 *   - eviter la 2e allocation de stack (32Mo) qui plante en Debug
 *   - reduire la profondeur d'appels
 *   - garder l'isolation FFmpeg dans le meme thread 32Mo
 */
void do_analyze_file(const char *filepath, bool generate_spec, AnalysisResult *out,
                     const FileProgress *prog)
{
    log_msg("  [do_analyze_file] DEMARRAGE (inline)\n");

    FileTask task;
    task.filepath = filepath;
    task.generate_spec = generate_spec;
    task.out = out;
    task.done = 0;
    task.event = NULL;  /* pas d'event en mode inline */
    task.prog = prog;   /* progression par etape (peut etre NULL) */

    /* Appel direct — pas de CreateThread, pas de WaitForSingleObject */
    file_worker(&task);

    log_msg("  [do_analyze_file] FIN (done=%d)\n", task.done);
}

/* ─── Analyse par lot ─────────────────────────────────────────────── */
void analyze_batch(const char *paths[MAX_FILES], int num_files, bool parallel,
                   int num_workers, bool generate_spec,
                   AnalysisResult **out_results, int *out_count,
                   ProgressCallback progress_cb, void *user_data)
{
    log_msg("[batch] Debut: %d fichiers, parallel=%d, workers=%d\n",
            num_files, parallel ? 1 : 0, num_workers);

    *out_results = (AnalysisResult *)calloc(num_files, sizeof(AnalysisResult));
    *out_count = 0;

    if (!*out_results) {
        log_msg("[batch] ERREUR: allocation echouee\n");
        return;
    }

    if (!parallel || num_files <= 1 || num_workers <= 1) {
        log_msg("[batch] Mode SEQUENTIEL\n");
        for (int i = 0; i < num_files; i++) {
            log_msg("[batch] Fichier %d/%d: '%s'\n",
                    i + 1, num_files, paths[i] ? paths[i] : "NULL");
            FileProgress prog;
            prog.cb = progress_cb;
            prog.user = user_data;
            prog.pct_base = i * 100 / num_files;
            prog.pct_span = 100 / num_files;
            do_analyze_file(paths[i], generate_spec, &(*out_results)[i],
                            progress_cb ? &prog : NULL);
            (*out_results)[i].all_idx = i;
            (*out_count)++;
        }
    } else {
        /* Mode parallele : chaque fichier dans son propre thread */
        log_msg("[batch] Mode PARALLELE (%d workers)\n", num_workers);
        HANDLE threads[MAX_FILES];
        memset(threads, 0, sizeof(threads));
        int active = 0;

        /* Tranches de progression par fichier — valides tant que cette
           fonction attend la fin de tous les threads (stack locale). */
        FileProgress progs[MAX_FILES];
        for (int i = 0; i < num_files; i++) {
            progs[i].cb = progress_cb;
            progs[i].user = user_data;
            progs[i].pct_base = i * 100 / num_files;
            progs[i].pct_span = 100 / num_files;
        }

        for (int i = 0; i < num_files && active < num_workers; i++) {
            FileTask *task = (FileTask *)calloc(1, sizeof(FileTask));
            if (!task) continue;
            task->filepath = paths[i];
            task->generate_spec = generate_spec;
            task->out = &(*out_results)[i];
            task->done = 0;
            task->prog = progress_cb ? &progs[i] : NULL;
            task->event = CreateEvent(NULL, TRUE, FALSE, NULL);
            if (!task->event) { free(task); continue; }

            threads[i] = CreateThread(NULL, 32 * 1024 * 1024, file_worker, task, 0, NULL);
            if (threads[i]) {
                active++;
                (*out_count)++;
            } else {
                CloseHandle(task->event);
                free(task);
            }
        }

        for (int i = 0; i < num_files; i++) {
            if (threads[i]) {
                WaitForSingleObject(threads[i], INFINITE);
                CloseHandle(threads[i]);
            }
        }
    }
}

/* ─── Nettoyage ──────────────────────────────────────────────────── */
void free_analysis_result(AnalysisResult *r)
{
    if (!r) return;
    if (r->spec_buffer) {
        VirtualFree(r->spec_buffer, 0, MEM_RELEASE);  /* VirtualAlloc, pas malloc */
        r->spec_buffer = NULL;
    }
}