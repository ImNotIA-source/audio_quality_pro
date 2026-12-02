/*
 * scoring.c — Calcul des scores et notation
 * Identique à audio_quality_pro.py
 */

#include "audio_quality.h"
#include <string.h>

/* ─── Étiquettes de notation ──────────────────────────────────────── */
const char *grade_label(float score)
{
    if (score >= GRADE_EXCELLENT)  return "Excellent";
    if (score >= GRADE_GOOD)       return "Bon";
    if (score >= GRADE_MEDIUM)     return "Moyen";
    if (score >= GRADE_POOR)       return "Médiocre";
    return "Insuffisant";
}

/* ─── Interpolation linéaire entre seuils ─────────────────────────── */
/* Identique à _interpolate_score() du Python */
float interpolate_score(float value, const ScoreThreshold *thresholds, int count, bool inverse)
{
    if (count == 0) return 50.0f;

    /* En dessous du premier seuil */
    if (value <= thresholds[0].value) {
        return inverse ? thresholds[count - 1].score : thresholds[0].score;
    }

    /* Au-dessus du dernier seuil */
    if (value >= thresholds[count - 1].value) {
        return thresholds[count - 1].score;
    }

    /* Interpolation entre deux seuils consécutifs */
    for (int i = 0; i < count - 1; i++) {
        float v0 = thresholds[i].value;
        float s0 = thresholds[i].score;
        float v1 = thresholds[i + 1].value;
        float s1 = thresholds[i + 1].score;

        if (v0 <= value && value <= v1) {
            float ratio = (v1 != v0) ? (value - v0) / (v1 - v0) : 0.0f;
            return s0 + ratio * (s1 - s0);
        }
    }

    return thresholds[count - 1].score;
}

/* ─── Définitions des seuils (identiques au Python) ───────────────── */

static const ScoreThreshold thresh_bitrate[] = {
    {0, 0}, {96, 30}, {128, 50}, {192, 70}, {256, 85}, {320, 100}
};

static const ScoreThreshold thresh_sample_rate[] = {
    {0, 0}, {22050, 30}, {44100, 70}, {48000, 85}, {96000, 100}
};

static const ScoreThreshold thresh_bandwidth[] = {
    {0, 0}, {50, 25}, {70, 50}, {85, 75}, {95, 90}, {100, 100}
};

static const ScoreThreshold thresh_crest_factor[] = {
    {0, 0}, {6, 20}, {10, 50}, {14, 75}, {18, 90}, {24, 100}
};

static const ScoreThreshold thresh_clipping_pct[] = {
    {1.0f, 0}, {0.5f, 20}, {0.1f, 50}, {0.01f, 80}, {0.0f, 100}
};

static const ScoreThreshold thresh_noise_floor_lossy[] = {
    {10, 0}, {18, 40}, {28, 65}, {38, 85}, {55, 100}
};

static const ScoreThreshold thresh_noise_floor_lossless[] = {
    {15, 40}, {22, 70}, {32, 90}, {45, 98}, {60, 100}
};

static const ScoreThreshold thresh_compression[] = {
    {0, 50}, {10, 30}, {25, 50}, {50, 70}, {75, 85}, {100, 100}
};

/* ─── Fonctions de scoring par métrique ───────────────────────────── */

float score_bitrate(float value)
{
    return interpolate_score(value, thresh_bitrate,
                             (int)(sizeof(thresh_bitrate) / sizeof(thresh_bitrate[0])), false);
}

float score_sample_rate(float value)
{
    return interpolate_score(value, thresh_sample_rate,
                             (int)(sizeof(thresh_sample_rate) / sizeof(thresh_sample_rate[0])), false);
}

float score_bandwidth(float value)
{
    return interpolate_score(value, thresh_bandwidth,
                             (int)(sizeof(thresh_bandwidth) / sizeof(thresh_bandwidth[0])), false);
}

float score_crest_factor(float value)
{
    return interpolate_score(value, thresh_crest_factor,
                             (int)(sizeof(thresh_crest_factor) / sizeof(thresh_crest_factor[0])), false);
}

float score_clipping(float value)
{
    /* Inverse : moins de clipping = meilleur score */
    return interpolate_score(value, thresh_clipping_pct,
                             (int)(sizeof(thresh_clipping_pct) / sizeof(thresh_clipping_pct[0])), true);
}

float score_noise_floor(float value, bool is_lossy)
{
    const ScoreThreshold *thresh;
    int count;
    if (is_lossy) {
        thresh = thresh_noise_floor_lossy;
        count = (int)(sizeof(thresh_noise_floor_lossy) / sizeof(thresh_noise_floor_lossy[0]));
    } else {
        thresh = thresh_noise_floor_lossless;
        count = (int)(sizeof(thresh_noise_floor_lossless) / sizeof(thresh_noise_floor_lossless[0]));
    }
    return interpolate_score(value, thresh, count, false);
}

float score_compression(float value)
{
    return interpolate_score(value, thresh_compression,
                             (int)(sizeof(thresh_compression) / sizeof(thresh_compression[0])), false);
}

float score_cutoff(float bandwidth_ratio)
{
    /* cutoff utilise les mêmes seuils que bandwidth */
    return interpolate_score(bandwidth_ratio, thresh_bandwidth,
                             (int)(sizeof(thresh_bandwidth) / sizeof(thresh_bandwidth[0])), false);
}

/* ─── Score global pondéré ────────────────────────────────────────── */
float compute_global_score(const AnalysisResult *r)
{
    float weighted_sum = 0.0f;
    float total_weight = 0.0f;

    weighted_sum += r->m_bitrate.score       * WEIGHT_BITRATE;
    total_weight += WEIGHT_BITRATE;

    weighted_sum += r->m_sample_rate.score   * WEIGHT_SAMPLE_RATE;
    total_weight += WEIGHT_SAMPLE_RATE;

    weighted_sum += r->m_bandwidth.score     * WEIGHT_BANDWIDTH;
    total_weight += WEIGHT_BANDWIDTH;

    weighted_sum += r->m_crest_factor.score  * WEIGHT_CREST_FACTOR;
    total_weight += WEIGHT_CREST_FACTOR;

    weighted_sum += r->m_clipping.score      * WEIGHT_CLIPPING;
    total_weight += WEIGHT_CLIPPING;

    weighted_sum += r->m_noise_floor.score   * WEIGHT_NOISE_FLOOR;
    total_weight += WEIGHT_NOISE_FLOOR;

    weighted_sum += r->m_compression.score   * WEIGHT_COMPRESSION;
    total_weight += WEIGHT_COMPRESSION;

    weighted_sum += r->m_cutoff.score        * WEIGHT_CUTOFF;
    total_weight += WEIGHT_CUTOFF;

    if (total_weight > 0.0f)
        return weighted_sum / total_weight;
    return 50.0f;
}
