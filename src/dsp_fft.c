/*
 * dsp_fft.c — FFT + calcul de cutoff
 * VirtualAlloc partout (bypass heap CRT corrompu par FFmpeg)
 */

#include "dsp_fft.h"
#include "kiss_fft.h"
#include "scoring.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <windows.h>

#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ─── Hanning window (Taylor, pas de cosf) ────────────────────────── */
void hanning_window(float *win, int n)
{
    if (!win || n <= 0) return;
    for (int i = 0; i < n; i++) {
        float x = (float)i / (float)(n - 1);
        win[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * x));
    }
}

/* ─── compute_cutoff_inline ────────────────────────────────────────── */
bool compute_cutoff_inline(const float *audio, int num_samples, int sr,
                           float *out_cutoff, float *out_score)
{
    if (!audio || num_samples <= 0 || sr <= 0) return false;

    int n_fft = FFT_NFFT;
    int n_freqs = n_fft / 2 + 1;
    int nyquist_freq = sr / 2;

    /* Configuration FFT */
    kiss_fft_cfg fft_cfg = kiss_fft_alloc(n_fft, 0, NULL, NULL);
    if (!fft_cfg) return false;

    /* Allocation buffers (VirtualAlloc : bypass heap CRT corrompu par FFmpeg) */
    float *win = (float *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(float),
                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    float *fft_input = (float *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(float),
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    kiss_fft_cpx *freq_data = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)n_fft * sizeof(kiss_fft_cpx),
                                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    float *total_power = (float *)VirtualAlloc(NULL, (SIZE_T)n_freqs * sizeof(float),
                                               MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (fft_input) memset(fft_input, 0, (SIZE_T)n_fft * sizeof(float));
    if (freq_data) memset(freq_data, 0, (SIZE_T)n_fft * sizeof(kiss_fft_cpx));
    if (total_power) memset(total_power, 0, (SIZE_T)n_freqs * sizeof(float));

    if (!win || !fft_input || !freq_data || !total_power) {
        if (win) VirtualFree(win, 0, MEM_RELEASE);
        if (fft_input) VirtualFree(fft_input, 0, MEM_RELEASE);
        if (freq_data) VirtualFree(freq_data, 0, MEM_RELEASE);
        if (total_power) VirtualFree(total_power, 0, MEM_RELEASE);
        kiss_fft_free(fft_cfg);
        return false;
    }

    /* Fenetre de Hanning */
    hanning_window(win, n_fft);

    /* Echantillonner max 64 segments */
    int max_segments = 64;
    int seg_count = 0;
    int threshold = n_fft * max_segments;

    if (num_samples >= threshold) {
        int step = num_samples / (max_segments + 1);
        for (int seg = 1; seg <= max_segments; seg++) {
            int offset = seg * step;
            if (offset + n_fft > num_samples) break;
            for (int i = 0; i < n_fft; i++) {
                float val = audio[offset + i] * win[i];
                if (val != val || val > 1e10f || val < -1e10f) val = 0.0f;
                fft_input[i] = val;
            }
            kiss_fft_real(fft_cfg, fft_input, freq_data);
            for (int i = 0; i < n_freqs; i++) {
                float p = freq_data[i].r * freq_data[i].r + freq_data[i].i * freq_data[i].i;
                total_power[i] += p;
            }
            seg_count++;
        }
    } else if (num_samples >= n_fft) {
        for (int offset = 0; offset + n_fft <= num_samples; offset += n_fft) {
            for (int i = 0; i < n_fft; i++) {
                float val = audio[offset + i] * win[i];
                if (val != val || val > 1e10f || val < -1e10f) val = 0.0f;
                fft_input[i] = val;
            }
            kiss_fft_real(fft_cfg, fft_input, freq_data);
            for (int i = 0; i < n_freqs; i++) {
                float p = freq_data[i].r * freq_data[i].r + freq_data[i].i * freq_data[i].i;
                total_power[i] += p;
            }
            seg_count++;
        }
    }

    /* Nettoyage buffers FFT */
    VirtualFree(win, 0, MEM_RELEASE);
    VirtualFree(fft_input, 0, MEM_RELEASE);
    VirtualFree(freq_data, 0, MEM_RELEASE);
    kiss_fft_free(fft_cfg);

    if (seg_count == 0) {
        VirtualFree(total_power, 0, MEM_RELEASE);
        return false;
    }

    /* Moyennage */
    for (int i = 0; i < n_freqs; i++)
        total_power[i] /= (float)seg_count;

    /* Lissage */
    int kernel_size = 11;
    if (kernel_size > n_freqs / 4) kernel_size = n_freqs / 4;
    if (kernel_size % 2 == 0) kernel_size--;
    if (kernel_size < 3) kernel_size = 3;

    float *smoothed = (float *)VirtualAlloc(NULL, (SIZE_T)n_freqs * sizeof(float),
                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!smoothed) {
        VirtualFree(total_power, 0, MEM_RELEASE);
        return false;
    }
    int pad = kernel_size / 2;
    for (int i = 0; i < n_freqs; i++) {
        float sum = 0.0f;
        for (int k = 0; k < kernel_size; k++) {
            int idx = i - pad + k;
            if (idx < 0) idx = 0;
            if (idx >= n_freqs) idx = n_freqs - 1;
            sum += total_power[idx];
        }
        smoothed[i] = sum / (float)kernel_size;
    }
    memcpy(total_power, smoothed, n_freqs * sizeof(float));
    VirtualFree(smoothed, 0, MEM_RELEASE);

    /* Trouver puissance max (hors DC) */
    float max_power = 0.0f;
    for (int i = 3; i < n_freqs; i++)
        if (total_power[i] > max_power) max_power = total_power[i];

    if (max_power <= 0.0f) {
        VirtualFree(total_power, 0, MEM_RELEASE);
        return false;
    }

    /* Puissance en dB */
    for (int i = 0; i < n_freqs; i++) {
        float p = total_power[i];
        if (p < 1e-30f) p = 1e-30f;
        total_power[i] = 10.0f * log10f(p / max_power);
    }

    /* Recherche de la frequence de coupure */
    float cutoff_freq = (float)nyquist_freq;
    float cutoff_db = CUTOFF_DB_THRESHOLD;
    int threshold_bins = 5;
    int consecutive_below = 0;

    for (int i = n_freqs - 2; i >= 3; i--) {
        if (total_power[i] < cutoff_db) {
            consecutive_below++;
            if (consecutive_below >= threshold_bins) {
                int idx = i - threshold_bins / 2;
                if (idx < 0) idx = 0;
                cutoff_freq = (float)idx * sr / (float)n_fft;
                break;
            }
        } else {
            consecutive_below = 0;
        }
    }

    VirtualFree(total_power, 0, MEM_RELEASE);

    if (out_cutoff) *out_cutoff = cutoff_freq;
    if (out_score) *out_score = score_cutoff((cutoff_freq / (float)nyquist_freq) * 100.0f);
    return true;
}

/*
 * metric_cutoff_frequency — implémentation réelle via compute_cutoff_inline.
 * Calcule la fréquence de coupure (-25 dB) et le score associé.
 */
MetricResult metric_cutoff_frequency(const float *audio, int num_samples, int sr)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "Hz");

    float cutoff_val = 0.0f;
    float cutoff_score = 0.0f;

    if (compute_cutoff_inline(audio, num_samples, sr, &cutoff_val, &cutoff_score)) {
        res.value = (float)((int)(cutoff_val * 10)) / 10.0f;
        res.score = cutoff_score;
    } else {
        res.value = 0.0f;
        res.score = 0.0f;
    }
    return res;
}