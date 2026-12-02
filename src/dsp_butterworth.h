/*
 * dsp_butterworth.h
 */
#ifndef DSP_BUTTERWORTH_H
#define DSP_BUTTERWORTH_H

#include "audio_quality.h"

void butterworth_design_hp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5]);
void butterworth_design_lp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5]);
void butterworth_filtfilt(const float *input, int n,
                          const float *b, const float *a,
                          float *output);

#endif
