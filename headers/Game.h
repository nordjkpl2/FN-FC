/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
#pragma once
#ifndef GAME_H
#define GAME_H

#include "std.h"
#include "Scene.h"
/* // OpenGL Version */
#define GLSL_VERSION 330
/* Nome e versao da engine (menu principal e codigo secreto das opcoes) */
#define ENGINE_VERSION_TEXT "FN/FC v0075"

typedef struct RayGame RayGame;

extern RayGame game;
extern Music gameMusic;

struct RayGame{ 
    RayScene* scene; 
};

void RayGame_Start(const char* gameTitle);

void RayGame_GameLoop(void);
void RayGame_Destroy(void);
void RayGame_ClearScene(void);
void RayGame_SetFPS(int fps);
void RayGame_SetVsync(char on);
float RayGame_DeltaTime(void);
float RayGame_ZoomFactor(void);
int RayGame_GetTargetFPS(void);

void RayGame_SetMusic(const char* path, float volume, char looping);
void RayGame_ToggleMusic(char on);
char RayGame_MusicFinished(void);   /* stream nao-loop que estava tocando acabou */
void RayGame_ResetMusic();
float RayGame_MusicVolumeLevel(void);
int RayGame_CanvasWidth(void);
int RayGame_CanvasHeight(void);
/* Mouse em coordenadas do mundo 1280x720 (respeita fillScreen e zoom). */
Vector2 RayGame_MouseWorld(void);
#endif