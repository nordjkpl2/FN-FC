/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
#pragma once
#ifndef NOTESKINCACHE_H
#define NOTESKINCACHE_H

#include <stdbool.h>
#include "Render.h"

/* Skin padrao (carrega no primeiro uso) e skins de mod (cache por nome, max 16). */
RayAnimationHandler Cache_GetNoteAnimations(void);
RayAnimationHandler* Cache_GetDefaultNoteSkinPtr(void);
/* Ponteiro estavel (slot do cache) da skin; skin vazia/inexistente = skin padrao. Use com Note_SetCurrentSkin. */
RayAnimationHandler* Cache_GetNoteSkinPtr(const char* skinName, const char* songDir);
/* Skin mascara da Psych 0.7+ (cor vem da paleta RGB)? Analisa os pixels na 1a consulta e guarda.
   Acha a skin do cache pela textura (vale para copias do handler). Fora do cache = false. */
bool Cache_NoteSkinIsRgb(const RayAnimationHandler* skin);

/* Zera o cache (chamado no inicio do jogo). */
void NoteSkinCache_Reset(void);
/* Libera a skin padrao e todas as skins de mod (chamado no fim do jogo). */
void NoteSkinCache_Free(void);

#endif
