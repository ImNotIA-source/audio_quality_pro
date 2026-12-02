/*
 * utils.c — Utilitaires généraux
 */

#include "audio_quality.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <windows.h>

/* Copie en minuscules */
char *strilower(char *dst, const char *src, size_t dst_size)
{
    size_t i;
    if (dst_size == 0) return dst;
    for (i = 0; i < dst_size - 1 && src[i]; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
    return dst;
}

/* ─── Vérifier si extension est lossy ──────────────────────────────── */
bool is_lossy_extension(const char *ext)
{
    for (size_t i = 0; i < AQP_LOSSY_COUNT; i++) {
        if (_stricmp(ext, AQP_LOSSY_EXTS[i]) == 0)
            return true;
    }
    return false;
}

/* ─── Tronquer un chemin ──────────────────────────────────────────── */
void truncate_path(char *buf, size_t size, const char *path)
{
    if (size == 0) return;
    strncpy(buf, path, size - 1);
    buf[size - 1] = '\0';
}

/* ─── Collecte récursive de fichiers audio ─────────────────────────── */
static int g_file_count = 0;

static void collect_dir(const char *dirpath, char results[MAX_FILES][MAX_PATH_LEN])
{
    char search_path[MAX_PATH_LEN + 16];
    WIN32_FIND_DATAA ffd;
    HANDLE hFind;
    size_t dir_len;

    if (g_file_count >= MAX_FILES) return;

    dir_len = strlen(dirpath);
    if (dir_len >= MAX_PATH_LEN) return;

    /* Chercher tous les fichiers */
    snprintf(search_path, sizeof(search_path), "%s\\*", dirpath);
    hFind = FindFirstFileA(search_path, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            /* Récursif dans les sous-dossiers (sauf . et ..) */
            if (ffd.cFileName[0] != '.') {
                char subdir[MAX_PATH_LEN + 16];
                snprintf(subdir, sizeof(subdir), "%s\\%s", dirpath, ffd.cFileName);
                collect_dir(subdir, results);
            }
        } else {
            /* Vérifier extension */
            const char *ext = strrchr(ffd.cFileName, '.');
            if (ext) {
                char lower_ext[16];
                strilower(lower_ext, ext, sizeof(lower_ext));
                for (int i = 0; i < AQP_EXTENSIONS_COUNT; i++) {
                    if (_stricmp(lower_ext, AQP_EXTENSIONS[i]) == 0) {
                        char fullpath[MAX_PATH_LEN];
                        snprintf(fullpath, sizeof(fullpath), "%s\\%s", dirpath, ffd.cFileName);
                        if (g_file_count < MAX_FILES) {
                            strncpy(results[g_file_count], fullpath, MAX_PATH_LEN - 1);
                            results[g_file_count][MAX_PATH_LEN - 1] = '\0';
                            g_file_count++;
                        }
                        break;
                    }
                }
            }
        }
    } while (FindNextFileA(hFind, &ffd) != 0 && g_file_count < MAX_FILES);

    FindClose(hFind);
}

int collect_files(const char *path, char results[MAX_FILES][MAX_PATH_LEN])
{
    g_file_count = 0;
    char lower_ext[16] = {0};

    /* Vérifier si c'est un fichier ou un dossier.
       NB : API W — 'path' est UTF-8, les APIs 'A' (CP_ACP) échoueraient sur
       les chemins accentués (ex. « à »). */
    wchar_t wpath[MAX_PATH_LEN];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH_LEN) <= 0)
        return 0;
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return 0;

    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        collect_dir(path, results);
    } else {
        /* Fichier unique — vérifier extension */
        const char *ext = strrchr(path, '.');
        if (ext) {
            strilower(lower_ext, ext, sizeof(lower_ext));
            for (int i = 0; i < AQP_EXTENSIONS_COUNT; i++) {
                if (_stricmp(lower_ext, AQP_EXTENSIONS[i]) == 0) {
                    strncpy(results[0], path, MAX_PATH_LEN - 1);
                    results[0][MAX_PATH_LEN - 1] = '\0';
                    g_file_count = 1;
                    break;
                }
            }
        }
    }

    return g_file_count;
}