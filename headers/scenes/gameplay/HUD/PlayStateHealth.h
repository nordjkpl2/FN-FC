/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateHealth.h - vida, barra de vida e icones do PlayState.
 */
#pragma once
#ifndef PLAYSTATE_HEALTH_H
#define PLAYSTATE_HEALTH_H

#include "characters/Character.h"

/* Variacao de vida por evento (0-1). Fonte unica para PlayState e PlayStatePlayerInput. */
#define HEALTH_GAIN_HIT   0.0115f  /* acerto de nota (jogador ou botplay) */
#define HEALTH_DRAIN_OPP  0.006f   /* perda por nota do oponente (drain ligado) */
#define HEALTH_LOSS_MISS  0.02f    /* miss de nota ou ghost tap */

/* Multiplicadores da Psych (Health Gain/Loss Multiplier): ganho escala acertos e hold, perda escala misses,
   drain escala o drain do oponente. Ficam no restart; PlayState volta a 1x em musica nova. */
typedef enum { HEALTH_MULT_GAIN, HEALTH_MULT_LOSS, HEALTH_MULT_DRAIN, HEALTH_MULT_COUNT } HealthMult;
#define HEALTH_MULT_STEP 0.1f
#define HEALTH_MULT_MIN(which) ((which) == HEALTH_MULT_LOSS ? 0.5f : 0.0f)
#define HEALTH_MULT_MAX 5.0f
float PlayStateHealth_Mult(HealthMult which);
/* Limita a [min, max] e arredonda ao passo. Retorna 1 se mudou. */
char PlayStateHealth_SetMult(HealthMult which, float value);

/* Posicao e cores padrao da barra. Chamar uma vez ao criar a cena. */
/* top = 1 no downscroll: barra no topo, com o mesmo espacamento da base. */
/* mortal = 0: a vida nunca fica abaixo de 0 (imortal, ex.: botplay sem drain ou com drain). */
void PlayStateHealth_Init(char top, char mortal);

/* Y da barra (popup de rating usa). */
float PlayStateHealth_BarY(void);

/* Vida = 0.5 e icones sem bop. Chamar em todo Create, inclusive no restart. */
void PlayStateHealth_Reset(void);


/* Usa healthbar_colors dos personagens; sem cor no JSON, mantem a atual. */
void PlayStateHealth_SetCharacterColors(const Character* dad, const Character* bf);

/* Soma delta (positivo ou negativo). O topo e limitado a 1; abaixo de 0 = morte (so se mortal). */
void PlayStateHealth_Add(float delta);
/* Vida crua 0..1 (scripts Lua: health da Psych = 2x). Set respeita o limite de morte. */
float PlayStateHealth_Get(void);
void PlayStateHealth_Set(float value);
/* Ganho (delta > 0) ou perda do lado do BF (bfSide = 1) ou do oponente (bfSide = 0). No Co-Op a barra e a do BF:
   o lado do oponente mexe ao contrario (acerto do oponente tira vida do BF). Fora do Co-Op e igual a PlayStateHealth_Add. */
void PlayStateHealth_AddForSide(float delta, char bfSide);
/* Perda do drain do oponente (x multiplicador Drain): nunca leva a vida abaixo de 0 (nao mata). */
void PlayStateHealth_Drain(float delta);
/* Instakill on Miss: morte imediata (sem efeito se imortal). */
void PlayStateHealth_Kill(void);
char PlayStateHealth_IsDead(void);

/* Pulso dos icones: Bop() no beat, Update() uma vez por frame. */
void PlayStateHealth_Bop(void);
void PlayStateHealth_Update(float deltaTime);

/* X que centraliza um objeto de largura width na barra. */
float PlayStateHealth_CenterX(float width);

/* Desenha barra e icones (dad a esquerda, bf a direita). */
void PlayStateHealth_Draw(Texture2D dadIcon, Texture2D bfIcon);

/* Evento "Health Bar": esconde ou mostra barra e icones (a vida continua contando). */
void PlayStateHealth_SetVisible(bool visible);

/* Ajustes dos scripts Lua no HUD (setProperty("healthBar.angle"...)). Reset = identidade (sem efeito).
   x/y: barra e icones = posicao da Psych (healthBar = area interna; icone = quadro 150x150);
   textos = deslocamento do layout padrao. origin em unidades da Psych (icone 150x150). */
typedef enum { HUD_X_BAR, HUD_X_ICON_P1, HUD_X_ICON_P2, HUD_X_SCORE, HUD_X_TIMEBAR, HUD_X_TIMETXT, HUD_X_COUNT } HudXformItem;
typedef struct {
    float x, y, angle, alpha, scaleX, scaleY, originX, originY;
    Color color;
    char posX, posY, originSet, flipX, hidden;
} HudXform;
HudXform* PlayStateHealth_Xform(HudXformItem item);
/* healthBarBG (inner = 0) ou healthBar (inner = 1) com o x/y do script, sem rotacao/escala */
Rectangle PlayStateHealth_BarRect(char inner);
/* canto do icone (quadro 150x150 da Psych) no ultimo frame desenhado; p1 = icone do BF */
Vector2 PlayStateHealth_IconPos(char p1);
float PlayStateHealth_IconBop(void);
/* tinta com alpha do item (WHITE = padrao); 0 se escondido */
Color PlayStateHealth_XformTint(HudXformItem item);

#endif /* PLAYSTATE_HEALTH_H */
