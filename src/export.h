/*
 * export.h
 */
#ifndef EXPORT_H
#define EXPORT_H

#include "audio_quality.h"

bool export_csv(const AnalysisResult *results, int count, const char *output_path);
bool export_json(const AnalysisResult *results, int count, const char *output_path);

#endif
