/*
 * dsp_problems.h
 */
#ifndef DSP_PROBLEMS_H
#define DSP_PROBLEMS_H

#include "audio_quality.h"

MetricResult detect_dc_offset(const float *audio, int num_samples);
MetricResult detect_phase_inversion(const float *left, const float *right, int num_samples);
MetricResult detect_loudness(const float *audio, int num_samples, int sr);

#endif
