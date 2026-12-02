/*
 * export.c — Export CSV et JSON
 */

#include "export.h"
#include <stdio.h>
#include <string.h>

/* ─── Export CSV ──────────────────────────────────────────────────── */
bool export_csv(const AnalysisResult *results, int count, const char *output_path)
{
    if (!results || count <= 0 || !output_path) return false;

    FILE *f = fopen(output_path, "w");
    if (!f) return false;

    /* BOM UTF-8 pour Excel */
    unsigned char bom[] = {0xEF, 0xBB, 0xBF};
    fwrite(bom, 1, 3, f);

    /* En-têtes */
    fprintf(f, "Fichier,Score Global,Note,Bitrate (kbps),CBR/VBR,"
               "Sample Rate (Hz),Cutoff (Hz),Bande Passante (%%),"
               "Crest Factor (dB),Clipping (%%),Passages Clips,"
               "Max dBFS,Bruit de Fond (dBFS),Compression (%%),"
               "Durée (s),Canaux,Bit Depth,"
               "DC Offset (%%),Phase Corr.,Loudness (LUFS),"
               "Extension,Lossy,Erreur\n");

    for (int i = 0; i < count; i++) {
        const AnalysisResult *r = &results[i];

        /* Escaper le nom pour CSV (si contient virgule ou guillemet) */
        char safe_name[1024] = {0};
        if (strchr(r->name, ',') || strchr(r->name, '"')) {
            size_t j = 0;
            safe_name[j++] = '"';
            for (const char *p = r->name; *p && j < 1020; p++) {
                if (*p == '"') { safe_name[j++] = '"'; }
                safe_name[j++] = *p;
            }
            safe_name[j++] = '"';
        } else {
            strncpy(safe_name, r->name, sizeof(safe_name) - 1);
        }

        fprintf(f, "%s,%.1f,%s,%.0f,%s,%d,%.1f,%.1f%%,%.2f dB,%.4f%%,%d,"
                "%.2f dBFS,%.2f dBFS,%.1f%%,%.2f,%d,%d,%.4f%%,%.4f,%.2f,%s,%s,%s\n",
            safe_name,
            r->global_score, r->global_grade,
            r->m_bitrate.value, r->m_bitrate.bitrate.cbr_vbr ? r->m_bitrate.bitrate.cbr_vbr : "",
            r->sample_rate,
            r->m_cutoff.value, r->m_bandwidth.value,
            r->m_crest_factor.value,
            r->m_clipping.value, r->m_clipping.clipping.clips_count,
            r->m_clipping.clipping.max_dBFS,
            r->m_noise_floor.value,
            r->m_compression.value,
            r->duration, r->channels, r->bit_depth,
            r->p_dc_offset.dc_offset.percentage,
            r->p_phase.phase.correlation,
            r->p_loudness.value,
            r->extension,
            r->is_lossy ? "Oui" : "Non",
            r->error[0] ? r->error : "");
    }

    fclose(f);
    return true;
}

/* ─── Export JSON ─────────────────────────────────────────────────── */
bool export_json(const AnalysisResult *results, int count, const char *output_path)
{
    if (!results || count <= 0 || !output_path) return false;

    FILE *f = fopen(output_path, "w");
    if (!f) return false;

    fprintf(f, "[\n");

    for (int i = 0; i < count; i++) {
        const AnalysisResult *r = &results[i];

        fprintf(f, "  {\n");
        fprintf(f, "    \"file\": \"%s\",\n", r->file);
        fprintf(f, "    \"name\": \"%s\",\n", r->name);
        fprintf(f, "    \"global_score\": %.1f,\n", r->global_score);
        fprintf(f, "    \"global_grade\": \"%s\",\n", r->global_grade);
        fprintf(f, "    \"sample_rate\": %d,\n", r->sample_rate);
        fprintf(f, "    \"channels\": %d,\n", r->channels);
        fprintf(f, "    \"bit_depth\": %d,\n", r->bit_depth);
        fprintf(f, "    \"duration\": %.2f,\n", r->duration);
        fprintf(f, "    \"is_lossy\": %s,\n", r->is_lossy ? "true" : "false");
        fprintf(f, "    \"extension\": \"%s\",\n", r->extension);
        fprintf(f, "    \"metrics\": {\n");
        fprintf(f, "      \"bitrate\": {\"value\": %.0f, \"unit\": \"kbps\", \"score\": %.2f},\n",
                r->m_bitrate.value, r->m_bitrate.score);
        fprintf(f, "      \"sample_rate\": {\"value\": %d, \"unit\": \"Hz\", \"score\": %.2f},\n",
                r->sample_rate, r->m_sample_rate.score);
        fprintf(f, "      \"cutoff\": {\"value\": %.1f, \"unit\": \"Hz\", \"score\": %.2f},\n",
                r->m_cutoff.value, r->m_cutoff.score);
        fprintf(f, "      \"bandwidth\": {\"value\": %.1f, \"unit\": \"%%\", \"score\": %.2f},\n",
                r->m_bandwidth.value, r->m_bandwidth.score);
        fprintf(f, "      \"crest_factor\": {\"value\": %.2f, \"unit\": \"dB\", \"score\": %.2f},\n",
                r->m_crest_factor.value, r->m_crest_factor.score);
        fprintf(f, "      \"clipping\": {\"value\": %.4f, \"unit\": \"%%\", \"score\": %.2f, \"clips_count\": %d},\n",
                r->m_clipping.value, r->m_clipping.score, r->m_clipping.clipping.clips_count);
        fprintf(f, "      \"noise_floor\": {\"value\": %.2f, \"unit\": \"dBFS\", \"score\": %.2f},\n",
                r->m_noise_floor.value, r->m_noise_floor.score);
        fprintf(f, "      \"compression\": {\"value\": %.1f, \"unit\": \"%%\", \"score\": %.2f}\n",
                r->m_compression.value, r->m_compression.score);
        fprintf(f, "    },\n");
        fprintf(f, "    \"problems\": {\n");
        fprintf(f, "      \"dc_offset\": {\"percentage\": %.4f, \"severity\": \"%s\"},\n",
                r->p_dc_offset.dc_offset.percentage, r->p_dc_offset.dc_offset.severity);
        fprintf(f, "      \"phase\": {\"correlation\": %.4f, \"severity\": \"%s\"},\n",
                r->p_phase.phase.correlation, r->p_phase.phase.severity);
        fprintf(f, "      \"loudness\": {\"value\": %.2f, \"severity\": \"%s\"}\n",
                r->p_loudness.value, r->p_loudness.loudness.severity);
        fprintf(f, "    }\n");

        if (i < count - 1)
            fprintf(f, "  },\n");
        else
            fprintf(f, "  }\n");
    }

    fprintf(f, "]\n");
    fclose(f);
    return true;
}
