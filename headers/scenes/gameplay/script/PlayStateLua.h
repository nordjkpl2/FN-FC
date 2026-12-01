/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLua.h - scripts Lua da Psych/JS Engine na gameplay (VM Lua 5.4, lib/lua54).
 *
 * Um lua_State por script, como na Psych. A VM so existe se a musica tiver scripts:
 * <songDir>/<x>.lua, <mod>/scripts/<x>.lua, stage .lua, custom_events/<nome>.lua (so eventos que o C
 * nao trata) e custom_notetypes/<tipo>.lua dos tipos usados no chart.
 * Custo por frame: tweens/timers ativos + onUpdate dos scripts que o definem (mascara de callbacks).
 */
#pragma once
#ifndef PLAYSTATE_LUA_H
#define PLAYSTATE_LUA_H

#include <stddef.h>
#include "logic/notes/Note.h"
#include "data/song/Song.h"

/* Acha e compila os scripts (sem rodar). Retorna 1 se o stage .lua vai rodar na VM
 * (o PlayStateStage nao deve ler o .lua dele, so o .json). */
char PlayStateLua_Load(const Song* song, const char* songDir, const char* stageName);
char PlayStateLua_Active(void);
/* Roda os chunks + onCreate (depois de personagens, stage .json e notas). */
void PlayStateLua_Create(void);
void PlayStateLua_CreatePost(void);
/* setProperty('skipCountdown', true) num script: a musica comeca sem contagem. */
char PlayStateLua_SkipCountdown(void);
/* Sprites do mundo atras dos personagens (ordem do setObjectOrder dos personagens extras). */
int PlayStateLua_WorldBackCount(void);
int PlayStateLua_WorldFrontCount(void);
/* Restart: fecha e roda os scripts de novo (texturas ficam no cache). */
void PlayStateLua_Restart(void);
void PlayStateLua_Unload(void);

/* Frame (sem pausa/morte): tweens, timers e onUpdate / onUpdatePost. */
void PlayStateLua_Update(float dt);
void PlayStateLua_UpdatePost(float dt);

/* Ritmo e jogo. */
void PlayStateLua_Beat(int beat);
void PlayStateLua_Step(int step);
void PlayStateLua_SeekSteps(int from, int to);   /* seek para frente: repassa os steps (from, to] */
void PlayStateLua_Section(int section, char mustHit);
void PlayStateLua_Countdown(int counter);
void PlayStateLua_NoteHit(const Note* note);            /* goodNoteHit (mustHit) / opponentNoteHit */
void PlayStateLua_NoteMiss(int lane, const Note* note); /* note NULL = noteMissPress (ghost tap) */
void PlayStateLua_Event(const char* name, const char* v1, const char* v2);
char PlayStateLua_HandlesEvent(const char* name);       /* algum script trata (onEvent com o nome) */
/* Evento Set Property com variavel que o C nao conhece: "true"/"false"/numero/texto. */
void PlayStateLua_SetProperty(const char* path, const char* value);
void PlayStateLua_MoveCamera(char bf);
void PlayStateLua_GameOver(void);                       /* onGameOver + onGameOverStart */
void PlayStateLua_GameOverConfirm(char retry);          /* 1 = retry, 0 = saiu */

/* Pausa: 0 se algum script devolveu Function_Stop no onPause (nao abre). */
char PlayStateLua_Pause(void);
void PlayStateLua_Resume(void);
/* Teclas do jogador (sem botplay): pre = antes do input (onKeyPressPre/onKeyReleasePre);
 * depois: onGhostTap (hit[i] == 0, sem miss), onKeyPress, onKeyRelease. So custa se algum script define. */
void PlayStateLua_Keys(char pre, const char* hit);
/* Fim da musica: 1 = pode sair. onEndSong com Function_Stop segura ate endSong()/startVideo()/startDialogue(). */
char PlayStateLua_EndSong(void);
/* Pedido de script (endSong/restartSong/exitSong): le e zera. */
enum { PLAYSTATE_LUA_REQ_NONE = 0, PLAYSTATE_LUA_REQ_END, PLAYSTATE_LUA_REQ_RESTART, PLAYSTATE_LUA_REQ_EXIT,
       PLAYSTATE_LUA_REQ_LOADSONG };
int PlayStateLua_TakeRequest(void);
/* loadSong(nome, dificuldade): nome da musica; retorna a dificuldade (-1 = a atual). */
int PlayStateLua_TakeLoadSong(char* name, size_t cap);
/* onStartCountdown com Function_Stop: contagem parada (jogo espera) ate startCountdown/startDialogue. */
char PlayStateLua_CountdownHeld(void);
/* isStoryMode / seenCutscene dos scripts (antes do Load). O restart marca seenCutscene. */
void PlayStateLua_SetStory(char story, char seen);
/* startDialogue: o PlayState abre a caixa (1 = abriu). No fim, PlayStateLua_DialogueDone (contagem ou fim). */
void PlayStateLua_SetDialogueHook(char (*open)(const char* path));
void PlayStateLua_DialogueDone(void);
/* Algum script chama startDialogue(): o dialogo automatico do Story Mode fica com ele. */
char PlayStateLua_ScriptDialogue(void);
/* openCustomSubstate(nome, true): jogo parado, so os callbacks do substate rodam. */
char PlayStateLua_SubstateFrozen(void);
void PlayStateLua_SubstateUpdate(float dt);
/* Dialogo da musica: onNextDialogue (skip 0) / onSkipDialogue (skip 1). */
void PlayStateLua_Dialogue(char skip, int count);

/* Desenho: mundo (camera de jogo aberta), HUD (camera HUD aberta), camOther (sem camera). */
/* sprites do camGame na ordem do PlayState.members: 0 = antes da GF, 1 = GF..dad, 2 = dad..BF, 3 = depois do BF */
void PlayStateLua_DrawWorld(int slot);
void PlayStateLua_DrawHud(char front);
void PlayStateLua_DrawOther(void);
/* createCamera/addCamera: 1 = entre camGame e camHUD, 2 = entre camHUD e camOther, 3 = por cima. */
void PlayStateLua_DrawCams(int layer);
/* camGame.setFilters (runHaxeCode): o mundo vai para um alvo proprio e volta com os shaders. */
char PlayStateLua_BeginWorldFilters(void);
void PlayStateLua_EndWorldFilters(void);
char PlayStateLua_BeginHudFilters(void);   /* camHUD.setFilters: idem para o HUD */
void PlayStateLua_EndHudFilters(void);

#endif /* PLAYSTATE_LUA_H */
