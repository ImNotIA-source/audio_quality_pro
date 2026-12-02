/*
 * dsp_metrics.c — 8 métriques DSP
 * Implémentation identique à audio_quality_pro.py
 */

#include "dsp_metrics.h"
#include "scoring.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <windows.h>

/* ─── 1. Bitrate ──────────────────────────────────────────────────── */
MetricResult metric_bitrate(const char *filepath, int bitrate_kbps, bool is_lossy, bool vbr,
                            int sr, int channels, int bits_per_sample, float duration)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "kbps");

    int br = bitrate_kbps;

    /* Estimation si bitrate non disponible */
    if (!is_lossy && br <= 0 && sr > 0 && channels > 0) {
        int bits = bits_per_sample;
        if (bits <= 0) bits = 16;
        br = (sr * channels * bits) / 1000;
    }

    /* Fallback: taille fichier / durée */
    if (br <= 0 && duration > 0) {
        HANDLE h = CreateFileA(filepath, GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER size;
            if (GetFileSizeEx(h, &size)) {
                br = (int)((size.QuadPart * 8) / ((int64_t)(duration * 1000)));
            }
            CloseHandle(h);
        }
    }

    res.value = (float)br;

    /* Label CBR/VBR/Lossless */
    if (is_lossy) {
        res.bitrate.cbr_vbr = vbr ? "VBR" : "CBR";
    } else {
        res.bitrate.cbr_vbr = "Lossless";
    }

    res.score = score_bitrate((float)br);
    return res;
}

/* ─── 2. Sample Rate ──────────────────────────────────────────────── */
MetricResult metric_sample_rate(int sr)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "Hz");
    res.value = (float)sr;
    res.score = score_sample_rate((float)sr);
    return res;
}

/* ─── 4. Bandwidth ───────────────────────────────────────────────── */
MetricResult metric_bandwidth(float cutoff_freq, int sr)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "%");

    float nyquist = (float)sr / 2.0f;
    if (nyquist <= 0) {
        res.value = 0; res.score = 0;
        return res;
    }

    float bw_pct = (cutoff_freq / nyquist) * 100.0f;
    if (bw_pct > 100.0f) bw_pct = 100.0f;

    res.value = (float)((int)(bw_pct * 10)) / 10.0f;
    res.score = score_bandwidth(bw_pct);
    return res;
}

/* ─── 5. Crest Factor ────────────────────────────────────────────── */
MetricResult metric_crest_factor(const float *audio, int num_samples)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "dB");

    if (!audio || num_samples == 0) {
        res.value = 0; res.score = 0;
        return res;
    }

    float peak = 0.0f;
    float sum_sq = 0.0f;

    for (int i = 0; i < num_samples; i++) {
        float abs_val = fabsf(audio[i]);
        if (abs_val > peak) peak = abs_val;
        sum_sq += audio[i] * audio[i];
    }

    float rms = sqrtf(sum_sq / (float)num_samples);

    if (rms < 1e-10f || peak < 1e-10f) {
        res.value = 0; res.score = 0;
        return res;
    }

    float cf_db = 20.0f * log10f(peak / rms);
    res.value = (float)((int)(cf_db * 100)) / 100.0f;
    res.score = score_crest_factor(cf_db);
    return res;
}

/* ─── 6. Clipping ────────────────────────────────────────────────── */
MetricResult metric_clipping(const float *audio, int num_samples)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "%");

    if (!audio || num_samples == 0) {
        res.value = 0; res.clipping.clips_count = 0;
        res.clipping.max_dBFS = -100.0f; res.score = 100;
        return res;
    }

    /* Trouver peak */
    float peak = 0.0f;
    for (int i = 0; i < num_samples; i++) {
        float abs_val = fabsf(audio[i]);
        if (abs_val > peak) peak = abs_val;
    }

    if (peak < 1e-10f) {
        res.value = 0; res.clipping.clips_count = 0;
        res.clipping.max_dBFS = -100.0f; res.score = 100;
        return res;
    }

    /* Normaliser et compter clipping */
    float threshold = CLIPPING_THRESHOLD;
    int clipped_count = 0;
    int clips_count = 0;
    bool in_clip = false;

    for (int i = 0; i < num_samples; i++) {
        float normalized = audio[i] / peak;
        bool is_clipped = fabsf(normalized) >= threshold;

        if (is_clipped) {
            clipped_count++;
            if (!in_clip) {
                clips_count++;
                in_clip = true;
            }
        } else {
            in_clip = false;
        }
    }

    float clip_pct = ((float)clipped_count / (float)num_samples) * 100.0f;
    float max_dBFS = 20.0f * log10f(peak < 1.0f ? peak : 1.0f);

    res.value = (float)((int)(clip_pct * 10000)) / 10000.0f;
    res.clipping.clips_count = clips_count;
    res.clipping.max_dBFS = (float)((int)(max_dBFS * 100)) / 100.0f;
    res.score = score_clipping(clip_pct);
    return res;
}

/* ─── 7. Noise Floor ─────────────────────────────────────────────── */
MetricResult metric_noise_floor(const float *audio, int num_samples, int sr, bool is_lossy)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "dBFS");

    if (!audio || num_samples == 0 || sr <= 0) {
        res.value = -100.0f; res.score = 50;
        return res;
    }

    int window_samples = (int)(0.050f * sr);
    if (window_samples < 1) window_samples = 1;
    int hop = window_samples / 2;
    if (hop < 1) hop = 1;

    /* Calculer RMS par fenêtre */
    int max_windows = (num_samples - window_samples) / hop + 1;
    /* VirtualAlloc au lieu de malloc : bypass le heap CRT corrompu par FFmpeg */
    float *rms_values = (float *)VirtualAlloc(NULL, (SIZE_T)max_windows * sizeof(float),
                                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!rms_values) {
        res.value = -100.0f; res.score = 50;
        return res;
    }
    int rms_count = 0;

    for (int start = 0; start <= num_samples - window_samples; start += hop) {
        float sum_sq = 0.0f;
        for (int i = 0; i < window_samples; i++) {
            float s = audio[start + i];
            sum_sq += s * s;
        }
        float rms = sqrtf(sum_sq / (float)window_samples);
        if (rms > 1e-10f) {
            rms_values[rms_count++] = rms;
        }
    }

    if (rms_count == 0) {
        VirtualFree(rms_values, 0, MEM_RELEASE);
        res.value = -100.0f; res.score = 50;
        return res;
    }

    /* Tri rapide pour trouver le 10e percentile */
    /* Shell sort (suffisant pour ce volume de données) */
    for (int gap = rms_count / 2; gap > 0; gap /= 2) {
        for (int i = gap; i < rms_count; i++) {
            float temp = rms_values[i];
            int j = i;
            while (j >= gap && rms_values[j - gap] > temp) {
                rms_values[j] = rms_values[j - gap];
                j -= gap;
            }
            rms_values[j] = temp;
        }
    }

    int percentile_idx = (int)(0.10f * rms_count);
    if (percentile_idx >= rms_count) percentile_idx = rms_count - 1;
    float noise_rms = rms_values[percentile_idx];
    VirtualFree(rms_values, 0, MEM_RELEASE);

    float noise_dbfs = 20.0f * log10f(noise_rms);
    float positive_dbfs = -noise_dbfs; /* Score sur la valeur positive */

    res.value = (float)((int)(noise_dbfs * 100)) / 100.0f;
    res.score = score_noise_floor(positive_dbfs, is_lossy);
    return res;
}

/* ─── 8. Compression Ratio ───────────────────────────────────────── */
MetricResult metric_compression(int effective_bitrate, int sr, int channels,
                                 int bit_depth, bool is_lossy)
{
    MetricResult res;
    memset(&res, 0, sizeof(res));
    strcpy(res.unit, "%");

    int theoretical_bps = sr * channels * bit_depth;
    int theoretical_kbps = theoretical_bps / 1000;

    res.compression.theoretical_kbps = theoretical_kbps;

    if (effective_bitrate <= 0 || theoretical_kbps <= 0) {
        res.value = 0; res.score = 50;
        return res;
    }

    float ratio = ((float)effective_bitrate / (float)theoretical_kbps) * 100.0f;
    if (ratio > 200.0f) ratio = 200.0f;

    res.value = (float)((int)(ratio * 10)) / 10.0f;
    res.score = score_compression(ratio);
    return res;
}
