/*
 * palettes.h — Colormaps pour le spectrogramme (header en C, à inclure une fois)
 *
 * Les palettes sont définies par des points d'ancrage (t, R, G, B) et interpolées
 * linéairement. `pal_rgb(idx0to255, palette, out_rgb)` retourne la couleur pour
 * une intensité normalisée 0..255. Utilisé à la fois pour le rendu et le colorbar
 * → le colorbar est toujours fidèle à la palette choisie.
 *
 * Ordre des palettes : 0 Inferno, 1 Magma, 2 Turbo, 3 Viridis.
 *
 * Attribution : les palettes Inferno, Magma et Viridis sont des
 * ré-implémentations (points d'ancrage) des colormaps de matplotlib,
 * Copyright (c) 2009-2022 The matplotlib development team — BSD-3-Clause
 * (https://matplotlib.org). Turbo est dérivé du colormaps de Google
 * (https://ai.googleblog.com/2019/08/using-bigdata-to-mathematically-choose.html).
 */
#ifndef PALETTES_H
#define PALETTES_H

#include <stdint.h>

typedef struct {
    float   t;
    uint8_t r, g, b;
} PalStop;

static const PalStop pal_inferno[] = {
    {0.00f, 0,0,4}, {0.10f, 13,8,36}, {0.20f, 51,16,81}, {0.30f, 98,23,108},
    {0.40f, 144,32,105}, {0.50f, 188,55,84}, {0.60f, 223,90,52}, {0.70f, 247,128,24},
    {0.80f, 252,173,26}, {0.90f, 246,215,61}, {1.00f, 252,255,164}
};
static const PalStop pal_magma[] = {
    {0.00f, 0,0,4}, {0.10f, 19,4,27}, {0.20f, 56,11,66}, {0.30f, 98,15,95},
    {0.40f, 140,26,109}, {0.50f, 180,41,103}, {0.60f, 216,66,88}, {0.70f, 240,100,66},
    {0.80f, 249,142,47}, {0.90f, 250,193,67}, {1.00f, 252,253,191}
};
static const PalStop pal_turbo[] = {
    {0.00f, 48,19,79}, {0.14f, 60,76,153}, {0.28f, 45,131,203}, {0.42f, 66,199,157},
    {0.56f, 155,222,77}, {0.70f, 228,216,35}, {0.85f, 249,187,10}, {1.00f, 122,4,3}
};
static const PalStop pal_viridis[] = {
    {0.00f, 68,1,84}, {0.125f, 71,44,122}, {0.25f, 59,81,139}, {0.375f, 44,113,142},
    {0.50f, 33,144,141}, {0.625f, 39,173,129}, {0.75f, 92,200,99}, {0.875f, 170,220,50},
    {1.00f, 253,231,37}
};

static const PalStop *pal_tables[4] = {
    pal_inferno, pal_magma, pal_turbo, pal_viridis
};
static const int pal_counts[4] = { 11, 11, 8, 9 };

static const char *pal_names[4] = { "Inferno", "Magma", "Turbo", "Viridis" };

/* Couleur (RGB) pour une intensité idx 0..255 et un index de palette 0..3. */
static void pal_rgb(int idx, int palette, uint8_t *out_rgb)
{
    if (palette < 0 || palette > 3) palette = 0;
    const PalStop *s = pal_tables[palette];
    int n = pal_counts[palette];
    float t = (float)idx / 255.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    for (int i = 0; i < n - 1; i++) {
        if (t <= s[i + 1].t) {
            float span = s[i + 1].t - s[i].t;
            float f = (span > 0.0f) ? (t - s[i].t) / span : 0.0f;
            if (f < 0.0f) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            out_rgb[0] = (uint8_t)(s[i].r + (s[i + 1].r - s[i].r) * f);
            out_rgb[1] = (uint8_t)(s[i].g + (s[i + 1].g - s[i].g) * f);
            out_rgb[2] = (uint8_t)(s[i].b + (s[i + 1].b - s[i].b) * f);
            return;
        }
    }
    out_rgb[0] = s[n - 1].r;
    out_rgb[1] = s[n - 1].g;
    out_rgb[2] = s[n - 1].b;
}

#endif /* PALETTES_H */
