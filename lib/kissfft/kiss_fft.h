/*
 * kiss_fft.h — FFT for audio_quality_pro
 *
 * Based on KissFFT, Copyright (c) 2003-2010 Mark Borgerding
 * (http://www.portaudio.com/archives/kissfft/) — BSD-3-Clause.
 * Modified for audio_quality_pro (reimplemented iterative Cooley-Tukey,
 * VirtualAlloc-based allocation) — Copyright (c) 2026 audio_quality_pro.
 *
 * Licensed under the BSD 3-Clause License:
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE).
 */

#ifndef KISS_FFT_H
#define KISS_FFT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float r;
    float i;
} kiss_fft_cpx;

typedef struct kiss_fft_state* kiss_fft_cfg;

/**
 * Allocate an FFT configuration.
 *   nfft == mappable FFT size
 *   inverse == 0 for forward, 1 for inverse
 */
kiss_fft_cfg kiss_fft_alloc(int nfft, int inverse, void *mem, size_t *lenmem);

/**
 * Perform a complex FFT.
 */
void kiss_fft(kiss_fft_cfg cfg, const kiss_fft_cpx *timedata, kiss_fft_cpx *freqdata);

/**
 * Perform a real FFT (forward). Input is real data, output is complex
 * with only first nfft/2+1 bins valid.
 */
void kiss_fft_real(kiss_fft_cfg cfg, const float *timedata, kiss_fft_cpx *freqdata);

/**
 * Perform a real IFFT (inverse). Input is complex (first nfft/2+1 bins),
 * output is real data.
 */
void kiss_fft_inverse_real(kiss_fft_cfg cfg, const kiss_fft_cpx *freqdata, float *timedata);

/**
 * Free the FFT configuration.
 */
void kiss_fft_free(kiss_fft_cfg cfg);

#ifdef __cplusplus
}
#endif

#endif /* KISS_FFT_H */
