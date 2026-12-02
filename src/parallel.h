/*
 * parallel.h
 */
#ifndef PARALLEL_H
#define PARALLEL_H

#include "audio_quality.h"

void analyze_batch(const char *paths[MAX_FILES], int num_files, bool parallel,
                   int num_workers, bool generate_spec,
                   AnalysisResult **out_results, int *out_count,
                   ProgressCallback progress_cb, void *user_data);

/* Progression pas-à-pas d'un fichier : la tranche [pct_base, pct_base+pct_span]
   du pourcentage global est répartie sur les étapes de l'analyse. */
typedef struct {
    ProgressCallback cb;      /* NULL = pas de progression */
    void *user;
    int  pct_base;            /* % global de départ (ex : i*100/num_files) */
    int  pct_span;            /* % alloués au fichier (100 s'il y en a un seul) */
} FileProgress;

/* Analyse directe d'un fichier (ecrit dans *out, pas de retour par valeur).
   prog peut être NULL (pas de progression). */
void do_analyze_file(const char *filepath, bool generate_spec, AnalysisResult *out,
                     const FileProgress *prog);

void free_analysis_result(AnalysisResult *r);

#endif
