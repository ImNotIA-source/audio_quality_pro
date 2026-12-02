/*
 * spectrogram.c — Génération de spectrogramme
 * FFT + colormap viridis → buffer RGB, export PNG via stb
 */

#include "spectrogram.h"
#include "kiss_fft.h"
#include "stb_image_write.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/* Plancher dynamique (dB sous le pic global) — partagé entre la génération
   et la LUT ci-dessous (doit correspondre à SPEC_FLOOR_DB dans gui_spectrogram.c).
   72 dB ≈ dynamique réelle du contenu (mesure brief §12 : p1..p99 ≈ 45 dB) ;
   Spek clippe lui le haut de sa fenêtre 100 dB. La référence est le P99.9
   robuste (et non le pic absolu, qui peut être un spike), cf. brief §12. */
#define SPEC_FLOOR_DB  72.0f

/* ─── Multi-thread : max threads pour le spectrogramme ────────────── */
#define MAX_THREADS 8

/* Paramètres partagés pour le thread worker FFT */
typedef struct {
    int f_start, f_end;
    const float *audio;
    const float *win;
    int n_fft, hop, base, end, img_height, n_freqs, step;
    float freq_step;
    float *power;
} SpecThreadParams;

/* Worker thread : traite une plage de frames avec buffers pré-alloués */
static DWORD WINAPI spec_fft_worker(LPVOID lpParam)
{
    SpecThreadParams *p = (SpecThreadParams *)lpParam;

    /* Buffers locaux pré-alloués (1 seule allocation par thread) */
    float *windowed = (float *)VirtualAlloc(NULL, (SIZE_T)p->n_fft * sizeof(float),
                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    kiss_fft_cpx *freq_data = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)p->n_fft * sizeof(kiss_fft_cpx),
                                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    kiss_fft_cfg fft_cfg = kiss_fft_alloc(p->n_fft, 0, NULL, NULL);

    if (!windowed || !freq_data || !fft_cfg) {
        if (windowed) VirtualFree(windowed, 0, MEM_RELEASE);
        if (freq_data) VirtualFree(freq_data, 0, MEM_RELEASE);
        if (fft_cfg) kiss_fft_free(fft_cfg);
        return 1;
    }

    for (int o = p->f_start; o < p->f_end; o++) {
        int f = o * p->step;
        int pos = p->base + f * p->hop;
        if (pos < p->base) pos = p->base;
        if (pos + p->n_fft > p->end) pos = p->end - p->n_fft;

        /* Fenêtre */
        for (int i = 0; i < p->n_fft; i++)
            windowed[i] = (pos + i < p->end) ? p->audio[pos + i] * p->win[i] : 0.0f;

        /* FFT */
        memset(freq_data, 0, (SIZE_T)p->n_fft * sizeof(kiss_fft_cpx));
        kiss_fft_real(fft_cfg, windowed, freq_data);

        /* Puissance par ligne */
        for (int h = 0; h < p->img_height; h++) {
            int lo = (int)(h * p->freq_step);
            int hi = (int)((h + 1) * p->freq_step);
            if (lo < 0) lo = 0;
            if (hi > p->n_freqs) hi = p->n_freqs;
            if (hi <= lo) { lo = 0; hi = 1; }
            float ps = 0.0f;
            for (int b = lo; b < hi; b++)
                ps += freq_data[b].r * freq_data[b].r
                    + freq_data[b].i * freq_data[b].i;
            p->power[o * p->img_height + h] = ps / (float)(hi - lo);
        }
    }

    /* Cleanup thread-local */
    VirtualFree(windowed, 0, MEM_RELEASE);
    VirtualFree(freq_data, 0, MEM_RELEASE);
    kiss_fft_free(fft_cfg);
    return 0;
}

void log_msg(const char *fmt, ...);  /* déclaré dans audio_quality.h */

/* ─── LUT « dB sous le pic → intensité » ─────────────────────────────
   La courbe dB est calculée UNE SEULE FOIS, dans un contexte sûr
   (thread principal/UI, avant tout passage FFmpeg), via spectro_lut_init().
   C'est une OPTIMISATION (pas de log10f par pixel) et une mesure défensive :
   le brief (§6.2/§9.2) documente que certaines fonctions CRT (cosf, malloc…)
   sont fragiles dans le thread d'analyse après audio_decode() — éviter les
   appels math UCRT dans la boucle chaude est prudent.

   NB : le crash ACCESS_VIOLATION observé ici n'était PAS dû à log10f, mais à
   une erreur de précédence « *out_buffer[i] » == « *(out_buffer[i]) » (voir
   le commentaire du store dans la boucle de normalisation, corrigé par « (*out_buffer)[i] »).
   La boucle de normalisation ne fait alors que :
       x = p / global_max            (division float = instruction hardware)
       idx = (exposant binaire, mantisse de x)  (arithmétique d'entiers pure)
       intensité = LUT[idx]          (simple lecture mémoire)
   → AUCUN appel de fonction UCRT dans le thread d'analyse.

   IMPORTANT — indexation LOGARITHMIQUE (correction 13/11/2026) :
   L'ancienne version utilisait idx = x*255 (x = puissance linéaire) : 256 pas
   linéaires ne couvrent que ~24 dB, donc TOUT ce qui était sous ~-27 dB
   s'effondrait à idx=0 (noir), QUEL QUE SOIT SPEC_FLOOR_DB (plancher effectif
   ≈ -27 dB, spectrogramme réduit à des points — stats headless : non-zero 3.5 %).
   La LUT est désormais indexée par (exposant binaire × pas de mantisse) :
   32 exposants × 8 pas ≈ 96 dB couverts avec ~1,9 dB/pas, et l'indexation se
   fait par décalage/bits du float (aucun appel math UCRT). */
#define SPEC_LUT_EXP_STEPS  32  /* niveaux d'exposant binaire (1 exposant = 3,01 dB) */
#define SPEC_LUT_MAN_BITS   3   /* 8 pas de mantisse par exposant (≈ 1,9 dB/pas)  */
#define SPEC_LUT_SIZE (SPEC_LUT_EXP_STEPS * (1 << SPEC_LUT_MAN_BITS))  /* 256 */
static uint8_t g_db_lut[SPEC_LUT_SIZE];
static volatile int g_db_lut_ready = 0;

/* À appeler dans un contexte sûr (thread principal avant FFmpeg, ou thread UI).
   Idempotent : l'appel répété reconstruit simplement la table. */
void spectro_lut_init(void)
{
    for (int ep = 0; ep < SPEC_LUT_EXP_STEPS; ep++) {
        for (int m = 0; m < (1 << SPEC_LUT_MAN_BITS); m++) {
            /* x = (1 + m/8) * 2^-ep : valeur flottante correspondant à cet index */
            float x = (1.0f + (float)m / (float)(1 << SPEC_LUT_MAN_BITS)) * ldexpf(1.0f, -ep);
            float db = 10.0f * log10f(x);                         /* sûr ici : avant FFmpeg */
            float norm = (db + SPEC_FLOOR_DB) / SPEC_FLOOR_DB;    /* 0..1 */
            if (norm < 0.0f) norm = 0.0f;
            if (norm > 1.0f) norm = 1.0f;
            g_db_lut[(ep << SPEC_LUT_MAN_BITS) | m] = (uint8_t)(norm * 255.0f + 0.5f);
        }
    }
    g_db_lut_ready = 1;
}

/* ─── Colormap Viridis (tableau 256 entrées RGB) ──────────────────── */
static const uint8_t viridis[512][3] = {
    {68,1,84},{70,2,86},{72,3,89},{74,4,92},{75,5,94},{76,6,96},{78,7,98},
    {79,7,100},{80,8,102},{81,9,104},{82,9,106},{83,10,107},{84,10,109},
    {85,11,110},{85,11,112},{86,12,113},{86,12,115},{87,12,116},{87,13,118},
    {88,13,119},{88,13,120},{88,14,122},{89,14,123},{89,14,124},{89,15,126},
    {89,15,127},{90,15,128},{90,15,130},{90,16,131},{90,16,132},{91,16,134},
    {91,16,135},{91,17,136},{91,17,137},{91,17,139},{92,17,140},{92,17,141},
    {92,18,142},{92,18,143},{92,18,145},{92,18,146},{92,18,147},{92,19,148},
    {92,19,149},{92,19,151},{92,19,152},{92,19,153},{92,20,154},{92,20,155},
    {92,20,157},{92,20,158},{92,20,159},{92,20,160},{92,21,161},{92,21,162},
    {92,21,164},{92,21,165},{92,21,166},{92,21,167},{91,21,168},{91,22,169},
    {91,22,170},{91,22,171},{91,22,172},{91,22,173},{90,22,175},{90,22,176},
    {90,23,177},{90,23,178},{89,23,179},{89,23,180},{89,23,181},{89,23,182},
    {88,24,183},{88,24,184},{88,24,185},{88,24,186},{87,24,187},{87,24,188},
    {87,25,189},{86,25,190},{86,25,191},{86,25,192},{85,25,193},{85,26,194},
    {85,26,195},{84,26,196},{84,26,197},{83,26,197},{83,27,198},{83,27,199},
    {82,27,200},{82,27,201},{81,27,202},{81,28,202},{81,28,203},{80,28,204},
    {80,28,205},{79,29,205},{79,29,206},{78,29,207},{78,29,207},{78,30,208},
    {77,30,209},{77,30,209},{76,30,210},{76,31,211},{75,31,211},{75,31,212},
    {74,31,212},{74,32,213},{73,32,213},{73,32,214},{73,33,214},{72,33,215},
    {72,33,215},{71,33,216},{71,34,216},{71,34,217},{70,34,217},{70,34,217},
    {69,35,218},{69,35,218},{69,35,219},{68,36,219},{68,36,219},{67,36,220},
    {67,36,220},{67,37,220},{66,37,221},{66,37,221},{66,38,221},{65,38,222},
    {65,38,222},{65,39,222},{64,39,222},{64,39,223},{64,40,223},{63,40,223},
    {63,40,223},{63,41,223},{62,41,224},{62,41,224},{62,42,224},{61,42,224},
    {61,42,224},{61,43,224},{61,43,225},{60,43,225},{60,44,225},{60,44,225},
    {59,44,225},{59,45,225},{59,45,225},{59,45,225},{58,46,226},{58,46,226},
    {58,47,226},{57,47,226},{57,47,226},{57,48,226},{57,48,226},{56,49,226},
    {56,49,226},{56,49,226},{56,50,226},{55,50,226},{55,51,226},{55,51,226},
    {55,51,226},{54,52,226},{54,52,226},{54,53,226},{54,53,226},{53,53,226},
    {53,54,226},{53,54,226},{53,55,226},{52,55,226},{52,56,226},{52,56,225},
    {52,56,225},{52,57,225},{51,57,225},{51,58,225},{51,58,225},{51,59,225},
    {50,59,224},{50,60,224},{50,60,224},{50,61,224},{50,61,224},{49,62,223},
    {49,62,223},{49,63,223},{49,63,223},{48,64,222},{48,64,222},{48,65,222},
    {48,65,221},{48,66,221},{47,66,221},{47,67,220},{47,67,220},{47,68,220},
    {46,68,219},{46,69,219},{46,69,218},{46,70,218},{46,70,217},{45,71,217},
    {45,71,216},{45,72,216},{45,72,215},{45,73,215},{44,73,214},{44,74,213},
    {44,74,213},{44,75,212},{44,75,211},{43,76,210},{43,76,209},{43,77,208},
    {43,77,207},{43,78,206},{43,78,205},{42,79,204},{42,79,203},{42,80,202},
    {42,80,200},{42,81,199},{42,81,198},{42,82,196},{42,82,195},{41,83,193},
    {41,83,192},{41,84,190},{41,84,189},{41,85,187},{41,85,185},{41,86,183},
    {41,86,181},{41,87,179},{41,87,177},{41,88,175},{41,88,173},{41,89,171},
    {41,89,168},{41,90,166},{41,90,164},{41,91,161},{41,91,159},{41,92,156},
    {42,92,154},{42,93,151},{42,93,148},{42,94,146},{43,94,143},{43,95,140},
    {43,95,137},{44,96,134},{44,96,131},{44,97,128},{45,97,125},{45,98,122},
    {46,98,119},{46,99,116},{47,99,113},{47,100,110},{48,100,107},{49,101,104},
    {49,101,100},{50,102,97},{51,102,94},{52,103,90},{53,103,87},{54,104,83},
    {55,104,80},{56,105,76},{58,105,73},{59,106,69},{60,106,66},{62,107,62},
    {63,107,58},{65,108,55},{67,108,51},{69,109,48},{70,109,44},{72,110,41},
    {74,110,37},{76,111,34},{78,111,31},{80,112,28},{83,112,25},{85,113,22},
    {87,113,20},{90,114,17},{92,114,15},{95,115,13},{97,115,11},{100,116,9},
    {102,116,8},{105,117,6},{107,117,5},{110,118,4},{112,118,3},{115,119,3},
    {117,119,2},{120,120,2},{122,120,2},{125,121,2},{127,121,2},{129,122,2},
    {132,122,3},{134,123,3},{137,123,4},{139,124,5},{141,124,6},{144,125,8},
    {146,125,9},{148,126,11},{151,126,13},{153,127,15},{155,127,17},{158,128,20},
    {160,128,22},{162,129,25},{164,129,27},{167,130,30},{169,130,33},{171,131,36},
    {173,131,39},{175,132,42},{178,132,45},{180,133,49},{182,133,52},{184,134,55},
    {186,134,59},{188,135,62},{190,135,66},{192,136,69},{194,136,73},{196,137,76},
    {198,137,80},{200,138,84},{202,138,87},{203,139,91},{205,139,95},{207,140,99},
    {208,140,103},{210,141,106},{211,141,110},{213,142,114},{214,142,118},{216,143,122},
    {217,143,125},{218,144,129},{220,144,133},{221,145,137},{222,145,141},{223,146,144},
    {224,146,148},{225,147,152},{226,147,156},{227,148,159},{228,148,163},{229,149,166},
    {230,149,170},{230,150,174},{231,150,177},{232,151,181},{233,151,184},{233,152,188},
    {234,152,191},{235,153,195},{235,153,198},{236,154,201},{236,154,204},{237,155,207},
    {237,155,210},{238,156,213},{238,156,216},{238,157,219},{239,157,222},{239,158,224},
    {239,158,227},{240,159,229},{240,159,232},{240,160,234},{241,160,236},{241,161,238},
    {241,161,240},{241,162,242},{242,162,244},{242,163,246},{242,163,247},{242,164,249},
    {242,164,250},{242,165,251},{242,165,252},{242,166,253},{242,166,254},{242,167,255},
};

/* ─── Hanning window ──────────────────────────────────────────────── */
static void hanning_window(float *win, int n)
{
    for (int i = 0; i < n; i++) {
        win[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / (n - 1)));
    }
}

/* ─── Génération buffer spectrogramme ─────────────────────────────── */
/*
 * Normalisation GLOBALE : chaque pixel est exprimé en dB sous le pic global
 * (max de puissance sur toutes les frames), puis borné à un plancher (-96 dB).
 * Cela préserve les niveaux relatifs et donne un vrai contraste (le mode
 * "normalisé par frame" aplattait tout et rendait le spectrogramme illisible).
 */
bool generate_spectrogram_buffer(const float *audio, int num_samples, int sr,
                                 uint8_t **out_buffer, int *out_width, int *out_height,
                                 float *out_duration)
{
    if (!audio || num_samples <= 0 || sr <= 0 || !out_buffer)
        return false;
    if (out_duration) *out_duration = 0.0f;

    /* Dimensions */
    int img_height = 512;              /* Résolution fréquence */
    int max_width  = 4096;            /* Résolution temps (max) — ≈ 23 ms/colonne sur 60 s, proche de Spek */
    int n_fft      = SPECTRO_NFFT;    /* 4096 → ≈ 4 bins/ligne avec 512 lignes */
    int hop        = n_fft / 4;       /* 75% overlap */
    int n_freqs    = n_fft / 2 + 1;
    /* FLOOR_DB : macro SPEC_FLOOR_DB (72 dB) définie en haut de fichier */

    /* Pas de limite temporelle : on traite tout le fichier.
       max_width contrôle uniquement la résolution (sous-échantillonnage) */
    int start_offset = 0;
    int total = num_samples;

    if (total < n_fft) return false;

    /* Nombre total de frames → sous-échantillonnage temporel propre. */
    int num_frames = (total - n_fft) / hop + 1;
    if (num_frames < 1) num_frames = 1;

    int step = 1;
    int out_frames = num_frames;
    if (num_frames > max_width) {
        step = (num_frames + max_width - 1) / max_width;  /* ceil → out_frames ≤ max_width */
        out_frames = num_frames / step;
        if (out_frames < 1) out_frames = 1;
    }

    /* Durée affichée (s) : position temporelle de la dernière frame */
    float duration_shown = (float)(out_frames - 1) * (float)step * (float)hop / (float)sr;
    if (duration_shown <= 0.0f) duration_shown = (float)total / (float)sr;
    if (out_duration) *out_duration = duration_shown;

    /* FFT config */
    kiss_fft_cfg fft_cfg = kiss_fft_alloc(n_fft, 0, NULL, NULL);
    if (!fft_cfg) return false;

    float *win = (float *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(float),
                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!win) { kiss_fft_free(fft_cfg); return false; }
    hanning_window(win, n_fft);

    /* Puissance linéaire par pixel (out_frames × img_height) — VirtualAlloc (bypass heap CRT) */
    float *power = (float *)VirtualAlloc(NULL, (SIZE_T)out_frames * img_height * sizeof(float),
                                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!power) { VirtualFree(win, 0, MEM_RELEASE); kiss_fft_free(fft_cfg); return false; }
    memset(power, 0, (SIZE_T)out_frames * img_height * sizeof(float));

    log_msg("    [spec] init OK out_frames=%d step=%d base=%d end=%d\n",
            out_frames, step, start_offset, start_offset + total);

    /* DEBUG (brief §12) : AUTO-TEST FFT + fenêtre, sans aucune fonction trigo.
       C : signal constant 1.0        → tout l'énergie doit être au bin 0 (DC)
       A : signal = win[]             → tout au bin 0 (DC)
       B : signal = win[] * (-1)^i    → tout au bin n/2 (Nyquist)
       Si les ratios sont faibles → FFT ou fenêtre corrompue. */
    {
        float *t = (float *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(float), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        kiss_fft_cpx *tf = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(kiss_fft_cpx), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (t && tf) {
            double p0 = 0, pnyq = 0, ptot = 0, p0A = 0, ptotA = 0;
            for (int i = 0; i < n_fft; i++) t[i] = 1.0f;                     /* C */
            memset(tf, 0, (SIZE_T)n_fft * sizeof(kiss_fft_cpx));
            kiss_fft_real(fft_cfg, t, tf);
            for (int b = 0; b <= n_fft/2; b++) { double p = (double)tf[b].r*tf[b].r + (double)tf[b].i*tf[b].i; ptot += p; }
            p0 = (double)tf[0].r*tf[0].r + (double)tf[0].i*tf[0].i;
            for (int i = 0; i < n_fft; i++) t[i] = win[i];                  /* A */
            memset(tf, 0, (SIZE_T)n_fft * sizeof(kiss_fft_cpx));
            kiss_fft_real(fft_cfg, t, tf);
            for (int b = 0; b <= n_fft/2; b++) { double p = (double)tf[b].r*tf[b].r + (double)tf[b].i*tf[b].i; ptotA += p; }
            p0A = (double)tf[0].r*tf[0].r + (double)tf[0].i*tf[0].i;
            for (int i = 0; i < n_fft; i++) t[i] = (i & 1) ? -win[i] : win[i]; /* B */
            memset(tf, 0, (SIZE_T)n_fft * sizeof(kiss_fft_cpx));
            kiss_fft_real(fft_cfg, t, tf);
            pnyq = (double)tf[n_fft/2].r*tf[n_fft/2].r + (double)tf[n_fft/2].i*tf[n_fft/2].i;
            double ptotB = 0;
            for (int b = 0; b <= n_fft/2; b++) { double p = (double)tf[b].r*tf[b].r + (double)tf[b].i*tf[b].i; ptotB += p; }
            log_msg("    [spec] DEBUG selftest C: P0/total=%.4f  A: P0/total=%.4f  B: PNyq/total=%.4f (attendu ≈ 1.0000 chacun)\n",
                    ptot > 0 ? p0 / ptot : 0.0, ptotA > 0 ? p0A / ptotA : 0.0, ptotB > 0 ? pnyq / ptotB : 0.0);
            log_msg("    [spec] DEBUG win: [0]=%.4f [n/4]=%.4f [n/2]=%.4f [n-1]=%.4f (attendu 0 / ~0.5 / 1 / 0)\n",
                    (double)win[0], (double)win[n_fft/4], (double)win[n_fft/2], (double)win[n_fft-1]);
            VirtualFree(t, 0, MEM_RELEASE);
            VirtualFree(tf, 0, MEM_RELEASE);
        }
    }

    float global_max = 0.0f;
    int base = start_offset;             /* index absolu de départ dans audio[] */
    int end  = start_offset + total;     /* index absolu de fin (exclu) */
    float freq_step = (float)n_freqs / (float)img_height;

    /* ─── Multi-thread : diviser les frames entre N threads ──────────
       Chaque thread a ses propres buffers (windowed, freq_data) et sa
       propre config FFT (kiss_fft_cfg n'est pas thread-safe).
       Pas de VirtualAlloc/Free par frame — pré-allocation unique. */
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int max_threads = (int)si.dwNumberOfProcessors;
    if (max_threads > 8) max_threads = 8;
    if (num_frames < 200) max_threads = 1;  /* pas de thread pour fichiers courts */

    /* NB : on ne traite que `out_frames` frames (1 sur `step`), pas toutes
       les `num_frames`. Le lissage 3×3 qui suit gère l'aliasage temporel. */
    unsigned int t0 = GetTickCount();

    if (max_threads == 1) {
        /* ─── Mono-thread : pré-allocation des buffers ────────────── */
        float *windowed = (float *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(float),
                                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        kiss_fft_cpx *freq_data = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(kiss_fft_cpx),
                                                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!windowed || !freq_data) {
            if (windowed) VirtualFree(windowed, 0, MEM_RELEASE);
            if (freq_data) VirtualFree(freq_data, 0, MEM_RELEASE);
            kiss_fft_free(fft_cfg);
            VirtualFree(win, 0, MEM_RELEASE);
            return false;
        }

        for (int o = 0; o < out_frames; o++) {
            int f = o * step;
            int pos = base + f * hop;
            if (pos < base) pos = base;
            if (pos + n_fft > end) pos = end - n_fft;

            for (int i = 0; i < n_fft; i++)
                windowed[i] = (pos + i < end) ? audio[pos + i] * win[i] : 0.0f;

            memset(freq_data, 0, (SIZE_T)n_fft * sizeof(kiss_fft_cpx));
            kiss_fft_real(fft_cfg, windowed, freq_data);

            for (int h = 0; h < img_height; h++) {
                int lo = (int)(h * freq_step);
                int hi = (int)((h + 1) * freq_step);
                if (lo < 0) lo = 0;
                if (hi > n_freqs) hi = n_freqs;
                if (hi <= lo) { lo = 0; hi = 1; }
                float ps = 0.0f;
                for (int b = lo; b < hi; b++)
                    ps += freq_data[b].r * freq_data[b].r
                        + freq_data[b].i * freq_data[b].i;
                power[o * img_height + h] = ps / (float)(hi - lo);
            }
        }

        VirtualFree(windowed, 0, MEM_RELEASE);
        VirtualFree(freq_data, 0, MEM_RELEASE);
    } else {
        /* ─── Multi-thread : N threads, chacun traite une plage de colonnes ── */
        log_msg("    [spec] multi-thread: %d threads, %d colonnes\n", max_threads, out_frames);

        int cols_per = (out_frames + max_threads - 1) / max_threads;
        HANDLE threads[MAX_THREADS];
        SpecThreadParams params[MAX_THREADS];
        int created = 0;

        for (int t = 0; t < max_threads; t++) {
            int o_start = t * cols_per;
            int o_end = o_start + cols_per;
            if (o_end > out_frames) o_end = out_frames;
            if (o_start >= out_frames) break;

            params[t].f_start = o_start;
            params[t].f_end = o_end;
            params[t].audio = audio;
            params[t].win = win;
            params[t].n_fft = n_fft;
            params[t].hop = hop;
            params[t].base = base;
            params[t].end = end;
            params[t].img_height = img_height;
            params[t].n_freqs = n_freqs;
            params[t].freq_step = freq_step;
            params[t].step = step;
            params[t].power = power;

            threads[t] = CreateThread(NULL, 0, spec_fft_worker, &params[t], 0, NULL);
            if (!threads[t]) break;
            created++;
        }

        for (int t = 0; t < created; t++)
            WaitForSingleObject(threads[t], INFINITE);
        for (int t = 0; t < created; t++)
            CloseHandle(threads[t]);

        log_msg("    [spec] multi-thread terminé (%d threads)\n", created);
    }

    unsigned int elapsed = GetTickCount() - t0;
    log_msg("    [spec] FFT terminé en %u ms (%d threads)\n", elapsed, max_threads);

    /* Lissage 2D léger (noyau gaussien 3×3 = [1 2 1]⊗[1 2 1]/16, arithmétique
       pure) : élimine la trame fine résiduelle — moiré des bins (~10 Hz, 4 bins/
       ligne) et aliasage temporel (frames MP3 26,1 ms vs grille 23,2 ms →
       raies verticales périodiques). Donne le rendu lisse de Spek. */
    {
        int W = out_frames, H = img_height;
        float *tmp = (float *)VirtualAlloc(NULL, (SIZE_T)W * (SIZE_T)H * sizeof(float),
                                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (tmp) {
            for (int h = 0; h < H; h++) {
                for (int o = 0; o < W; o++) {
                    float a = (o > 0) ? power[(o - 1) * H + h] : power[o * H + h];
                    float b = power[o * H + h];
                    float c = (o + 1 < W) ? power[(o + 1) * H + h] : b;
                    tmp[o * H + h] = 0.25f * (a + 2.0f * b + c);
                }
            }
            for (int o = 0; o < W; o++) {
                for (int h = 0; h < H; h++) {
                    float a = (h > 0) ? tmp[o * H + (h - 1)] : tmp[o * H + h];
                    float b = tmp[o * H + h];
                    float c = (h + 1 < H) ? tmp[o * H + (h + 1)] : b;
                    power[o * H + h] = 0.25f * (a + 2.0f * b + c);
                }
            }
            VirtualFree(tmp, 0, MEM_RELEASE);
        }
    }

    /* Pic global (recalculé après lissage) */
    for (int i = 0; i < out_frames * img_height; i++)
        if (power[i] > global_max) global_max = power[i];

    /* DEBUG (brief §12) : profil spectral de power[] (dB sous le pic), 8 lignes
       — arithmétique d'entiers + constante, aucun appel UCRT. */
    {
        static const float dbm[8] = { 0.0f, 0.512f, 1.0f, 1.505f, 2.0f, 2.485f, 2.96f, 3.43f };
        for (int h = 0; h < img_height; h += 64) {
            double s = 0.0;
            for (int o = 0; o < out_frames; o++)
                s += (double)power[o * img_height + h];
            float avg = (float)(s / (double)out_frames);
            if (!(avg > 0.0f)) { log_msg("    [spec] DEBUG ligne %4d : silencieux\n", h); continue; }
            unsigned int fx; memcpy(&fx, &avg, sizeof(fx));
            int ep = 127 - (int)((fx >> 23) & 0xFF);
            if (ep < 0) ep = 0;
            int m = (int)((fx >> 20) & 7);
            float db = 3.0103f * (float)ep + dbm[m];
            log_msg("    [spec] DEBUG ligne %4d : ~%.1f dB sous le pic\n", h, (double)db);
        }
    }

    kiss_fft_free(fft_cfg);
    VirtualFree(win, 0, MEM_RELEASE);

    log_msg("    [spec] frames done global_max=%.3e\n", global_max);

    if (global_max <= 0.0f) { VirtualFree(power, 0, MEM_RELEASE); return false; }

    *out_width = out_frames;
    *out_height = img_height;
    /* Buffer d'intensité grise : 1 octet/pixel (la couleur est appliquée à l'affichage) */
    *out_buffer = (uint8_t *)VirtualAlloc(NULL, (SIZE_T)out_frames * img_height,
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!*out_buffer) { VirtualFree(power, 0, MEM_RELEASE); return false; }

    /* Normalisation GLOBALE (dB sous le pic) + plancher → bon contraste.
       L'intensité est stockée telle quelle ; le gamma + le colormap sont appliqués
       à l'affichage (thread UI).
       IMPORTANT : PAS d'appel de fonction math UCRT ici (log10f, powf, sqrtf…)
       — elles plantent (ACCESS_VIOLATION) dans ce thread après audio_decode() (FFmpeg).
       On utilise la LUT précalculée par spectro_lut_init() (contexte sûr) :
       division float hardware + indexation par bits du float (entiers) + lecture
       de tableau. L'index est LOGARITHMIQUE (exposant/mantisse IEEE-754 de x),
       sinon 256 pas linéaires ne couvriraient que ~24 dB et tout ce qui est sous
       ~-27 dB serait écrasé à 0 (cf. commentaire de spectro_lut_init). */
    int lut_ready = g_db_lut_ready;
    if (!lut_ready)
        log_msg("    [spec] AVIS : LUT dB non initialisée → mode linéaire. Appeler spectro_lut_init() avant FFmpeg.\n");

    /* RÉFÉRENCE ROBUSTE (P99.9, brief §12) : le pic absolu peut être un spike
       (clic/pop/artefact MP3) 30-40 dB au-dessus du contenu — normaliser dessus
       écrase l'image dans les tons moyens (plate, sans contraste). 99.9e
       percentile via histogramme 256 cases sur l'index LUT — O(n+256),
       arithmétique d'entiers pure (aucun appel UCRT). Les spikes (x ≥ 1)
       saturent à 255. */
    unsigned long npix = (unsigned long)out_frames * (unsigned long)img_height;
    unsigned long hist[SPEC_LUT_SIZE];
    memset(hist, 0, sizeof(hist));
    for (unsigned long i = 0; i < npix; i++) {
        float x = power[i] / global_max;
        unsigned int fx = 0;
        if (x > 0.0f && x < 1.0f) memcpy(&fx, &x, sizeof(fx));
        int ep = 127 - (int)((fx >> 23) & 0xFF);
        if (ep < 0) ep = 0;
        if (ep >= SPEC_LUT_EXP_STEPS) ep = SPEC_LUT_EXP_STEPS - 1;
        int m = (int)((fx >> 20) & ((1 << SPEC_LUT_MAN_BITS) - 1));
        hist[(ep << SPEC_LUT_MAN_BITS) | m]++;
    }
    /* P99.9 = borne de la tranche LA PLUS BRILLANTE (0,1 % du haut) : on compte
       depuis l'index 0 (le plus brillant) jusqu'à 0,1 % des pixels. (Attention :
       compter depuis le bas jusqu'à 99,9 % donnerait le P0,1 — référence à -128 dB
       et image 100 % saturée, bug corrigé le 13/11.) */
    /* DEBUG (brief §12) : distribution réelle de power[] en dB sous le pic
       (indépendante de la LUT) — pour distinguer données vs normalisation. */
    {
        unsigned long c_above[4] = { 0, 0, 0, 0 };
        float mn = 0.0f;
        for (unsigned long i = 0; i < npix; i++) {
            float q = power[i] / global_max;
            if (q > 0.0f && (mn == 0.0f || q < mn)) mn = q;
            if (q >= 0.5f)      c_above[0]++;   /* -3 dB  et plus */
            else if (q >= 0.1f) c_above[1]++;   /* -10 dB et plus */
            else if (q >= 0.01f) c_above[2]++;  /* -20 dB et plus */
            else if (q >= 0.001f) c_above[3]++; /* -30 dB et plus */
        }
        log_msg("    [spec] DEBUG power: min=%.3e  ≥-3dB:%lu  ≥-10dB:%lu  ≥-20dB:%lu  ≥-30dB:%lu (npix=%lu)\n",
                (double)mn, c_above[0], c_above[1], c_above[2], c_above[3], npix);
    }
    unsigned long target = npix / 1000UL;
    if (target < 1) target = 1;
    unsigned long cum = 0;
    int ref_idx = SPEC_LUT_SIZE - 1;
    for (int i = 0; i < SPEC_LUT_SIZE; i++) {
        cum += hist[i];
        if (cum >= target) { ref_idx = i; break; }
    }
    /* Référence = flottant correspondant à ref_idx : (1 + m/8) * 2^-ep, bits
       IEEE-754 construits directement (aucun appel UCRT). */
    int ref_ep = ref_idx >> SPEC_LUT_MAN_BITS;
    int ref_m  = ref_idx & ((1 << SPEC_LUT_MAN_BITS) - 1);
    unsigned int ref_bits = ((unsigned int)(127 - ref_ep) << 23) | ((unsigned int)ref_m << 20);
    float ref;
    memcpy(&ref, &ref_bits, sizeof(ref));
    /* Attention : ref est un RATIO sur le pic (espace de l'histogramme) — le
       convertir en valeur ABSOLUE avant de diviser power[] (bug 13/11/2026 :
       diviser la puissance absolue par le ratio saturait tout à 255). */
    if (!(ref > 0.0f)) ref = 1.0f;
    ref *= global_max;
    log_msg("    [spec] ref P99.9 = %.3e (pic absolu = %.3e)\n", (double)ref, (double)global_max);

    for (int o = 0; o < out_frames; o++) {
        for (int h = 0; h < img_height; h++) {
            float x = power[o * img_height + h] / ref;   /* spikes ≥ 1 → saturés à 255 */
            int val;
            if (x <= 0.0f) {
                val = 0;
            } else if (x >= 1.0f) {
                val = 255;
            } else {
                unsigned int fx;
                memcpy(&fx, &x, sizeof(fx));                    /* bits IEEE-754 de x */
                int ep = 127 - (int)((fx >> 23) & 0xFF);       /* -exposant (x ≤ 1 → ep ≥ 0) */
                if (ep < 0) ep = 0;
                if (ep >= SPEC_LUT_EXP_STEPS) ep = SPEC_LUT_EXP_STEPS - 1;
                int m  = (int)((fx >> 20) & ((1 << SPEC_LUT_MAN_BITS) - 1));
                int idx = (ep << SPEC_LUT_MAN_BITS) | m;
                val = lut_ready ? (int)g_db_lut[idx] : (int)(x * 255.0f + 0.5f);
            }
            /* IMPORTANT : parenthèses OBLIGATOIRES — out_buffer est uint8_t**.
               Ecrire « *out_buffer[i] » équivaut à « *(out_buffer[i]) » ([] lie plus
               fort que *), ce qui dereference un pointeur GARBAGE pour i>0 et cause
               un ACCESS_VIOLATION. « (*out_buffer)[i] » indexe le buffer lui-même. */
            (*out_buffer)[h * out_frames + o] = (uint8_t)val;
        }
        if ((o & 0x7F) == 0)
            log_msg("    [spec] norm col %d/%d\n", o, out_frames);
    }
    VirtualFree(power, 0, MEM_RELEASE);

    log_msg("    [spec] normalize done\n");
    return true;
}

/* ─── Couleur du colormap pour une intensité 0..255 (0=sombre, 255=clair) ── */
void spectro_color_at(int idx0to255, uint8_t *out_rgb)
{
    if (idx0to255 < 0) idx0to255 = 0;
    if (idx0to255 > 255) idx0to255 = 255;
    out_rgb[0] = viridis[idx0to255][0];
    out_rgb[1] = viridis[idx0to255][1];
    out_rgb[2] = viridis[idx0to255][2];
}

/* ─── Sauvegarde PNG ──────────────────────────────────────────────── */
bool save_spectrogram_png(const uint8_t *buffer, int width, int height, const char *path)
{
    if (!buffer || !path || width <= 0 || height <= 0)
        return false;

    return stbi_write_png(path, width, height, 3, buffer, width * 3) != 0;
}
