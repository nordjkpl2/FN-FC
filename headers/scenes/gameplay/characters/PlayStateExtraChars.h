/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateExtraChars.h - personagens extras dos scripts da musica no modelo do ItsCapp
 * (logic/stage/ExtraCharScript): sprite animado que canta notas do tipo dele (ou todas, teamplay),
 * idle a cada 2 batidas e alpha pelo evento ChangeSecondaryCharacter.
 */
#pragma once
#ifndef PLAYSTATE_EXTRA_CHARS_H
#define PLAYSTATE_EXTRA_CHARS_H

#include "Render.h"
#include "logic/notes/Note.h"

/* Onde desenhar, na ordem do mundo. */
enum {
    EXTRA_SLOT_BEHIND_STAGE = 0,   /* antes do stage de tras */
    EXTRA_SLOT_BEHIND_CHARS,       /* depois do stage de tras, antes da GF */
    EXTRA_SLOT_AFTER_GF,
    EXTRA_SLOT_AFTER_DAD,
    EXTRA_SLOT_AFTER_BF,           /* antes do stage da frente */
    EXTRA_SLOT_FRONT               /* depois do stage da frente */
};

/* Le os .lua de songDir (ordem alfabetica, como a Psych) e carrega os sprites. stageBack/stageFront =
 * sprites do stage atras/na frente; luaBack = sprites que os custom_events poem atras dos personagens
 * no onCreate (a ordem do setObjectOrder conta com eles). Chamar depois do stage. */
void PlayStateExtraChars_Load(const char* songDir, int stageBack, int stageFront, int luaBack);
void PlayStateExtraChars_Unload(void);
/* Restart/seek: alpha inicial e idle. */
void PlayStateExtraChars_Reset(void);

/* opponentNoteHit (side 0) / goodNoteHit (side 1). Hold = pedaco de sustain: so segura a pose. */
void PlayStateExtraChars_NoteHit(int side, const Note* note);
void PlayStateExtraChars_NoteHold(int side, const Note* note);
void PlayStateExtraChars_Beat(int beat);
/* onCountdownTick: 0..3 = 3, 2, 1, go; 4 = comeco da musica. */
void PlayStateExtraChars_Countdown(int counter);

/* setPropertyLuaSprite(tag, 'alpha', a). Tag desconhecida (ex.: "empty") nao faz nada. */
void PlayStateExtraChars_SetAlpha(const char* tag, float alpha);
char PlayStateExtraChars_Has(const char* tag);

void PlayStateExtraChars_Step(void);
/* silhouette != NULL: desenha com essa cor (BnW bg). Dentro da camera de jogo. */
void PlayStateExtraChars_Draw(int slot, const Color* silhouette);

#endif /* PLAYSTATE_EXTRA_CHARS_H */
