/*
 * kiss_fft.c — Correct radix-2 FFT implementation for audio_quality_pro
 * Iterative Cooley-Tukey FFT.
 *
 * Based on KissFFT, Copyright (c) 2003-2010 Mark Borgerding
 * (http://www.portaudio.com/archives/kissfft/) — BSD-3-Clause.
 * Modified for audio_quality_pro — Copyright (c) 2026 audio_quality_pro.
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

#include "kiss_fft.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <windows.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ─── Internal structures ──────────────────────────────────────────── */
typedef struct {
    int          nfft;
    int          inverse;
    int          log2n;
    kiss_fft_cpx *twiddles;
} kiss_fft_state_impl;

/* ─── Bit-reversal permutation (in-place) ───────────────────────────
   BUG corrigé 13/11/2026 (brief §12) : l'ancienne version faisait
   « j ^= bit; while (j >= bit) { j ^= bit; bit >>= 1; } » — en partant de j=0,
   j^=bit posait toujours le bit haut et le while le reprenait immédiatement :
   j restait 0 en permanence → AUCUN swap → permutation NO-OP → la sortie FFT
   était en ORDRE BIT-REVERSÉ (spectre brouillé : chaque « ligne » de
   spectrogramme lisait un bin aléatoire, spectre apparemment « plat »,
   self-test Nyquist = 0). La logique correcte de propagation de la retenue :
   while (j & bit) { j ^= bit; bit >>= 1; } puis j ^= bit. */
static void bit_reverse(kiss_fft_cpx *data, int log2n)
{
    int n = 1 << log2n;
    int j = 0;

    for (int i = 1; i < n - 1; i++) {
        int bit = n >> 1;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j) {
            kiss_fft_cpx tmp = data[j];
            data[j] = data[i];
            data[i] = tmp;
        }
    }
}

/* ─── Iterative radix-2 Cooley-Tukey FFT ──────────────────────────── */
static void fft_compute(kiss_fft_cpx *data, int log2n,
                        const kiss_fft_cpx *twiddles, int inverse)
{
    int n = 1 << log2n;

    /* Bit-reversal permutation */
    bit_reverse(data, log2n);

    /* Butterfly stages */
    for (int s = 1; s <= log2n; s++) {
        int m = 1 << s;              /* current DFT size */
        int m2 = m >> 1;            /* half DFT size */
        int tw_step = n / m;        /* twiddle factor step */

        for (int k = 0; k < n; k += m) {
            for (int j = 0; j < m2; j++) {
                int even = k + j;
                int odd = k + j + m2;

                /* Twiddle factor */
                int tw_idx = (inverse < 0)
                    ? (j * tw_step + (n - 1)) % n   /* conjugate for inverse */
                    : (j * tw_step);

                const kiss_fft_cpx *tw = &twiddles[tw_idx];

                /* Butterfly */
                kiss_fft_cpx t;
                t.r = tw->r * data[odd].r - tw->i * data[odd].i;
                t.i = tw->r * data[odd].i + tw->i * data[odd].r;

                data[odd].r = data[even].r - t.r;
                data[odd].i = data[even].i - t.i;
                data[even].r = data[even].r + t.r;
                data[even].i = data[even].i + t.i;
            }
        }
    }

    /* Scale for inverse FFT */
    if (inverse) {
        float scale = 1.0f / (float)n;
        for (int i = 0; i < n; i++) {
            data[i].r *= scale;
            data[i].i *= scale;
        }
    }
}

/* ─── Main FFT ─────────────────────────────────────────────────────── */
void kiss_fft(kiss_fft_cfg st, const kiss_fft_cpx *timedata, kiss_fft_cpx *freqdata)
{
    kiss_fft_state_impl *impl = (kiss_fft_state_impl *)st;

    /* Copy input to working buffer (VirtualAlloc : bypass heap CRT corrompu) */
    kiss_fft_cpx *work = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)impl->nfft * sizeof(kiss_fft_cpx),
                                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!work) return;

    memcpy(work, timedata, impl->nfft * sizeof(kiss_fft_cpx));
    fft_compute(work, impl->log2n, impl->twiddles, impl->inverse);
    memcpy(freqdata, work, impl->nfft * sizeof(kiss_fft_cpx));
    VirtualFree(work, 0, MEM_RELEASE);
}

/* ─── Real FFT (forward) ──────────────────────────────────────────── */
void kiss_fft_real(kiss_fft_cfg st, const float *timedata, kiss_fft_cpx *freqdata)
{
    kiss_fft_state_impl *impl = (kiss_fft_state_impl *)st;
    int n = impl->nfft;

    /* Debug: verifier les pointeurs */
    {
        FILE *f = fopen("aqp_kiss.log", "a");
        if (f) {
            fprintf(f, "[kiss_fft_real] st=%p timedata=%p freqdata=%p n=%d log2n=%d\n",
                    (void*)st, (void*)timedata, (void*)freqdata, n, impl ? impl->log2n : -1);
            fclose(f);
        }
    }

    if (!impl || !timedata || !freqdata) return;

    /* Pack real data into complex (imag = 0) */
    for (int i = 0; i < n; i++) {
        freqdata[i].r = timedata[i];
        freqdata[i].i = 0.0f;
    }

    /* Debug: avant fft_compute */
    {
        FILE *f = fopen("aqp_kiss.log", "a");
        if (f) {
            fprintf(f, "[kiss_fft_real] avant fft_compute, twiddles=%p\n",
                    (void*)impl->twiddles);
            fclose(f);
        }
    }

    /* Perform full complex FFT in-place */
    fft_compute(freqdata, impl->log2n, impl->twiddles, 0);

    /* Debug: apres fft_compute */
    {
        FILE *f = fopen("aqp_kiss.log", "a");
        if (f) {
            fprintf(f, "[kiss_fft_real] fft_compute OK\n");
            fclose(f);
        }
    }
}

/* ─── Real IFFT (inverse) ─────────────────────────────────────────── */
void kiss_fft_inverse_real(kiss_fft_cfg st, const kiss_fft_cpx *freqdata, float *timedata)
{
    kiss_fft_state_impl *impl = (kiss_fft_state_impl *)st;
    int n = impl->nfft;

    kiss_fft_cpx *work = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)n * sizeof(kiss_fft_cpx),
                                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!work) return;

    memcpy(work, freqdata, n * sizeof(kiss_fft_cpx));
    fft_compute(work, impl->log2n, impl->twiddles, 1);

    for (int i = 0; i < n; i++) {
        timedata[i] = work[i].r;
    }
    VirtualFree(work, 0, MEM_RELEASE);
}

/* ─── Allocation ───────────────────────────────────────────────────── */
kiss_fft_cfg kiss_fft_alloc(int nfft, int inverse, void *mem, size_t *lenmem)
{
    (void)mem; (void)lenmem;

    /* Only support power-of-2 sizes */
    if (nfft <= 0 || (nfft & (nfft - 1)) != 0) return NULL;

    kiss_fft_state_impl *st = (kiss_fft_state_impl *)VirtualAlloc(NULL, sizeof(kiss_fft_state_impl),
                                                                   MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!st) return NULL;
    memset(st, 0, sizeof(kiss_fft_state_impl));

    st->nfft = nfft;
    st->inverse = inverse;

    /* Compute log2(nfft) */
    int log2n = 0;
    int tmp = nfft;
    while (tmp > 1) { tmp >>= 1; log2n++; }
    st->log2n = log2n;

    /* Twiddle factors */
    st->twiddles = (kiss_fft_cpx *)VirtualAlloc(NULL, (SIZE_T)nfft * sizeof(kiss_fft_cpx),
                                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!st->twiddles) { VirtualFree(st, 0, MEM_RELEASE); return NULL; }

    for (int i = 0; i < nfft; i++) {
        float angle = 2.0f * (float)M_PI * (float)i / (float)nfft;
        /* Reduction modulo 2*pi sans fmodf */
        float two_pi = 2.0f * (float)M_PI;
        float half_pi = (float)M_PI * 0.5f;
        int k = (int)(angle / two_pi);
        float a = angle - (float)k * two_pi;
        if (a < 0.0f) a += two_pi;
        int quadrant = (int)(a / half_pi);
        if (quadrant > 3) quadrant = 3;
        float x = a - (float)quadrant * half_pi;
        /* Taylor pour cos(x) et sin(x) avec x dans [0, pi/2] */
        float x2 = x * x;
        float x4 = x2 * x2;
        float x6 = x4 * x2;
        float x8 = x6 * x2;
        float cx = 1.0f - x2/2.0f + x4/24.0f - x6/720.0f + x8/40320.0f;
        float sx = x - x2*x/6.0f + x4*x/120.0f - x6*x/5040.0f + x8*x/362880.0f;
        float cos_a, sin_a;
        switch (quadrant) {
            case 0: cos_a =  cx; sin_a =  sx; break;
            case 1: cos_a = -sx; sin_a =  cx; break;
            case 2: cos_a = -cx; sin_a = -sx; break;
            default: cos_a =  sx; sin_a = -cx; break;
        }
        st->twiddles[i].r = cos_a;
        st->twiddles[i].i = -sin_a;
    }

    return (kiss_fft_cfg)st;
}

void kiss_fft_free(kiss_fft_cfg cfg)
{
    if (!cfg) return;
    kiss_fft_state_impl *st = (kiss_fft_state_impl *)cfg;
    VirtualFree(st->twiddles, 0, MEM_RELEASE);
    VirtualFree(st, 0, MEM_RELEASE);
}
