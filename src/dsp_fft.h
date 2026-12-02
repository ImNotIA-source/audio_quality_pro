/*
 * dsp_fft.h — FFT et calcul de la frequence de coupure
 *
 * Le thread FFT est cree directement dans do_analyze() (pas d'appel de fonction
 * intermédiaire — la stack est trop fragile). fft_worker() est expose.
 */
#ifndef DSP_FFT_H
#define DSP_FFT_H

#include "audio_quality.h"
#include <windows.h>

/* Structure passe au thread FFT (allouee sur le heap) */
typedef struct {
    char filepath[MAX_PATH_LEN];
    float cutoff_freq;
    float score;
    int done;
    HANDLE event;
} FftTask;

/*
 * Structure pour le thread FFT v2 — recoit les donnees audio deja decodees.
 * Le thread FFT ne fait PAS de audio_decode() (FFmpeg corrompt la stack).
 */
typedef struct {
    const float *audio;     /* pointeur vers les donnees deja decodees */
    int num_samples;
    int sr;
    float cutoff_freq;
    float score;
    int done;
    HANDLE event;
} FftTask2;

/* Fonction du thread FFT (stack propre) — appelee via CreateThread */
DWORD WINAPI fft_worker(LPVOID lpParam);

/* Thread FFT v2 — fait le calcul sur des donnees deja decodees */
DWORD WINAPI fft_worker2(LPVOID lpParam);

/*
 * compute_cutoff_inline — calcule la frequence de coupure a partir de donnees
 * audio deja decodees. A utiliser dans le thread d'analyse (pas de thread separe).
 */
bool compute_cutoff_inline(const float *audio, int num_samples, int sr,
                           float *out_cutoff, float *out_score);

/*
 * metric_cutoff_frequency est declare dans dsp_metrics.h.
 * Ne plus le re-declarer ici pour eviter des signatures conflictuelles.
 */

#endif
