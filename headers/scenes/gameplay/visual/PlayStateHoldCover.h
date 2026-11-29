/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateHoldCover.h - Note Style Vanilla: brilho no receptor enquanto um sustain e segurado (hold cover do FNF).
 *
 * Um cover por lado e coluna. Os eventos de hold chamam _Hold todo frame; _Update decide o fim
 * (sustain completo = estouro holdCoverEnd; soltou antes = some).
 */
#pragma once
#ifndef PLAYSTATE_HOLDCOVER_H
#define PLAYSTATE_HOLDCOVER_H

/* Cor das colunas (ajuste HSB) + atlas e shader uma vez, so com Note Style Vanilla. Chamar no Create, depois da skin. */
void PlayStateHoldCover_Load(void);

/* Desliga todos os covers. Chamar em todo Create. */
void PlayStateHoldCover_Reset(void);

/* Sustain segurado neste frame na coluna (0..3) do lado bfSide. endTime = fim do sustain (s);
   burst = toca o estouro final se o sustain terminar inteiro. */
void PlayStateHoldCover_Hold(int lane, char bfSide, float endTime, char burst);

/* Fecha os covers que nao foram segurados neste frame. Chamar no Update, depois do NoteSpawn_Update. */
void PlayStateHoldCover_Update(float time, char paused);

/* Anima e desenha. Chamar depois das notas (o brilho fica por cima do sustain). */
void PlayStateHoldCover_Draw(float deltaTime);

#endif /* PLAYSTATE_HOLDCOVER_H */
