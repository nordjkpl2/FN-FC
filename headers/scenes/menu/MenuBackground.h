/*
 * MenuBackground.h - fundo espacial compartilhado pelas telas de menu (nebulosa + estrelas),
 * gerado uma vez por shader numa textura 1280x720.
 */
#pragma once
#ifndef MENUBACKGROUND_H
#define MENUBACKGROUND_H

#include "raylib.h"

/* Gera a textura (fora de BeginDrawing/BeginTextureMode). Chamada no inicio do jogo. */
void MenuBackground_Init(void);

/* Textura do fundo. Gera na primeira chamada se Init nao rodou e fica residente ate MenuBackground_Free.
 * Quem recebe NAO deve chamar UnloadTexture: a textura e de todas as cenas de menu. */
Texture2D MenuBackground_Get(void);

/* Libera a textura da GPU. Chamada so no encerramento do jogo (AllScenes_DestroyGame). */
void MenuBackground_Free(void);

#endif
