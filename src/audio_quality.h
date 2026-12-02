/*
 * audio_quality.h — Analyseur de qualité audio PRO en C
 * =====================================================
 * Header principal : constantes, types, structures partagées.
 * Compatible MSVC (Visual Studio) — C11.
 */

#ifndef AUDIO_QUALITY_H
#define AUDIO_QUALITY_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ─── Version ──────────────────────────────────────────────────────── */
#define AQP_VERSION       "2.3.0"
#define AQP_APP_NAME      "Analyseur de Qualité Audio PRO"

/* ─── Constantes DSP ───────────────────────────────────────────────── */
#define CLIPPING_THRESHOLD      0.98f
#define CUTOFF_DB_THRESHOLD    -25.0f
#define NOISE_WINDOW_MS         50

/* Formats supportés */
#define AQP_EXTENSIONS_COUNT   11
static const char *AQP_EXTENSIONS[AQP_EXTENSIONS_COUNT] = {
    ".mp3", ".wav", ".flac", ".m4a", ".ogg", ".oga", ".opus",
    ".aiff", ".aif", ".wma", ".wv"
};

static const char *AQP_LOSSY_EXTS[] = {
    ".mp3", ".m4a", ".ogg", ".oga", ".opus", ".wma"
};
#define AQP_LOSSY_COUNT  (sizeof(AQP_LOSSY_EXTS) / sizeof(AQP_LOSSY_EXTS[0]))

/* ─── Poids des métriques ─────────────────────────────────────────── */
#define WEIGHT_BITRATE        15
#define WEIGHT_SAMPLE_RATE    10
#define WEIGHT_BANDWIDTH      10
#define WEIGHT_CREST_FACTOR   10
#define WEIGHT_CLIPPING       20
#define WEIGHT_NOISE_FLOOR    10
#define WEIGHT_COMPRESSION    15
#define WEIGHT_CUTOFF         10
#define TOTAL_WEIGHT          (WEIGHT_BITRATE + WEIGHT_SAMPLE_RATE + WEIGHT_BANDWIDTH + \
                               WEIGHT_CREST_FACTOR + WEIGHT_CLIPPING + WEIGHT_NOISE_FLOOR + \
                               WEIGHT_COMPRESSION + WEIGHT_CUTOFF)

/* ─── Seuils de notation ──────────────────────────────────────────── */
#define GRADE_EXCELLENT       90.0f
#define GRADE_GOOD            75.0f
#define GRADE_MEDIUM          55.0f
#define GRADE_POOR            35.0f

/* ─── Taille max buffer audio (limite mémoire) ─────────────────────── */
#define MAX_AUDIO_SAMPLES     (96000 * 3600)  /* 1h à 96kHz */
#define MAX_FILES             2048
#define MAX_PATH_LEN          260
#define MAX_NAME_LEN          512

/* ─── FFT ──────────────────────────────────────────────────────────── */
#define FFT_BLOCK_SIZE        (256 * 1024)
#define FFT_NFFT              8192
#define FFT_N_FREQS           (FFT_NFFT / 2 + 1)
#define SPECTRO_NFFT          4096  /* 4096 : 4 bins/ligne avec 512 lignes (2048 → banding horizontal, voir brief §11) */

/* ─── Structures ───────────────────────────────────────────────────── */

/* Un seuil de score : (valeur, score) */
typedef struct {
    float value;
    float score;
} ScoreThreshold;

/* Résultat d'une métrique individuelle */
typedef struct {
    float   value;
    float   score;
    char    unit[16];
    /* Champs additionnels selon la métrique */
    union {
        struct { const char *cbr_vbr; } bitrate;
        struct { int clips_count; float max_dBFS; } clipping;
        struct { int theoretical_kbps; } compression;
        struct { float percentage; bool problem; char severity[16]; } dc_offset;
        struct { float correlation; bool problem; char severity[16]; } phase;
        struct { float max_inst; bool problem; char severity[16]; } loudness;
    };
} MetricResult;

/* Résultat complet d'un fichier */
typedef struct {
    char    file[MAX_PATH_LEN];
    char    name[MAX_NAME_LEN];
    char    error[MAX_NAME_LEN];

    /* Métriques (8) */
    MetricResult m_bitrate;
    MetricResult m_sample_rate;
    MetricResult m_cutoff;
    MetricResult m_bandwidth;
    MetricResult m_crest_factor;
    MetricResult m_clipping;
    MetricResult m_noise_floor;
    MetricResult m_compression;

    /* Détections problèmes (3) */
    MetricResult p_dc_offset;
    MetricResult p_phase;
    MetricResult p_loudness;

    /* Score global */
    float   global_score;
    char    global_grade[32];

    /* Infos techniques */
    int     sample_rate;
    int     channels;
    int     bit_depth;
    float   duration;
    bool    is_lossy;
    char    extension[16];

    /* Spectrogramme */
    char    spectrogram_path[MAX_PATH_LEN];
    /* Buffer spectrogramme en mémoire (pour GUI temps réel) */
    uint8_t *spec_buffer;   /* intensité grise, width*height (1 octet/px) — owner dans all_results */
    int     spec_width;
    int     spec_height;
    float   spec_duration;  /* durée affichée (s) — pour l'axe temps */
    /* Index dans all_results (pour les résultats filtrés, permet d'accéder au spec_buffer) */
    int     all_idx;

} AnalysisResult;

/* ─── Callbacks ────────────────────────────────────────────────────── */
typedef void (*ProgressCallback)(int percentage, const char *message, void *user_data);

/* ─── Fonctions utilitaires (utils.h) ──────────────────────────────── */
char  *strilower(char *dst, const char *src, size_t dst_size);
bool   is_lossy_extension(const char *ext);
void   truncate_path(char *buf, size_t size, const char *path);

/* ─── Logging (console + fichier aqp_debug.log) ───────────────────── */
void   log_msg(const char *fmt, ...);

/* ─── Fonctions scoring (scoring.h) ────────────────────────────────── */
const char *grade_label(float score);
float interpolate_score(float value, const ScoreThreshold *thresholds, int count, bool inverse);

/* ─── Fonctions DSP ────────────────────────────────────────────────── */
MetricResult metric_bitrate(const char *filepath, int bitrate_kbps, bool is_lossy, bool vbr,
                            int sr, int channels, int bits_per_sample, float duration);
MetricResult metric_sample_rate(int sr);
MetricResult metric_cutoff_frequency(const float *audio, int num_samples, int sr);
MetricResult metric_bandwidth(float cutoff_freq, int sr);
MetricResult metric_crest_factor(const float *audio, int num_samples);
MetricResult metric_clipping(const float *audio, int num_samples);
MetricResult metric_noise_floor(const float *audio, int num_samples, int sr, bool is_lossy);
MetricResult metric_compression(int effective_bitrate, int sr, int channels, int bit_depth, bool is_lossy);

MetricResult detect_dc_offset(const float *audio, int num_samples);
MetricResult detect_phase_inversion(const float *left, const float *right, int num_samples);
MetricResult detect_loudness(const float *audio, int num_samples, int sr);

/* ─── Filtres Butterworth ──────────────────────────────────────────── */
void butterworth_design_hp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5]);
void butterworth_design_lp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5]);
void butterworth_filtfilt(const float *input, int n,
                          const float *b, const float *a,
                          float *output);

/* ─── Décodage audio ───────────────────────────────────────────────── */
typedef struct {
    float    *mono;         /* Mono float32, alloué */
    float    *stereo[2];    /* Stéréo float32, alloué (NULL si mono source) */
    int      num_samples;
    int      sr;
    int      bit_depth;
    int      channels;
    int      bitrate_kbps;
    bool     is_lossy;
    bool     vbr;
    char     extension[16];
    char     error[512];
} AudioData;

AudioData audio_decode(const char *filepath);
void      audio_free(AudioData *ad);

/* ─── Analyse complète ─────────────────────────────────────────────── */
AnalysisResult analyze_file(const char *filepath, bool generate_spec);
void           free_analysis_result(AnalysisResult *r);

/* ─── Collecte fichiers ────────────────────────────────────────────── */
int collect_files(const char *path, char results[MAX_FILES][MAX_PATH_LEN]);

/* ─── Export ───────────────────────────────────────────────────────── */
bool export_csv(const AnalysisResult *results, int count, const char *output_path);
bool export_json(const AnalysisResult *results, int count, const char *output_path);

/* ─── Spectrogramme ────────────────────────────────────────────────── */
bool generate_spectrogram_buffer(const float *audio, int num_samples, int sr,
                                 uint8_t **out_buffer, int *out_width, int *out_height,
                                 float *out_duration);
bool save_spectrogram_png(const uint8_t *buffer, int width, int height, const char *path);

/* ─── Parallélisme ─────────────────────────────────────────────────── */
void analyze_batch(const char *paths[MAX_FILES], int num_files, bool parallel,
                   int num_workers, bool generate_spec,
                   AnalysisResult **out_results, int *out_count,
                   ProgressCallback progress_cb, void *user_data);

#endif /* AUDIO_QUALITY_H */
