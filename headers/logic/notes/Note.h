/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl - Note.h Optimized, outd day19 of10 2026 */
#pragma once
#ifndef NOTE_H
#define NOTE_H

#include <stdint.h>
#include "Render.h"
#include "data/song/Song.h"

typedef struct {
    RayAnimatedObject object;
    int id;
} StrumNote;

/* 12 bytes: os flags ficam em bits (0/1) e a lane (-1..3) cabe em int8. */
typedef struct {
    float time;
    float length;
    int8_t id;                          /* lane 0..3, -1 = invalida */
    unsigned char mustHit : 1;
    unsigned char pressed : 1;
    unsigned char missed : 1;
    unsigned char sectionMustHit : 1;   /* quem canta na secao desta nota (mustHit da secao); usado por Hidden Notes */
    unsigned char gfSection : 1;        /* DATANOTE_GF: a GF canta */
    unsigned char altSection : 1;       /* DATANOTE_ALT: canta com -alt */
    unsigned char skipped : 1;          /* tipo ignorado (ex.: Hurt Note) que passou sem apertar: resolvida, sem miss */
    uint8_t type;                       /* tipo de nota (logic/notes/NoteTypes.h) */
} Note;

/* // * Animações */
void StrumNote_Load(StrumNote* note, int id);
int StrumNote_IdleAnimation(int id);
int StrumNote_PressAnimation(int id);
int StrumNote_ConfirmAnimation(int id);

void Note_Load(Note* note, DataNote* dataNote);
void Note_SetCurrentSkin(const RayAnimationHandler* skin);
const RayAnimationHandler* Note_GetCurrentSkin(void);
/* Como a cor das colunas entra na skin atual. */
typedef enum {
    NOTE_COLOR_NONE,   /* skin de mod colorida (ou mascara com disableNoteRGB): desenha crua */
    NOTE_COLOR_HSB,    /* skin padrao colorida: offset HSB das colunas (laneHSB) */
    NOTE_COLOR_RGB,    /* skin mascara da Psych 0.7+: paleta RGB das colunas (+ laneHSB por cima) */
} NoteColorMode;
NoteColorMode Note_ColorMode(void);
/* Psych 'disableNoteRGB' do chart. Note_SetCurrentSkin volta a false. */
void Note_SetRgbDisabled(bool disabled);
bool Note_RgbDisabled(void);

void Note_SetWindow(float w);

/* // * Hit/miss: a janela vem de Note_SetWindow (PlayState escolhe pela dificuldade) */
char Note_CanBeHit(Note* note, float time);
char Note_TooEarly(Note* note, float time);
char Note_TooLate(Note* note, float time);
char Note_ShouldHold(Note* note, float time); 

int Note_Animation(int id);
int Note_TrailAnimation(int id);
int Note_EndAnimation(int id);

#endif