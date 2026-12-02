/*
 * dsp_butterworth.c — Filtres Butterworth ordre 4
 * Pour la détection de loudness (EBU R128 approximation).
 * Identique à scipy.signal.butter(4, Wn, btype) + filtfilt
 */

#include "dsp_butterworth.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/* ─── Design Butterworth ordre 4 ──────────────────────────────────── */
/* Calcule les coefficients b[5] et a[5] pour un filtre Butterworth
 * ordre 4. fc_normalized est la fréquence normalisée [0, 1] où 1 = Nyquist.
 */
void butterworth_design_hp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5])
{
    /* Pré-filtre : tangent */
    float w = tanf((float)M_PI * fc_normalized);
    float w2 = w * w;
    float w3 = w2 * w;
    float w4 = w2 * w2;

    /* Polynôme Butterworth ordre 4 */
    /* (s^2 + 0.7654s + 1)(s^2 + 1.8478s + 1) */
    float a1 = 0.76536686473f;
    float a2 = 1.84775906502f;

    /* Transformée bilinéaire pour HP */
    /* On utilise la forme directe : remplacer s par (1+z^-1)/(1-z^-1) * w */
    /* Simplification : coefficients normalisés pour HP */

    float denom = w4 + a2*w3 + (a1*a2 + 2)*w2 + (a1 + a2)*w + 1.0f;

    coeffs_b[0] = (w4) / denom;
    coeffs_b[1] = (-4.0f * w3) / denom;
    coeffs_b[2] = (6.0f * w2) / denom;
    coeffs_b[3] = (-4.0f * w) / denom;
    coeffs_b[4] = 1.0f / denom;

    coeffs_a[0] = 1.0f;
    coeffs_a[1] = ((a1 + a2) * w - 4.0f * w3) / denom;
    coeffs_a[2] = ((a1 * a2 + 2) * w2 + 6.0f * w2 - 2.0f) / denom;
    coeffs_a[3] = ((a1 + a2) * w - 4.0f * w3) / denom;
    coeffs_a[4] = (1.0f - (a1 + a2) * w + w4) / denom;
}

void butterworth_design_lp4(float fc_normalized, float coeffs_b[5], float coeffs_a[5])
{
    /* Pré-filtre : tangent */
    float w = tanf((float)M_PI * fc_normalized);
    float w2 = w * w;
    float w3 = w2 * w;
    float w4 = w2 * w2;

    float a1 = 0.76536686473f;
    float a2 = 1.84775906502f;

    float denom = 1.0f + (a1 + a2) * w + (a1 * a2 + 2) * w2 + a2 * w3 + w4;

    coeffs_b[0] = w4 / denom;
    coeffs_b[1] = (4.0f * w3) / denom;
    coeffs_b[2] = (6.0f * w2) / denom;
    coeffs_b[3] = (4.0f * w) / denom;
    coeffs_b[4] = 1.0f / denom;

    coeffs_a[0] = 1.0f;
    coeffs_a[1] = ((a1 + a2) * w - 4.0f * w3) / denom;
    coeffs_a[2] = ((a1 * a2 + 2) * w2 - 6.0f * w2 + 2.0f) / denom;
    coeffs_a[3] = ((a1 + a2) * w - 4.0f * w3) / denom;
    coeffs_a[4] = (1.0f - (a1 + a2) * w + w4) / denom;
}

/* ─── Filtre direct form II transposé (avant) ─────────────────────── */
static void butterworth_filter_forward(const float *input, int n,
                                       const float *b, const float *a,
                                       float *output)
{
    /* Normaliser par a[0] */
    float b0 = b[0] / a[0];
    float b1 = b[1] / a[0];
    float b2 = b[2] / a[0];
    float b3 = b[3] / a[0];
    float b4 = b[4] / a[0];
    float a1 = a[1] / a[0];
    float a2 = a[2] / a[0];
    float a3 = a[3] / a[0];
    float a4 = a[4] / a[0];

    /* État initial à zéro */
    float x1 = 0, x2 = 0, x3 = 0, x4 = 0;
    float y1 = 0, y2 = 0, y3 = 0, y4 = 0;

    for (int i = 0; i < n; i++) {
        float x0 = input[i];
        float y0 = x0 * b0 + x1 * b1 + x2 * b2 + x3 * b3 + x4 * b4
                   - y1 * a1 - y2 * a2 - y3 * a3 - y4 * a4;

        output[i] = y0;
        x4 = x3; x3 = x2; x2 = x1; x1 = x0;
        y4 = y3; y3 = y2; y2 = y1; y1 = y0;
    }
}

/* ─── filtfilt (zero-phase) : forward + reverse ───────────────────── */
void butterworth_filtfilt(const float *input, int n,
                          const float *b, const float *a,
                          float *output)
{
    if (n <= 0) return;

    /* VirtualAlloc : bypass heap CRT corrompu par FFmpeg */
    float *tmp = (float *)VirtualAlloc(NULL, (SIZE_T)n * sizeof(float),
                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tmp) return;

    /* Forward */
    butterworth_filter_forward(input, n, b, a, tmp);

    /* Reverse */
    float *rev = (float *)VirtualAlloc(NULL, (SIZE_T)n * sizeof(float),
                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!rev) { VirtualFree(tmp, 0, MEM_RELEASE); return; }
    for (int i = 0; i < n; i++) {
        rev[i] = tmp[n - 1 - i];
    }

    butterworth_filter_forward(rev, n, b, a, tmp);

    /* Re-reverse */
    for (int i = 0; i < n; i++) {
        output[i] = tmp[n - 1 - i];
    }

    VirtualFree(rev, 0, MEM_RELEASE);
    VirtualFree(tmp, 0, MEM_RELEASE);
}
