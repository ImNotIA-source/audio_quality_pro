/*
 * audio_decode.h
 */
#ifndef AUDIO_DECODE_H
#define AUDIO_DECODE_H

#include "audio_quality.h"

AudioData audio_decode(const char *filepath);
void      audio_free(AudioData *ad);

#endif
