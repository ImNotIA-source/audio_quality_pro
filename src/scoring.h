/*
 * scoring.h
 */
#ifndef SCORING_H
#define SCORING_H

#include "audio_quality.h"

const char *grade_label(float score);
float interpolate_score(float value, const ScoreThreshold *thresholds, int count, bool inverse);

/* Scoring par métrique */
float score_bitrate(float value);
float score_sample_rate(float value);
float score_bandwidth(float value);
float score_crest_factor(float value);
float score_clipping(float value);
float score_noise_floor(float value, bool is_lossy);
float score_compression(float value);
float score_cutoff(float bandwidth_ratio);

/* Score global pondéré */
float compute_global_score(const AnalysisResult *r);

#endif /* SCORING_H */
