/*
 * dsp_problems.c — Détections de problèmes
 * DC offset, phase inversée, loudness (EBU R128 approx)
 */

#include "dsp_problems.h"
#include "dsp_butterworth.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

/* ─── DC Offset ───────────────────────────────────────────────────── */
MetricResult detect_dc_offset(const float *audio, int num_samples)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));

    if (!audio || num_samples == 0) {
        res.dc_offset.percentage = 0;
        res.dc_offset.problem = false;
        strcpy(res.dc_offset.severity, "none");
        return res;
    }

    float sum = 0.0f;
    float peak = 0.0f;

    for (int i = 0; i < num_samples; i++) {
        sum += audio[i];
        float abs_val = fabsf(audio[i]);
        if (abs_val > peak) peak = abs_val;
    }

    float mean_val = sum / (float)num_samples;

    if (peak < 1e-10f) {
        res.value = 0;
        res.dc_offset.percentage = 0;
        res.dc_offset.problem = false;
        strcpy(res.dc_offset.severity, "none");
        return res;
    }

    float dc_pct = fabsf(mean_val) / peak * 100.0f;
    bool problem = dc_pct > 0.1f;

    const char *severity;
    if (dc_pct > 1.0f)       severity = "high";
    else if (dc_pct > 0.5f) severity = "medium";
    else if (problem)        severity = "low";
    else                    severity = "none";

    res.value = mean_val;
    res.dc_offset.percentage = (float)((int)(dc_pct * 10000)) / 10000.0f;
    res.dc_offset.problem = problem;
    strcpy(res.dc_offset.severity, severity);
    return res;
}

/* ─── Phase Inversion ─────────────────────────────────────────────── */
MetricResult detect_phase_inversion(const float *left, const float *right, int num_samples)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));

    if (!left || !right || num_samples == 0) {
        res.phase.correlation = 0;
        res.phase.problem = false;
        strcpy(res.phase.severity, "none");
        return res;
    }

    /* Corrélation de Pearson */
    float sum_l = 0, sum_r = 0, sum_lr = 0, sum_l2 = 0, sum_r2 = 0;

    for (int i = 0; i < num_samples; i++) {
        sum_l  += left[i];
        sum_r  += right[i];
        sum_lr += left[i] * right[i];
        sum_l2 += left[i] * left[i];
        sum_r2 += right[i] * right[i];
    }

    float n = (float)num_samples;
    float denom_l = sum_l2 - (sum_l * sum_l) / n;
    float denom_r = sum_r2 - (sum_r * sum_r) / n;

    if (denom_l < 1e-20f || denom_r < 1e-20f) {
        res.phase.correlation = 0;
        res.phase.problem = false;
        strcpy(res.phase.severity, "none");
        return res;
    }

    float correlation = (sum_lr - (sum_l * sum_r) / n) / sqrtf(denom_l * denom_r);
    bool problem = correlation < -0.5f;

    const char *severity;
    if (correlation < -0.8f) severity = "high";
    else if (correlation < -0.5f) severity = "medium";
    else                         severity = "none";

    res.phase.correlation = (float)((int)(correlation * 10000)) / 10000.0f;
    res.phase.problem = problem;
    strcpy(res.phase.severity, severity);
    return res;
}

/* ─── Loudness (EBU R128 approximation) ──────────────────────────── */
MetricResult detect_loudness(const float *audio, int num_samples, int sr)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "LUFS (est.)");

    if (!audio || num_samples == 0 || sr <= 0) {
        res.value = -70.0f;
        res.loudness.problem = false;
        strcpy(res.loudness.severity, "none");
        return res;
    }

    int window_samples = (int)(0.4f * sr);
    int hop = window_samples / 4;
    if (hop < 1) hop = 1;

    /* Allouer buffer filtre (VirtualAlloc : bypass heap CRT corrompu par FFmpeg) */
    float *filtered = (float *)VirtualAlloc(NULL, (SIZE_T)window_samples * sizeof(float),
                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    float *instant_loudness = (float *)VirtualAlloc(NULL, (SIZE_T)(num_samples / hop + 1) * sizeof(float),
                                                     MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int loudness_count = 0;

    if (!filtered || !instant_loudness) {
        if (filtered) VirtualFree(filtered, 0, MEM_RELEASE);
        if (instant_loudness) VirtualFree(instant_loudness, 0, MEM_RELEASE);
        res.value = -70.0f;
        res.loudness.problem = false;
        strcpy(res.loudness.severity, "none");
        return res;
    }

    /* Coefficients Butterworth HP 50Hz et LP 15kHz */
    float b_hp[5], a_hp[5];
    float b_lp[5], a_lp[5];
    butterworth_design_hp4(50.0f / ((float)sr / 2.0f), b_hp, a_hp);
    butterworth_design_lp4(fminf(15000.0f, (float)sr / 2.0f * 0.95f) / ((float)sr / 2.0f), b_lp, a_lp);

    float max_loudness = -1000.0f;

    for (int start = 0; start <= num_samples - window_samples; start += hop) {
        /* Copier la fenêtre (VirtualAlloc) */
        float *window = (float *)VirtualAlloc(NULL, (SIZE_T)window_samples * sizeof(float),
                                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        memcpy(window, audio + start, window_samples * sizeof(float));

        /* Filtrage HP + LP avec filtfilt (zero-phase) */
        butterworth_filtfilt(window, window_samples, b_hp, a_hp, filtered);
        butterworth_filtfilt(filtered, window_samples, b_lp, a_lp, filtered);

        /* RMS */
        float sum_sq = 0.0f;
        for (int i = 0; i < window_samples; i++) {
            sum_sq += filtered[i] * filtered[i];
        }
        float rms = sqrtf(sum_sq / (float)window_samples);

        if (rms > 1e-10f) {
            float loudness_inst = 20.0f * log10f(rms) - 0.69f;
            instant_loudness[loudness_count++] = loudness_inst;
            if (loudness_inst > max_loudness)
                max_loudness = loudness_inst;
        }

        VirtualFree(window, 0, MEM_RELEASE);
    }

    if (loudness_count == 0) {
        VirtualFree(filtered, 0, MEM_RELEASE);
        VirtualFree(instant_loudness, 0, MEM_RELEASE);
        res.value = -70.0f;
        res.loudness.max_inst = 0;
        res.loudness.problem = false;
        strcpy(res.loudness.severity, "none");
        return res;
    }

    /* Loudness gate : seuil à -10 LU relatif au max */
    float rel_threshold = max_loudness - 10.0f;
    float gated_sum = 0.0f;
    int gated_count = 0;

    for (int i = 0; i < loudness_count; i++) {
        if (instant_loudness[i] >= rel_threshold) {
            gated_sum += instant_loudness[i];
            gated_count++;
        }
    }

    float integrated;
    if (gated_count > 0) {
        integrated = gated_sum / (float)gated_count;
    } else {
        /* Fallback : moyenne de toutes les fenêtres */
        float total = 0.0f;
        for (int i = 0; i < loudness_count; i++)
            total += instant_loudness[i];
        integrated = total / (float)loudness_count;
    }

    /* Détection problèmes */
    bool problem = false;
    const char *severity = "none";

    if (integrated > -14.0f) {
        problem = true;
        if (integrated > -8.0f)    severity = "high";
        else if (integrated > -10.0f) severity = "medium";
        else                       severity = "low";
    } else if (integrated < -30.0f) {
        problem = true;
        severity = "low";
    }

    VirtualFree(filtered, 0, MEM_RELEASE);
    VirtualFree(instant_loudness, 0, MEM_RELEASE);

    res.value = (float)((int)(integrated * 100)) / 100.0f;
    res.loudness.max_inst = (float)((int)(max_loudness * 100)) / 100.0f;
    res.loudness.problem = problem;
    strcpy(res.loudness.severity, severity);
    return res;
}
