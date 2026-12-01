#pragma once
#ifndef AUDIOPATH_H
#define AUDIOPATH_H

#include <stdbool.h>
#include <stddef.h>
#include "raylib.h"

/* Formatos de audio aceitos, na ordem de preferencia: ogg, mp3, wav, flac. */
#define AUDIOPATH_EXT_COUNT 4
/* Extensao i (sem ponto); fora da faixa = NULL. */
const char* AudioPath_Ext(int i);

/* true se path termina numa extensao de audio aceita (maiuscula ou minuscula). */
bool AudioPath_HasExt(const char* path);

/* path = audio com ou sem extensao ("songs/x/Inst", "sounds/a.ogg"). Procura na mesma pasta
 * o primeiro que existe em ogg, mp3, wav, flac: com mais de um, ganha o ogg.
 * Sem raylib (stat): seguro em outra thread. true com o caminho em out. */
bool AudioPath_Resolve(const char* restrict path, char* restrict out, size_t cap);

/* LoadSound/LoadMusicStream passando por AudioPath_Resolve (pedir x.ogg acha x.mp3).
 * Nao achou = {0} e aviso no log. */
Sound AudioPath_LoadSound(const char* path);
Music AudioPath_LoadMusic(const char* path);

#endif /* AUDIOPATH_H */
