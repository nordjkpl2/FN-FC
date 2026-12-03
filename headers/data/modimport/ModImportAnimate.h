/*
 * Friday Night Funkin' C Engine
 * (c) 2026 nordjkpl
 *
 * ModImportAnimate.h - Personagem em atlas do Adobe Animate (flxanimate da Psych) assado no import.
 */
#pragma once
#ifndef MODIMPORT_ANIMATE_H
#define MODIMPORT_ANIMATE_H

#include "data/modimport/ModImportInternal.h"

/* Pasta do atlas (com Animation.json): <imageRoot>/<imagePath>, senao <imageRoot>/characters/<base>. */
int MI_FindAnimateAtlas(const char *imageRoot, const char *imagePath, char out[MI_PATH_MAX]);

/* Desenha na CPU os frames das animacoes do personagem (simbolo pelo nome, ou label da timeline
 * principal; indices valem) e grava pngPath + animsetPath comuns. So CPU: roda em worker. 1 = ok. */
int MI_BakeAnimateAtlas(const MI_CharInfo *info, const char *atlasDir,
                        const char *pngPath, const char *animsetPath);

#endif /* MODIMPORT_ANIMATE_H */
