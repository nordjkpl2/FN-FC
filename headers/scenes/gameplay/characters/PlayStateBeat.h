/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateBeat.h - relogio da musica do PlayState: contagem, passos, batida, secoes e idle.
 *
 * O tempo (songBeat.time) e a fonte de tempo da cena: negativo durante a contagem.
 */
#pragma once
#ifndef PLAYSTATE_BEAT_H
#define PLAYSTATE_BEAT_H

#include "data/song/Song.h"

/* Zera passos e secao, cria a batida com o instrumental, agenda a contagem e posiciona a camera.
   Chamar em todo Create e no restart, depois de carregar a musica e os personagens. */
void PlayStateBeat_Start(const Song* song);

/* Uma vez por frame, com a musica tocando: dispara passos e batidas. */
void PlayStateBeat_Update(void);

/* Seek: posiciona passo, secao, bpm, camera e songBeat.time em t (segundos, >= 0). Notas ficam com PlayStateNoteSpawn_SeekTo. */
void PlayStateBeat_SeekTo(double t);

/* songBeat.time (segundos desde o inicio da musica; negativo na contagem). */
double PlayStateBeat_Time(void);
/* Duracao de um step em segundos (60 / bpm / 4). */
double PlayStateBeat_StepCrochet(void);

/* 1 = BF canta na secao atual (mustHit), 0 = Dad. Usado pelo Hidden Notes (Alternate). */
char PlayStateBeat_SingerIsBf(void);

/* Contagem regressiva ativa (songBeat.time < 0). */
char PlayStateBeat_InCountdown(void);
/* skipCountdown dos scripts: o relogio vai direto para 0 (sem 3, 2, 1, vai). */
void PlayStateBeat_SkipCountdown(void);

/* Avanca a contagem e anima o texto/GF da intro. Chamar so com InCountdown. */
void PlayStateBeat_Countdown(float deltaTime);

/* Volta oponente e BF ao idle quando o canto termina. Chamar fora da pausa. */
void PlayStateBeat_UpdateIdle(float deltaTime);

#endif /* PLAYSTATE_BEAT_H */
