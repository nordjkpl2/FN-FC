/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * ExtraCharScript.h - leitor (sem VM) do script de personagem extra do ItsCapp
 * ("script by ItsCapp", data/<musica>/<nome>.lua): um sprite animado que canta junto.
 *
 * Dois modelos: o antigo (name_of_notetype, addLuaSprite(tag, foreground), canta nos dois lados)
 * e o novo (charNote, teamplay, playableCharacter, setObjectOrder(tag, layer)).
 * Le as variaveis do topo do arquivo e os addAnimationByPrefix(name_of_character, ...).
 */
#pragma once
#ifndef EXTRA_CHAR_SCRIPT_H
#define EXTRA_CHAR_SCRIPT_H

#define EXTRACHAR_ANIMS 16
#define EXTRACHAR_NAME 64

/* Offsets por papel: idle, sing L/D/U/R, miss L/D/U/R, alt L/D/U/R. */
enum { EXOFF_IDLE = 0, EXOFF_SING = 1, EXOFF_MISS = 5, EXOFF_ALT = 9, EXOFF_COUNT = 13 };

typedef struct {
    char name[24];                 /* idle, singLEFT, singLEFT-alt, singLEFTmiss... */
    char prefix[EXTRACHAR_NAME];   /* prefixo no .xml */
    float fps;
    char loop;
} ExtraCharAnim;

typedef struct {
    char tag[EXTRACHAR_NAME];      /* name_of_character: tag do sprite (eventos usam esse nome) */
    char image[EXTRACHAR_NAME];    /* name_of_character_xml: images/characters/<image>.png/.xml */
    float x, y, scaleX, scaleY;
    char legacy;                   /* modelo antigo */
    char flipX;
    char invisible;                /* comeca com alpha 0 */
    char front;                    /* antigo: addLuaSprite(tag, foreground) */
    char playable;                 /* novo: canta no goodNoteHit (lado do BF) */
    char teamplay;                 /* novo: canta todas as notas do lado */
    char useIdle;                  /* novo: false = danceLeft/danceRight (nao suportado: fica parado) */
    int layer;                     /* novo: setObjectOrder(tag, layer) */
    char noteTypes[2][48];         /* charNote/charNote2 ou name_of_notetype/name_of_notetype2 ("" = nenhum) */
    char altTypes[2][48];          /* altCharNote/altCharNote2 */
    float offsets[EXOFF_COUNT][2];
    ExtraCharAnim anims[EXTRACHAR_ANIMS];
    int animCount;
} ExtraCharScript;

/* 1 se text e o script do modelo (e preenche out, que pode ser NULL so para detectar). */
char ExtraCharScript_Parse(const char* text, ExtraCharScript* out);

/* Papel do offset de uma animacao do script (EXOFF_*); -1 = sem offset proprio. */
int ExtraCharScript_OffsetRole(const char* animName);

#endif /* EXTRA_CHAR_SCRIPT_H */
