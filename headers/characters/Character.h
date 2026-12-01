/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl, outd day19 of10 2026 */
#pragma once
#ifndef CHARACTER_H
#define CHARACTER_H

#include "Render.h"
#include "characters/Girlfriend.h"
#include <stdbool.h>

/* Quem e o personagem: define animacoes padrao, camera e icone de reserva.
   CHAR_GF e de uso interno (Girlfriend_Load). */
typedef enum {
    CHAR_BF = 0,
    CHAR_DAD = 1,
    CHAR_GF = 2
} CharRole;

/* Campos do JS Engine (Dave and Bambi): drain de vida e tremida a cada nota que o personagem canta.
   Valores da Psych (vida 0..2); 0 em amount/floor = padrao do JS Engine (0.023 / 0.1). */
typedef struct {
    bool healthDrain, shakeScreen;
    float drainAmount, drainFloor;
    float shakeIntensity, shakeDuration;
} CharHitFx;

typedef struct {
    RayAnimatedObject object;
    Vector2 cameraOffset;    /* foco da camera = object.position + cameraOffset */
    bool psychCamera;        /* cameraOffset guarda o camera_position cru do JSON (ver PlayStateStage) */
    Vector2 psychBox;        /* frameWidth/Height do atlas * escala (width/height da Psych); 0 = desconhecido */
    Vector2 psychShift;      /* ja somado a object.position: a Psych cresce a escala a partir do centro do frame */
    Texture2D icon;          /* icone da barra de vida */
    float idleTimer;
    bool idled;
    struct { int idle; int notes[4]; } animations;
    struct { int notes[4]; } missAnimations;
    CharNamedAnim named[CHAR_NAMED_MAX];   /* papeis do JSON (Play Animation etc.); vazio em XML/padrao */
    int namedCount;
    float singDuration;      /* passos que segura a pose de cantar (Psych; padrao 4) */
    bool hasHealthColor;     /* healthbar_colors do JSON do personagem */
    Color healthColor;
    CharHitFx hitFx;         /* health_drain/shake_screen do JSON */
} Character;

/* Define a pasta do mod da musica (assets/mods/<mod>); chamar antes de carregar. */
void Character_SetSongDir(const char* restrict songDir);

/* Busca no mod da musica primeiro, depois em assets/. Sem arquivos, cai no bf/dad padrao. */
void Character_Load(Character* restrict character, const char* restrict characterName, CharRole role);
/* Dica de desempenho: acha o png que Character_Load/Girlfriend_Load vao usar e manda decodificar em
   fundo (rendering/cpu/ImagePrefetch). Chamar depois de Character_SetSongDir e antes de carregar.
   Se o palpite errar, o carregamento normal continua correto. role CHAR_GF = Girlfriend_Load. */
void Character_PrefetchTexture(const char* name, CharRole role);

/* Primeiro frame (normal) do icone. Frames sao quadrados da altura da imagem:
   150x150 padrao, 300x300 em icone hi-res; 450x150 = 3 frames (com vitoria). */
Rectangle Character_IconFrame(Texture2D icon);
/* Frame de derrota (2o frame): usado quando a vida esta perto de zero (so visual). */
Rectangle Character_IconLoseFrame(Texture2D icon);

/* anims[0..2] = morrer, loop, confirmar (usa a idle quando o personagem nao tem). */
void Character_LoadDeathAnimations(Character* restrict character, int* restrict anims);

#endif
