/*
 * dsp_metrics.h
 */
#ifndef DSP_METRICS_H
#define DSP_METRICS_H

#include "audio_quality.h"

MetricResult metric_bitrate(const char *filepath, int bitrate_kbps, bool is_lossy, bool vbr,
                            int sr, int channels, int bits_per_sample, float duration);
MetricResult metric_sample_rate(int sr);
MetricResult metric_bandwidth(float cutoff_freq, int sr);
MetricResult metric_crest_factor(const float *audio, int num_samples);
MetricResult metric_clipping(const float *audio, int num_samples);
MetricResult metric_noise_floor(const float *audio, int num_samples, int sr, bool is_lossy);
MetricResult metric_compression(int effective_bitrate, int sr, int channels, int bit_depth, bool is_lossy);

#endif
