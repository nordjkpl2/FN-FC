/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateEventsInGameplay.h - eventos do events.json tocados no PlayState (ex.: Fade In / Fade Out / Show Image).
 *
 * Formato Psych: {"events": [[tempo_ms, [[nome, v1, v2, v3, s1]]]]} (tambem {"song": {"events": ...}},
 * "events" dentro do chart e notas legadas de casa -1; ver data/song/SongEvents.h).
 * Fade In: tela preta -> imagem. v1 = duracao (ms), v2 = alpha final (%).
 * Fade Out: imagem -> tela preta. v1 = duracao (ms), v2 = alpha final (%).
 * Show Image: mostra images/<s1>.png. v1 = x, v2 = y (px a partir do centro da tela, 0,0 = centralizado),
 *             v3 = escala (%). Fica visivel ate o proximo Show Image ou Hide Image.
 * Hide Image: esconde a imagem atual. Sem valores.
 * Change Character: v1 = alvo (0 = oponente, 1 = BF, 2 = GF); s1 = nome do personagem (pasta do mod/assets).
 *                   Formato Psych [nome, alvo, personagem] (alvo bf/dad/gf ou 0 = BF, 1 = oponente, 2 = GF) tambem vale.
 * Letterbox: barras pretas em cima e embaixo. v1 = duracao da animacao (ms), v2 = altura de cada barra (% da tela; 0 tira).
 * Music Credit: disco de vinil grande com o titulo da musica (nome da pasta) e o criador. v1 = duracao (ms), s1 = nome do criador.
 *
 * Eventos padrao da Psych (v1/v2 em texto, como na Psych): Hey!, Set GF Speed, Add Camera Zoom, Play Animation,
 * Camera Follow Pos, Alt Idle Animation, Screen Shake, Change Scroll Speed, Set Property (subconjunto), Play Sound.
 * Do JS Engine: Flash Camera, Set Camera Zoom (alias Set Cam Zoom), Credits Popup, Camera Bopping.
 * custom_events D&B (dnb-renullified) em C: vinhetas (cyrillVig, redVig, vignette1..6, blue...; imagem em camOther,
 * v2 = segundos ate sumir), Cinematics, CameraZoom, Black screen, Flash Camera But Black, ScreenStuff/ScreenStuff2. Eventos de stage da Psych
 * (Philly Glow, Kill Henchmen...) sao ignorados; nomes desconhecidos geram um aviso no log ao carregar.
 */
#pragma once
#ifndef PLAYSTATE_EVENTS_IN_GAMEPLAY_H
#define PLAYSTATE_EVENTS_IN_GAMEPLAY_H
#include "raylib.h"

/* Tipos conhecidos pelo engine. Fonte unica: o editor de chart lista estes mesmos nomes no picker. */
typedef struct {
    const char* name;
    const char* description;
    int defaultDurMs;      /* v1 padrao */
    int defaultAlphaPct;   /* v2 padrao */
    int defaultScalePct;   /* v3 padrao (0 = tipo sem v3) */
    const char* label1;    /* rotulo do campo v1 no editor */
    const char* label2;    /* rotulo do campo v2 no editor */
    const char* label3;    /* rotulo do campo v3 no editor (NULL = sem v3) */
    char usesImage;        /* 1 = tem campo de texto com o nome da imagem (s1) */
    char usesShader;       /* 1 = evento de shader de tela: v1 = intensidade %, v2 = animacao % (0 = estatico) */
    char usesChar;         /* 1 = troca de personagem: v1 = alvo (0 = oponente, 1 = BF, 2 = GF), s1 = nome do personagem */
    char usesText;         /* 1 = so texto livre em s1 (ex.: nome do criador); sem v2 */
    char textValues;       /* 1 = estilo Psych: v1 e v2 sao texto livre (vazio = padrao do evento), sem v3/s1 */
    const char* hint1;     /* textValues: exemplo mostrado no campo vazio */
    const char* hint2;
} PlayStateEventType;

extern const PlayStateEventType playStateEventTypes[];
extern const int playStateEventTypeCount;

/* Liga/desliga o shader de tela de um evento "Shader ..." (usado pelo play e pelo preview do editor).
 * intensityPct 0..100; animPct 0 = estatico, 100 = velocidade normal. */
void PlayStateEvents_ApplyShader(const char* name, double intensityPct, double animPct);

/* Le <songDir>/events.json, os eventos do chart (diff "" = padrao) e carrega imagens/sons usados.
 * Chamar no Create, depois de saber a pasta. */
void PlayStateEvents_Load(const char* songDir, const char* diff);

/* fn(alvo 0/1/2, nome) para cada Change Character carregado (pre-carga dos personagens). */
void PlayStateEvents_ForEachCharChange(void (*fn)(int target, const char* name));

/* Sprites que os custom_events da musica poem atras dos personagens no onCreate (Cinematics: 2).
 * A ordem do setObjectOrder dos personagens extras conta com eles. */
int PlayStateEvents_LuaBackSprites(void);
/* Aviso para cada tag do ChangeSecondaryCharacter sem personagem extra carregado (chamar depois do Load deles). */
void PlayStateEvents_WarnMissingExtraChars(void);

/* Scripts Lua: o C trata este evento? / cada nome distinto do chart / disparo manual (triggerEvent). */
char PlayStateEvents_HandledInC(const char* name);
void PlayStateEvents_ForEachName(void (*fn)(const char* name, void* user), void* user);
/* Lua (CreatePost): fn por evento (onEventPushed); o retorno (ms) adianta o evento (eventEarlyTrigger),
 * so uma vez por Load (restart nao adianta de novo). */
void PlayStateEvents_ForEachPushed(double (*fn)(const char* name, const char* v1, const char* v2, double ms));
void PlayStateEvents_Trigger(const char* name, const char* v1, const char* v2);
void PlayStateEvents_Flash(Color c, float seconds);              /* cameraFlash */
void PlayStateEvents_SetLayerVisible(char hud, char on);         /* camHUD/camGame .visible */
/* Avisos de eventos sem suporte (chamar depois de carregar os scripts Lua). */
void PlayStateEvents_WarnUnsupported(void);
/* Libera os eventos carregados, texturas e sons. */
void PlayStateEvents_Unload(void);

/* Volta ao inicio (restart). */
void PlayStateEvents_Reset(void);

/* Seek: dispara o estado que valeria em 'seconds' (sem reproduzir os fades intermediarios). */
void PlayStateEvents_SeekTo(double seconds);

/* Uma vez por frame com a musica tocando: dispara os eventos vencidos e atualiza o alpha. */
void PlayStateEvents_Update(double seconds);

/* Multiplicador da velocidade das notas (Change Scroll Speed; 1 = a do chart). */
float PlayStateEvents_ScrollMult(void);

/* Set Property camHUD / camGame .visible/.alpha: 0 = nao desenhar o HUD / o mundo. */
/* onBeatHit dos eventos que pulsam no beat (Bopping HUD, NewBopping HUD). */
void PlayStateEvents_BeatHit(int beat);
/* BnW bg: 0 = desligado, 1 = fundo branco, 2 = fundo preto. */
int PlayStateEvents_BnwMode(void);
char PlayStateEvents_HudVisible(void);
char PlayStateEvents_WorldVisible(void);

/* Desenha a imagem do Show Image (se houver), o overlay preto do fade e o Flash Camera.
 * Chamar com a camera HUD aberta. */
void PlayStateEvents_Draw(void);

/* Barras do Letterbox. Chamar com a camera HUD aberta, antes do HUD (notas ficam por cima). */
void PlayStateEvents_DrawLetterbox(void);

#endif /* PLAYSTATE_EVENTS_IN_GAMEPLAY_H */
