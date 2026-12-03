/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateNoteAtlas.h - atlas das cores de lane da skin de nota.
 *
 * Gera, uma vez por musica, a skin recolorida das 4 lanes lado a lado numa textura so.
 * As notas passam a desenhar com a mesma textura, sem shader por nota: o lote de desenho
 * fica unico. Sem cor customizada (todas as lanes brancas) ou se a skin nao cabe, nao ha
 * atlas e a gameplay usa o caminho com shader.
 */
#pragma once
#ifndef PLAYSTATE_NOTEATLAS_H
#define PLAYSTATE_NOTEATLAS_H

#include <stdbool.h>
#include "Render.h"

/* Cor de uma coluna: offset HSB (skin colorida) ou paleta RGB (skin mascara da Psych 0.7+). */
typedef struct {
    Vector3 shift;     /* HSB: x = matiz/360, y = saturacao/100, z = brilho/100 (somados) */
    Vector3 rgb[3];    /* paleta 0..1: cor dos canais R, G e B (pixel = min(r*R + g*G + b*B, 1)) */
    bool palette;      /* true = rgb[]; false = shift */
} NoteRecolor;

/* Shift (0,0,0) sem paleta = skin original. Paleta nunca e identidade (a mascara crua e vermelha). */
bool NoteRecolor_IsIdentity(const NoteRecolor* c);
bool NoteRecolor_Equal(const NoteRecolor* a, const NoteRecolor* b);
/* Cor da coluna na skin atual (Note_ColorMode): offset HSB, paleta ou nada. */
NoteRecolor NoteRecolor_Lane(int lane);
/* Paleta da coluna (GameData_LanePalette) com os canais de `set` (bit c) trocados por rgb[c] (0xRRGGBB). */
NoteRecolor NoteRecolor_Palette(int lane, const unsigned rgb[3], unsigned set);

/* Monta o atlas a partir da skin base com a cor de cada lane. false = sem atlas. */
bool NoteAtlas_Build(const RayAnimationHandler* base, const NoteRecolor lanes[4]);

/* Conjunto de animacao da variante da lane (mesmos indices da skin base). NULL sem atlas. */
const RayAnimationHandler* NoteAtlas_Lane(int lane);

void NoteAtlas_Free(void);

#endif
