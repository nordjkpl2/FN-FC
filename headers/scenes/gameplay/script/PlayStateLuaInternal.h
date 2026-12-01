/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaInternal.h - estado compartilhado entre os arquivos de gameplay/script (nao incluir fora dele).
 *
 * Objetos (makeLuaSprite/makeLuaText), tweens/timers, propriedades (setProperty) e shaders.
 * Sem alocacao por frame: objetos e animacoes alocam no create; tweens/timers vivem em pools fixos.
 */
#pragma once
#ifndef PLAYSTATE_LUA_INTERNAL_H
#define PLAYSTATE_LUA_INTERNAL_H

#include <stdint.h>
#include "Render.h"
#include "lua54/src/lua.h"
#include "lua54/src/lauxlib.h"
#include "lua54/src/lualib.h"
#include "rendering/shaders/ShaderTranslate.h"

#define LUA_TAG_MAX 64
#define LUAOBJ_MAX 768
#define LUAOBJ_UNIFORMS 8
#define LUA_MEMBERS_MAX (LUAOBJ_MAX + 3)
#define LUA_MARK_GF  (-1)
#define LUA_MARK_DAD (-2)
#define LUA_MARK_BF  (-3)

/* LCAM_CUSTOM + i = camera de createCamera/addCamera */
typedef enum { LCAM_GAME = 0, LCAM_HUD, LCAM_OTHER, LCAM_CUSTOM } LuaCam;
#define LUA_CAMS_MAX 8
/* setBlendMode */
typedef enum { LBLEND_NORMAL = 0, LBLEND_ADD, LBLEND_MULTIPLY, LBLEND_SUBTRACT, LBLEND_SCREEN, LBLEND_LIGHTEN,
               LBLEND_DARKEN } LuaBlend;

/* createCamera: FlxCamera simples (x/y/tamanho/zoom/angle/alpha). layer: 1 = antes do camHUD,
 * 2 = antes do camOther, 3 = por cima de tudo (addCamera sem posicao). */
typedef struct {
    char name[LUA_TAG_MAX];
    float x, y, w, h, zoom, angle, alpha;
    uint8_t visible, added, layer, used;
} LuaCamera;
typedef enum { LOBJ_SPRITE = 1, LOBJ_TEXT } LuaObjKind;

typedef struct {
    char name[40];
    short atlasAnim;      /* animacao do atlas (prefixo); -1 = nenhuma */
    uint8_t loop;
    uint8_t idxCount;     /* addAnimationByIndices: frames escolhidos (0 = todos) */
    float fps;
    float offX, offY;     /* addOffset */
    uint8_t* idx;
} LuaAnim;

typedef struct {
    char name[32];
    float v[4];
    uint8_t n;            /* 1..4 floats */
    int loc;              /* cache do GetShaderLocation para o programa locProg */
    unsigned int locProg;
} LuaUniform;

typedef struct {
    char tag[LUA_TAG_MAX];
    uint32_t hash;
    uint8_t kind, cam, added, visible, flipX, flipY, isGraphic, glitch, hitboxSet, blend;
    short tex;            /* LuaTex; -1 = sem imagem */
    short shader;         /* LuaShader; -1 = nenhum */
    short font;           /* LuaFont (texto) */
    float x, y, sfX, sfY, scaleX, scaleY, angle, alpha;
    float offX, offY;     /* offset do Flixel */
    float originX, originY;
    char originSet;
    float gw, gh;         /* frameWidth/frameHeight (graphic, imagem ou 1o frame) */
    Color color;
    /* animacao */
    LuaAnim* anims;
    int animCount, animCap;
    int curAnim;          /* -1 = nenhuma */
    int frame;
    float animTime;
    char animFinished;
    /* uniforms proprios (cada sprite tem o seu shader na Psych) */
    LuaUniform uni[LUAOBJ_UNIFORMS];
    int uniCount;
    /* texto */
    char* text;
    float textSize, borderSize, fieldWidth;
    Color borderColor;
    uint8_t align;        /* 0 = esquerda, 1 = centro, 2 = direita */
} LuaObj;

/* ---- PlayStateLua.c ---- */
extern char luaRootDir[256];   /* raiz do mod da musica ("" = so assets) */
void LuaCore_CallTweenDone(const char* tag);
void LuaCore_CallTimerDone(const char* tag, int loops, int loopsLeft);
void LuaCore_CallEvent(const char* name, const char* v1, const char* v2);
void LuaCore_SetGlobalAll(const char* name, double value);   /* setOnLuas (numero) */
int LuaCore_CallGlobalFrom(lua_State* from, const char* fn); /* callOnLuas: soma de quem tem */
void LuaCore_CallSoundDone(const char* tag);                 /* onSoundFinished */
void LuaCore_CallNamed(const char* fn, const char* a1, const char* a2);   /* startTween options.onComplete */
void LuaCore_Request(int kind);   /* PLAYSTATE_LUA_REQ_*: endSong/restartSong/exitSong */
void LuaCore_MediaSkipped(void);  /* startVideo sem suporte (Psych startAndEnd): fim segurado ou contagem */
void LuaCore_StartCountdown(void);   /* startCountdown(): onStartCountdown de novo se estava segurada */
char LuaCore_StartDialogue(const char* file, const char* music);
void LuaCore_LoadSong(const char* name, int diff);
char LuaCore_AddScript(const char* file, char dup);   /* addLuaScript: roda ja (chunk + onCreate) */
int LuaCore_RemoveScript(const char* file);
void LuaCore_CloseScript(lua_State* L);              /* close(): o proprio script */
char LuaCore_IsRunning(const char* file);
void LuaCore_PushRunning(lua_State* L);              /* getRunningScripts: tabela de caminhos */
char LuaCore_StoryMode(void);
char LuaCore_SubstateOpen(void);
void LuaCore_OpenSubstate(const char* name, char pauseGame);
char LuaCore_CloseSubstate(void);
/* Arquivo do mod: <root>/<rel>, depois assets/<rel>. */
char LuaCore_Find(const char* rel, char* out, size_t cap);
uint32_t LuaCore_Hash(const char* s);
const char* LuaCore_ScriptName(lua_State* L);

/* Variaveis livres (setVar/getVar e setProperty de nome desconhecido). */
void LuaVars_SetNum(const char* name, double v);
void LuaVars_SetStr(const char* name, const char* s);
void LuaVars_SetBool(const char* name, char b);
/* Empilha o valor (nil se nao existe). Retorna 1 se existia. */
int LuaVars_Push(lua_State* L, const char* name);
void LuaVars_SetFromLua(lua_State* L, const char* name, int idx);
double LuaVars_Num(const char* name);   /* numero/bool como numero; 0 se nao existe */

/* ---- PlayStateLuaObjects.c ---- */
LuaObj* LuaObj_Find(const char* tag);
int LuaObj_Index(const LuaObj* o);
LuaObj* LuaObj_At(int i);
LuaObj* LuaObj_Make(const char* tag, LuaObjKind kind);   /* substitui se ja existe */
void LuaObj_Remove(const char* tag, char destroy);
char LuaObj_LoadImage(LuaObj* o, const char* image, char animated);
void LuaObj_MakeGraphic(LuaObj* o, float w, float h, Color c);
void LuaObj_UpdateHitbox(LuaObj* o);
void LuaObj_SetGraphicSize(LuaObj* o, float w, float h);
void LuaObj_ScreenCenter(LuaObj* o, char axis);   /* 'x', 'y' ou 0 = ambos */
float LuaObj_Width(const LuaObj* o);
float LuaObj_Height(const LuaObj* o);
char LuaObj_AddAnim(LuaObj* o, const char* name, const char* prefix, float fps, char loop, const char* indices);
void LuaObj_AddOffset(LuaObj* o, const char* name, float x, float y);
char LuaObj_Play(LuaObj* o, const char* name, char forced);
const char* LuaObj_AnimName(const LuaObj* o);
void LuaObj_Add(LuaObj* o, char front);
void LuaObj_SetOrder(LuaObj* o, int pos);
int LuaObj_GetOrder(const char* tag);   /* tags e gfGroup/dadGroup/boyfriendGroup; -1 = nao achou */
void LuaObj_SetText(LuaObj* o, const char* text);
void LuaObj_SetFont(LuaObj* o, const char* file);
void LuaObj_UpdateAll(float dt);
void LuaObj_DrawLayer(LuaCam cam, int part);   /* part: 0 = atras do marcador, 1 = na frente, 2 = todos */
/* camGame entre os personagens: 0 = antes da GF, 1 = GF..dad, 2 = dad..BF, 3 = depois do BF */
void LuaObj_DrawWorldSlot(int slot);
int LuaObj_CountWorld(char front);
void LuaObj_Clear(char keepCache);
void LuaObj_FreeCache(void);
Sound* LuaObj_Sound(const char* name);           /* sounds/<name>.ogg (cache) */
LuaBlend LuaObj_BlendOf(const char* name);       /* "add", "multiply"... (desconhecido = normal) */
/* Cameras de script (createCamera/addCamera/removeCamera). Indice ou -1. */
int LuaCam_Create(const char* name);
int LuaCam_Find(const char* name);
LuaCamera* LuaCam_At(int i);
void LuaCam_SetAdded(int i, char on, int layer);
void LuaCam_Draw(int layer);
void LuaCam_Clear(void);
Texture2D LuaObj_Precache(const char* image);    /* precacheImage */

/* ---- PlayStateLuaTween.c ---- */
typedef enum {
    PR_NONE = 0, PR_OBJ, PR_CHAR, PR_CAM, PR_STRUM, PR_GLOBAL, PR_VAR, PR_HUDITEM
} PropKind;
typedef struct {
    uint8_t kind;
    uint8_t field;
    short idx;
    char name[LUA_TAG_MAX];   /* PR_VAR */
} PropRef;

int LuaEase_Parse(const char* s);
void LuaTween_Start(const char* tag, const PropRef* ref, float to, float dur, int ease);
/* Varios campos numa tag (cancela a anterior): doTweenScale/startTween. notify 0 = sem aviso,
 * 1 = onTweenCompleted(tag), 2 = doneFn(tag, vars) (startTween options.onComplete). */
void LuaTween_StartGroup(const char* tag, const PropRef* refs, const float* to, int n, float dur, int ease,
                         float delay, int notify, const char* doneFn, const char* vars);
void LuaTween_StartColor(const char* tag, const PropRef* ref, Color to, float dur, int ease);
void LuaTween_Cancel(const char* tag);
void LuaTween_DropObj(int objIndex);   /* sprite removido: os tweens dele param */
void LuaTimer_Start(const char* tag, float secs, int loops);
void LuaTimer_Cancel(const char* tag);
void LuaTween_Update(float dt);
void LuaTween_Clear(void);

/* ---- PlayStateLuaProps.c ---- */
PropRef LuaProp_Resolve(const char* path);
double LuaProp_Get(const PropRef* r);
void LuaProp_Set(const PropRef* r, double v);
/* Empilha o valor com o tipo certo (bool/string/numero). */
void LuaProp_Push(lua_State* L, const char* path);
/* Valor do Lua no indice idx (numero, bool ou string). */
void LuaProp_SetFromLua(lua_State* L, const char* path, int idx);
PropRef LuaProp_Strum(int index, const char* field);   /* 0..3 oponente, 4..7 jogador */
void LuaProp_PushGroup(lua_State* L, const char* group, int i, const char* field);
void LuaProp_SetGroup(lua_State* L, const char* group, int i, const char* field, int idx);
void LuaProp_PushClass(lua_State* L, const char* cls, const char* field);
int LuaProp_CharTarget(const char* name);   /* 0 dad, 1 bf, 2 gf, -1 */
Color LuaProp_ParseColor(lua_State* L, int idx);   /* numero 0xAARRGGBB ou texto "FF0000"/"0xFF..." */
Color LuaProp_ColorFromHex(const char* s);
void LuaProp_ResetChars(void);   /* escala/alpha/visible dos personagens mexidos por script */

/* ---- PlayStateLuaShaders.c ---- */
int LuaShader_Init(const char* name);        /* initLuaShader: indice ou -1 */
int LuaShader_Find(const char* name);
void LuaShader_Begin(LuaObj* o, float texW, float texH);
void LuaShader_End(const LuaObj* o);
void LuaShader_SetUniform(LuaObj* o, const char* name, const float* v, int n);
void LuaShader_RunHaxe(lua_State* L, const char* code);
void LuaShader_AddEffect(const char* fn, const char* cam, float a, float b);
void LuaShader_Clear(char keepCache);
/* setCameraShader/removeCameraShader: cam 0 = camGame, 1 = camHUD (camOther sem filtro). */
char LuaShader_CamAdd(int cam, const char* shader, const char* index);
char LuaShader_CamRemove(int cam, const char* index);

/* ---- PlayStateLuaApi.c ---- */
void LuaApi_Register(lua_State* L);
void LuaApi_PollSounds(float dt);   /* sons com tag / playMusic: fim -> onSoundFinished, fades, stream */
void LuaApi_DialogueMusic(const char* name, char start);   /* startDialogue: fade in; fim: fade out e para */
void LuaApi_Clear(void);        /* sons com tag (o cache de sons e liberado depois) */
int LuaApi_KeyCode(const char* name);   /* nome do FlxKey -> KEY_* do raylib (0 = desconhecido) */

/* ---- PlayStateLuaIo.c ---- */
void LuaIo_Register(lua_State* L);   /* save, arquivos, gamepad */
void LuaIo_Clear(void);              /* grava saves mudados e fecha */

#endif /* PLAYSTATE_LUA_INTERNAL_H */
