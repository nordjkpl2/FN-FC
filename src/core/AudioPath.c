/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * AudioPath.c - acha o arquivo de audio em qualquer formato aceito (ogg preferido).
 */

#include "core/AudioPath.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "core/Log.h"

static const char* const exts[AUDIOPATH_EXT_COUNT] = {"ogg", "mp3", "wav", "flac"};

const char* AudioPath_Ext(int i) {
    return (i >= 0 && i < AUDIOPATH_EXT_COUNT) ? exts[i] : NULL;
}

static bool ExtIs(const char* a, const char* ext) {
    while (*a != '\0' && tolower((unsigned char)*a) == *ext) { a++; ext++; }
    return *a == '\0' && *ext == '\0';
}

/* Tamanho de path sem a extensao de audio (strlen se nao tiver uma). */
static size_t StemLen(const char* path) {
    const char* dot = strrchr(path, '.');
    if (dot != NULL && strpbrk(dot, "/\\") == NULL)
        for (int i = 0; i < AUDIOPATH_EXT_COUNT; i++)
            if (ExtIs(dot + 1, exts[i])) return (size_t)(dot - path);
    return strlen(path);
}

bool AudioPath_HasExt(const char* path) {
    return path != NULL && path[StemLen(path)] != '\0';
}

static bool IsFile(const char* p) {
    struct stat st;
    return stat(p, &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG;
}

bool AudioPath_Resolve(const char* restrict path, char* restrict out, size_t cap) {
    if (out == NULL || cap == 0u) return false;
    out[0] = '\0';
    if (path == NULL || path[0] == '\0') return false;

    const int stem = (int)StemLen(path);
    for (int i = 0; i < AUDIOPATH_EXT_COUNT; i++) {
        const int w = snprintf(out, cap, "%.*s.%s", stem, path, exts[i]);
        if (w > 0 && (size_t)w < cap && IsFile(out)) return true;
    }
    out[0] = '\0';
    return false;
}

Sound AudioPath_LoadSound(const char* path) {
    char p[512];
    if (AudioPath_Resolve(path, p, sizeof(p))) return LoadSound(p);
    Log_WarnF("Audio nao encontrado (ogg/mp3/wav/flac): %s", path);
    return (Sound){0};
}

Music AudioPath_LoadMusic(const char* path) {
    char p[512];
    if (AudioPath_Resolve(path, p, sizeof(p))) return LoadMusicStream(p);
    Log_WarnF("Audio nao encontrado (ogg/mp3/wav/flac): %s", path);
    return (Music){0};
}
