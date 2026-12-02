/*
 * spectrogram.h
 */
#ifndef SPECTROGRAM_H
#define SPECTROGRAM_H

#include <stdint.h>
#include <stdbool.h>

#define SPECTRO_NFFT  4096  /* Taille FFT pour le spectrogramme (4096 : ≈ 4 bins/ligne → lissé, cf. brief §11) */

/* Construit la LUT « dB sous le pic → intensité » (log10f) dans un contexte
   SÛR — à appeler sur le thread principal/UI, AVANT tout audio_decode() (FFmpeg).
   Après FFmpeg, les fonctions math UCRT plantent dans le thread d'analyse,
   la LUT permet d'éviter tout appel math dans la boucle de normalisation.
   Idempotent. */
void spectro_lut_init(void);

bool generate_spectrogram_buffer(const float *audio, int num_samples, int sr,
                                 uint8_t **out_buffer, int *out_width, int *out_height,
                                 float *out_duration);
bool save_spectrogram_png(const uint8_t *buffer, int width, int height, const char *path);

/* Couleur (RGB, 3 octets) du colormap pour une intensité normalisée 0..255
   (0 = plancher/sombre, 255 = pic/clair). Permet un colorbar fidèle. */
void spectro_color_at(int idx0to255, uint8_t *out_rgb);

#endif
