/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLua.c - VM dos scripts Lua da gameplay: achar, compilar, rodar e chamar callbacks.
 *
 * Um lua_State por script (globais separadas, como na Psych). Cada script guarda uma mascara dos
 * callbacks que define: o que o script nao tem nunca e chamado (onUpdate vazio custa zero).
 * Erro num callback: so o primeiro vai para o log e o callback segue sendo chamado (como na Psych).
 */
#include "scenes/gameplay/script/PlayStateLua.h"
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "Game.h"
#include "GameData.h"
#include "core/Log.h"
#include "core/ModList.h"
#include "core/ModPath.h"
#include "logic/notes/NoteTypes.h"
#include "logic/stage/Stage.h"
#include "logic/stage/ExtraCharScript.h"
#include "characters/Character.h"
#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/characters/PlayStateBeat.h"
#include "scenes/gameplay/events/PlayStateEventsInGameplay.h"
#include "scenes/gameplay/notes/PlayStateNoteSpawn.h"
#include "scenes/gameplay/notes/PlayStatePlayerInput.h"
#include "scenes/gameplay/notes/PlayStateStrums.h"
#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/flow/PlayStateChangers.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"

#define LUA_SCRIPTS_MAX 96
#define LUA_VARS_MAX 256

enum {
    CB_CREATE, CB_CREATEPOST, CB_UPDATE, CB_UPDATEPOST, CB_BEAT, CB_STEP, CB_SECTION, CB_EVENT,
    CB_GOODHIT, CB_OPPHIT, CB_MISS, CB_MISSPRESS, CB_SONGSTART, CB_COUNTTICK, CB_STARTCOUNT,
    CB_TWEENDONE, CB_TIMERDONE, CB_MOVECAM, CB_GAMEOVER, CB_DESTROY,
    CB_PAUSE, CB_RESUME, CB_KEYPRESSPRE, CB_KEYPRESS, CB_KEYRELEASEPRE, CB_KEYRELEASE, CB_GHOSTTAP,
    CB_SPAWNNOTE, CB_RECALC, CB_PRESCORE, CB_UPDSCORE, CB_EARLY, CB_EVENTPUSHED, CB_COUNTSTARTED,
    CB_GAMEOVERSTART, CB_GAMEOVERCONFIRM, CB_SOUNDDONE, CB_ENDSONG, CB_GOODHITPRE, CB_OPPHITPRE,
    CB_NEXTDIALOGUE, CB_SKIPDIALOGUE, CB_SUBCREATE, CB_SUBCREATEPOST, CB_SUBUPDATE, CB_SUBUPDATEPOST,
    CB_SUBDESTROY, CB_COUNT
};
static const char* const cbNames[CB_COUNT] = {
    "onCreate", "onCreatePost", "onUpdate", "onUpdatePost", "onBeatHit", "onStepHit", "onSectionHit",
    "onEvent", "goodNoteHit", "opponentNoteHit", "noteMiss", "noteMissPress", "onSongStart",
    "onCountdownTick", "onStartCountdown", "onTweenCompleted", "onTimerCompleted", "onMoveCamera",
    "onGameOver", "onDestroy",
    "onPause", "onResume", "onKeyPressPre", "onKeyPress", "onKeyReleasePre", "onKeyRelease", "onGhostTap",
    "onSpawnNote", "onRecalculateRating", "preUpdateScore", "onUpdateScore", "eventEarlyTrigger",
    "onEventPushed", "onCountdownStarted", "onGameOverStart", "onGameOverConfirm", "onSoundFinished",
    "onEndSong", "goodNoteHitPre", "opponentNoteHitPre", "onNextDialogue", "onSkipDialogue",
    "onCustomSubstateCreate", "onCustomSubstateCreatePost", "onCustomSubstateUpdate",
    "onCustomSubstateUpdatePost", "onCustomSubstateDestroy"
};
#define CB_BIT(c) (1ull << (c))
#define CB_KEYS (CB_BIT(CB_KEYPRESSPRE) | CB_BIT(CB_KEYPRESS) | CB_BIT(CB_KEYRELEASEPRE) | \
                 CB_BIT(CB_KEYRELEASE) | CB_BIT(CB_GHOSTTAP))
#define CB_SCORE (CB_BIT(CB_RECALC) | CB_BIT(CB_PRESCORE) | CB_BIT(CB_UPDSCORE))

typedef struct {
    lua_State* L;
    char path[300];
    char* src;
    uint64_t mask;      /* bit = callback definido */
    uint64_t warned;    /* bit = erro daquele callback ja foi para o log (a Psych segue chamando) */
    char decVars;       /* usa curDecBeat/curDecStep: atualizados por frame so nele */
    char pending;       /* chunk compilado esperando o Create */
    char dead;          /* close()/removeLuaScript: sem callbacks; fechado fora de callback (Compact) */
} Script;

typedef struct {
    char name[LUA_TAG_MAX];
    uint8_t type;       /* LUA_TNUMBER / LUA_TBOOLEAN / LUA_TSTRING */
    double num;
    char* str;
} LuaVar;

char luaRootDir[256];
static char luaSongDir[256];

static Script scripts[LUA_SCRIPTS_MAX];
static int scriptCount;
static char stageOwned;
static const Song* luaSong;
static char luaStageName[64];
static char wasCountdown;
static int callDepth;
static uint64_t anyMask;    /* uniao das mascaras: callbacks de input/spawn/som so custam se alguem define */
/* onEndSong com Function_Stop segura o fim ate endSong()/startVideo()/startDialogue() (Psych sem video) */
static char endBlocked, endRetry, inEndSong;
static uint8_t luaRequest;  /* LuaCore_Request: fim/restart/saida pedidos por script */
/* onStartCountdown com Function_Stop: contagem parada ate startCountdown()/startDialogue()/startVideo() */
static char countHeld, countRetry, inCount, countStarted;
static char storyMode, seenCutscene;
static int deadCount;
static char loadSongName[128];
static int loadSongDiff;
static char (*dialogueHook)(const char* path);
/* openCustomSubstate */
static char subName[LUA_TAG_MAX];
static char subOpen, subFrozen;
static LuaVar vars[LUA_VARS_MAX];
static int varCount;

/* ------------------------------------------------------------------ */
/* Utilidades                                                          */
/* ------------------------------------------------------------------ */

uint32_t LuaCore_Hash(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

/* Ordem da Psych: mod da musica, mods com runsGlobally, assets. */
char LuaCore_Find(const char* rel, char* out, size_t cap) {
    return ModPath_FindIn(luaRootDir, rel, out, cap) || ModList_FindGlobal(luaRootDir, rel, out, cap)
        || ModPath_FindIn("assets", rel, out, cap);
}

static Script* ScriptOf(lua_State* L) {
    const int i = *(int*)lua_getextraspace(L);
    return (i >= 0 && i < scriptCount) ? &scripts[i] : NULL;
}

const char* LuaCore_ScriptName(lua_State* L) {
    const Script* s = ScriptOf(L);
    if (s == NULL) return "?";
    const char* b = strrchr(s->path, '/');
    return b ? b + 1 : s->path;
}

static void SetNum(lua_State* L, const char* name, double v) {
    if (v == floor(v) && fabs(v) < 9.0e15) lua_pushinteger(L, (lua_Integer)v);   /* 5.4: 5 e nao 5.0 */
    else lua_pushnumber(L, v);
    lua_setglobal(L, name);
}

static void SetBool(lua_State* L, const char* name, char v) {
    lua_pushboolean(L, v);
    lua_setglobal(L, name);
}

static void SetStr(lua_State* L, const char* name, const char* v) {
    lua_pushstring(L, v);
    lua_setglobal(L, name);
}

void LuaCore_SetGlobalAll(const char* name, double value) {
    for (int i = 0; i < scriptCount; i++) SetNum(scripts[i].L, name, value);
}

/* ------------------------------------------------------------------ */
/* Variaveis livres                                                    */
/* ------------------------------------------------------------------ */

static LuaVar* VarFind(const char* name, char create) {
    for (int i = 0; i < varCount; i++)
        if (strcmp(vars[i].name, name) == 0) return &vars[i];
    if (!create || varCount >= LUA_VARS_MAX) return NULL;
    LuaVar* v = &vars[varCount++];
    memset(v, 0, sizeof(*v));
    snprintf(v->name, sizeof(v->name), "%s", name);
    return v;
}

static void VarReset(LuaVar* v) {
    free(v->str);
    v->str = NULL;
}

void LuaVars_SetNum(const char* name, double n) {
    LuaVar* v = VarFind(name, 1);
    if (v == NULL) return;
    VarReset(v);
    v->type = LUA_TNUMBER;
    v->num = n;
}

void LuaVars_SetBool(const char* name, char b) {
    LuaVar* v = VarFind(name, 1);
    if (v == NULL) return;
    VarReset(v);
    v->type = LUA_TBOOLEAN;
    v->num = b ? 1.0 : 0.0;
}

void LuaVars_SetStr(const char* name, const char* s) {
    LuaVar* v = VarFind(name, 1);
    if (v == NULL) return;
    VarReset(v);
    v->type = LUA_TSTRING;
    const size_t n = strlen(s) + 1;
    v->str = malloc(n);
    if (v->str != NULL) memcpy(v->str, s, n);
}

void LuaVars_SetFromLua(lua_State* L, const char* name, int idx) {
    const int t = lua_type(L, idx);
    if (t == LUA_TBOOLEAN) LuaVars_SetBool(name, (char)lua_toboolean(L, idx));
    else if (t == LUA_TNUMBER) LuaVars_SetNum(name, lua_tonumber(L, idx));
    else if (t == LUA_TSTRING) LuaVars_SetStr(name, lua_tostring(L, idx));
    else {
        LuaVar* v = VarFind(name, 0);
        if (v != NULL) { VarReset(v); v->type = LUA_TNIL; }
    }
}

int LuaVars_Push(lua_State* L, const char* name) {
    const LuaVar* v = VarFind(name, 0);
    if (v == NULL || v->type == LUA_TNIL) {
        lua_pushnil(L);
        return 0;
    }
    if (v->type == LUA_TBOOLEAN) lua_pushboolean(L, v->num != 0.0);
    else if (v->type == LUA_TSTRING) lua_pushstring(L, v->str ? v->str : "");
    else if (v->num == floor(v->num) && fabs(v->num) < 9.0e15) lua_pushinteger(L, (lua_Integer)v->num);
    else lua_pushnumber(L, v->num);
    return 1;
}

double LuaVars_Num(const char* name) {
    const LuaVar* v = VarFind(name, 0);
    if (v == NULL) return 0.0;
    if (v->type == LUA_TSTRING) return v->str ? atof(v->str) : 0.0;
    return v->num;
}

static void LuaVars_Clear(void) {
    for (int i = 0; i < varCount; i++) VarReset(&vars[i]);
    varCount = 0;
}

/* ------------------------------------------------------------------ */
/* Chamadas                                                            */
/* ------------------------------------------------------------------ */

static void RefreshMask(Script* s) {
    s->mask = 0;
    if (s->dead) return;
    for (int c = 0; c < CB_COUNT; c++) {
        if (lua_getglobal(s->L, cbNames[c]) == LUA_TFUNCTION) s->mask |= CB_BIT(c);
        lua_pop(s->L, 1);
    }
}

static void RefreshAnyMask(void) {
    anyMask = 0;
    for (int i = 0; i < scriptCount; i++) anyMask |= scripts[i].mask;
}

static void Warn(Script* s, const char* what) {
    const char* msg = lua_tostring(s->L, -1);
    Log_WarnF("Lua %s (%s): %s", what, LuaCore_ScriptName(s->L), msg ? msg : "?");
    lua_pop(s->L, 1);
}

typedef struct {
    const char* fmt;   /* i = inteiro, n = numero, s = texto, b = bool */
    const void* a[5];
} Args;

static int PushArgs(lua_State* L, const Args* a) {
    int n = 0;
    for (const char* f = a ? a->fmt : ""; *f; f++, n++) {
        const void* p = a->a[n];
        switch (*f) {
        case 'i': lua_pushinteger(L, *(const int*)p); break;
        case 'n': lua_pushnumber(L, *(const double*)p); break;
        case 's': lua_pushstring(L, (const char*)p); break;
        case 'b': lua_pushboolean(L, *(const char*)p); break;
        default: lua_pushnil(L); break;
        }
    }
    return n;
}

enum { RET_CONTINUE = 0, RET_STOP, RET_STOPALL };

/* ret = 1: le o retorno. Function_Stop -> RET_STOP; Function_StopLua/StopAll -> RET_STOPALL (os outros
 * scripts nao sao chamados). Numero vai para *num (eventEarlyTrigger). */
static int CallOneR(Script* s, int cb, const Args* a, char ret, double* num) {
    if (!(s->mask & CB_BIT(cb))) return RET_CONTINUE;
    lua_State* L = s->L;
    if (lua_getglobal(L, cbNames[cb]) != LUA_TFUNCTION) {
        lua_pop(L, 1);
        s->mask &= ~CB_BIT(cb);
        return RET_CONTINUE;
    }
    const int n = PushArgs(L, a);
    if (lua_pcall(L, n, ret ? 1 : 0, 0) != LUA_OK) {
        if (s->warned & CB_BIT(cb)) lua_pop(L, 1);   /* um aviso por callback; o proximo frame pode dar certo */
        else Warn(s, cbNames[cb]);
        s->warned |= CB_BIT(cb);
        return RET_CONTINUE;
    }
    if (!ret) return RET_CONTINUE;
    int r = RET_CONTINUE;
    if (lua_type(L, -1) == LUA_TSTRING) {
        static const char stop[] = "##PSYCHLUA_FUNCTIONSTOP";
        const char* v = lua_tostring(L, -1);
        if (strncmp(v, stop, sizeof(stop) - 1) == 0) {
            v += sizeof(stop) - 1;
            r = *v == 0 ? RET_STOP : (!strcmp(v, "LUA") || !strcmp(v, "ALL")) ? RET_STOPALL : RET_CONTINUE;
        }
    } else if (num != NULL && lua_type(L, -1) == LUA_TNUMBER) {
        *num = lua_tonumber(L, -1);
    }
    lua_pop(L, 1);
    return r;
}

static void CallOne(Script* s, int cb, const Args* a) {
    (void)CallOneR(s, cb, a, 0, NULL);
}

static void CallAll(int cb, const Args* a) {
    if (callDepth > 8) return;   /* onEvent -> triggerEvent -> onEvent... */
    callDepth++;
    for (int i = 0; i < scriptCount; i++)
        if (!scripts[i].pending) CallOne(&scripts[i], cb, a);
    callDepth--;
}

/* callOnScripts com retorno: 1 se algum script devolveu Function_Stop. num: ultimo numero != 0. */
static char CallAllR(int cb, const Args* a, double* num) {
    if (callDepth > 8 || !(anyMask & CB_BIT(cb))) return 0;
    callDepth++;
    char stop = 0;
    for (int i = 0; i < scriptCount; i++) {
        if (scripts[i].pending) continue;
        double v = 0.0;
        const int r = CallOneR(&scripts[i], cb, a, 1, num != NULL ? &v : NULL);
        if (num != NULL && v != 0.0) *num = v;
        if (r != RET_CONTINUE) stop = 1;
        if (r == RET_STOPALL) break;
    }
    callDepth--;
    return stop;
}

void LuaCore_CallTweenDone(const char* tag) {
    const Args a = {"s", {tag}};
    CallAll(CB_TWEENDONE, &a);
}

void LuaCore_CallTimerDone(const char* tag, int loops, int loopsLeft) {
    const Args a = {"sii", {tag, &loops, &loopsLeft}};
    CallAll(CB_TIMERDONE, &a);
}

void LuaCore_CallEvent(const char* name, const char* v1, const char* v2) {
    const Args a = {"sss", {name, v1 ? v1 : "", v2 ? v2 : ""}};
    CallAll(CB_EVENT, &a);
}

void LuaCore_CallSoundDone(const char* tag) {
    const Args a = {"s", {tag}};
    CallAll(CB_SOUNDDONE, &a);
}

void LuaCore_CallNamed(const char* fn, const char* a1, const char* a2) {
    if (fn == NULL || fn[0] == 0 || callDepth > 8) return;
    callDepth++;
    for (int i = 0; i < scriptCount; i++) {
        lua_State* L = scripts[i].L;
        if (scripts[i].pending || scripts[i].dead) continue;
        if (lua_getglobal(L, fn) != LUA_TFUNCTION) { lua_pop(L, 1); continue; }
        lua_pushstring(L, a1);
        lua_pushstring(L, a2);
        if (lua_pcall(L, 2, 0, 0) != LUA_OK) Warn(&scripts[i], fn);
    }
    callDepth--;
}

void LuaCore_Request(int kind) {
    luaRequest = (uint8_t)kind;
    if (kind == PLAYSTATE_LUA_REQ_END) endRetry = 1;   /* endSong(): chama onEndSong de novo */
}

static const char* BaseName(const char* path, char* out, size_t cap);

/* Psych startAndEnd: no fim segue o fim, senao tenta a contagem de novo. */
void LuaCore_MediaSkipped(void) {
    if (endBlocked || inEndSong) endRetry = 1;
    else LuaCore_StartCountdown();
}

static void SetAllBool(const char* name, char v) {
    for (int i = 0; i < scriptCount; i++) SetBool(scripts[i].L, name, v);
}

/* onStartCountdown; Function_Stop segura. startCountdown() dentro dele tenta de novo depois. */
static void TryCountdown(void) {
    for (int tries = 0; tries < 4; tries++) {
        countRetry = 0;
        inCount = 1;
        countHeld = CallAllR(CB_STARTCOUNT, NULL, NULL);
        inCount = 0;
        if (!countHeld) {
            countStarted = 1;
            SetAllBool("startedCountdown", 1);
            CallAll(CB_COUNTSTARTED, NULL);
            seenCutscene = 1;
            return;
        }
        if (!countRetry) return;
    }
}

void LuaCore_StartCountdown(void) {
    if (inCount) countRetry = 1;
    else if (countHeld) TryCountdown();
}

/* startDialogue(arquivo, musica): data/<musica do jogo>/<arquivo>.json. Sem arquivo = startAndEnd. */
char LuaCore_StartDialogue(const char* file, const char* music) {
    char song[128], path[512], rel[300];
    BaseName(luaSongDir, song, sizeof(song));
    snprintf(path, sizeof(path), "%s/%s.json", luaSongDir, file);
    snprintf(rel, sizeof(rel), "data/%s/%s.json", song, file);
    if (dialogueHook != NULL && strstr(file, "..") == NULL &&
        (FileExists(path) || LuaCore_Find(rel, path, sizeof(path))) && dialogueHook(path)) {
        if (music != NULL && music[0] != 0) LuaApi_DialogueMusic(music, 1);
        return 1;
    }
    Log_WarnF("Lua startDialogue: dialogo nao encontrado: %s", file);
    LuaCore_MediaSkipped();
    return 0;
}

void LuaCore_LoadSong(const char* name, int diff) {
    snprintf(loadSongName, sizeof(loadSongName), "%s", name);
    loadSongDiff = diff;
    luaRequest = PLAYSTATE_LUA_REQ_LOADSONG;
}

char LuaCore_SubstateOpen(void) {
    return subOpen;
}

void LuaCore_OpenSubstate(const char* name, char pauseGame) {
    if (subOpen) LuaCore_CloseSubstate();
    snprintf(subName, sizeof(subName), "%s", name);
    subOpen = 1;
    subFrozen = pauseGame;
    char n[LUA_TAG_MAX];
    memcpy(n, subName, sizeof(n));
    const Args a = {"s", {n}};
    CallAll(CB_SUBCREATE, &a);
    CallAll(CB_SUBCREATEPOST, &a);
}

char LuaCore_CloseSubstate(void) {
    if (!subOpen) return 0;
    const char frozen = subFrozen;
    subOpen = subFrozen = 0;
    char n[LUA_TAG_MAX];
    memcpy(n, subName, sizeof(n));
    const Args a = {"s", {n}};
    CallAll(CB_SUBDESTROY, &a);
    if (frozen) CallAll(CB_RESUME, NULL);   /* Psych closeSubState: jogo pausado volta com onResume */
    return 1;
}

static void SubstateUpdate(float dt) {
    char n[LUA_TAG_MAX];
    memcpy(n, subName, sizeof(n));
    const double e = dt;
    const Args a = {"sn", {n, &e}};
    CallAll(CB_SUBUPDATE, &a);
    if (subOpen) CallAll(CB_SUBUPDATEPOST, &a);
}

static void SubstateReset(void) {
    if (subOpen) {
        const Args a = {"s", {subName}};
        CallAll(CB_SUBDESTROY, &a);
    }
    subOpen = subFrozen = 0;
}

int LuaCore_CallGlobalFrom(lua_State* from, const char* fn) {
    int n = 0;
    for (int i = 0; i < scriptCount; i++) {
        lua_State* L = scripts[i].L;
        if (L == from || scripts[i].pending || scripts[i].dead) continue;
        if (lua_getglobal(L, fn) != LUA_TFUNCTION) { lua_pop(L, 1); continue; }
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) Warn(&scripts[i], fn);
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Globais                                                             */
/* ------------------------------------------------------------------ */

static const char* BaseName(const char* path, char* out, size_t cap) {
    const char* b = strrchr(path, '/');
    const char* b2 = strrchr(path, '\\');
    if (b2 != NULL && (b == NULL || b2 > b)) b = b2;
    snprintf(out, cap, "%s", b ? b + 1 : path);
    return out;
}

static void SetGlobals(lua_State* L, const char* path) {
    SetStr(L, "Function_Stop", "##PSYCHLUA_FUNCTIONSTOP");
    SetStr(L, "Function_Continue", "##PSYCHLUA_FUNCTIONCONTINUE");
    SetStr(L, "Function_StopLua", "##PSYCHLUA_FUNCTIONSTOPLUA");
    SetStr(L, "Function_StopHScript", "##PSYCHLUA_FUNCTIONSTOPHSCRIPT");
    SetStr(L, "Function_StopAll", "##PSYCHLUA_FUNCTIONSTOPALL");
    SetBool(L, "luaDebugMode", 0);
    SetBool(L, "luaDeprecatedWarnings", 0);
    SetBool(L, "inChartEditor", 0);
    SetStr(L, "version", "0.7.3");
    SetStr(L, "buildTarget", "windows");
    SetNum(L, "screenWidth", 1280);
    SetNum(L, "screenHeight", 720);
    char name[128];
    SetStr(L, "scriptName", path);
    BaseName(luaSongDir, name, sizeof(name));
    SetStr(L, "songName", name);
    SetStr(L, "songPath", name);
    SetStr(L, "curStage", luaStageName);
    SetStr(L, "currentModDirectory", "");
    SetStr(L, "difficultyName", "hard");
    SetNum(L, "difficulty", 1);
    SetBool(L, "isStoryMode", storyMode);
    SetBool(L, "seenCutscene", seenCutscene);
    SetBool(L, "hasVocals", 1);
    SetNum(L, "week", 0);
    SetStr(L, "weekRaw", "");
    const float bpm = luaSong ? luaSong->bpm : 100.0f;
    SetNum(L, "bpm", bpm);
    SetNum(L, "curBpm", bpm);
    SetNum(L, "crochet", 60000.0 / bpm);
    SetNum(L, "stepCrochet", 15000.0 / bpm);
    SetNum(L, "scrollSpeed", luaSong ? luaSong->speed : 1.0);
    SetNum(L, "songLength", PlayStateAudio_Length() * 1000.0);
    SetNum(L, "playbackRate", 1);
    SetNum(L, "curBeat", 0);
    SetNum(L, "curStep", 0);
    SetNum(L, "curSection", 0);
    SetNum(L, "curDecBeat", 0);
    SetNum(L, "curDecStep", 0);
    SetNum(L, "score", 0);
    SetNum(L, "misses", 0);
    SetNum(L, "hits", 0);
    SetNum(L, "combo", 0);
    SetNum(L, "rating", 0);
    SetStr(L, "ratingName", "?");
    SetStr(L, "ratingFC", "");
    SetBool(L, "inGameOver", 0);
    SetBool(L, "startedCountdown", 0);
    SetBool(L, "mustHitSection", 0);
    SetBool(L, "altAnim", 0);
    SetBool(L, "gfSection", 0);
    SetNum(L, "healthGainMult", 1);
    SetNum(L, "healthLossMult", 1);
    SetBool(L, "instakillOnMiss", 0);
    SetBool(L, "botPlay", gameOptions.botplay);
    SetBool(L, "practice", PlayStateChangers_Practice());
    SetBool(L, "downscroll", SCROLL_IS_DOWN(gameOptions.scroll));
    SetBool(L, "middlescroll", SCROLL_IS_MIDDLE(gameOptions.scroll));
    SetNum(L, "framerate", 60);
    SetBool(L, "ghostTapping", gameOptions.ghost);
    SetBool(L, "hideHud", 0);
    SetStr(L, "timeBarType", "Time Left");
    SetBool(L, "scoreZoom", 1);
    SetBool(L, "cameraZoomOnBeat", 1);
    SetBool(L, "flashingLights", 1);
    SetNum(L, "noteOffset", 0);
    SetNum(L, "healthBarAlpha", 1);
    SetBool(L, "noResetButton", 0);
    SetBool(L, "lowQuality", 0);
    SetBool(L, "shadersEnabled", gameOptions.shaders);
    SetStr(L, "noteSkin", "");
    SetStr(L, "splashSkin", "");
    SetStr(L, "noteSkinPostfix", "");
    SetStr(L, "splashSkinPostfix", "");
    SetNum(L, "cameraX", 0);
    SetNum(L, "cameraY", 0);
    SetStr(L, "boyfriendName", luaSong ? luaSong->player1 : "bf");
    SetStr(L, "dadName", luaSong ? luaSong->player2 : "dad");
    SetStr(L, "gfName", luaSong ? luaSong->gfVersion : "gf");
}

/* Valores que dependem de personagens e receptores ja carregados. */
static void SetLateGlobals(lua_State* L) {
    const StrumNote* dad = PlayStateStrums_Dad();
    const StrumNote* bf = PlayStateStrums_Bf();
    char k[40];
    for (int i = 0; i < 4; i++) {
        snprintf(k, sizeof(k), "defaultPlayerStrumX%d", i);
        SetNum(L, k, bf[i].object.position.x);
        snprintf(k, sizeof(k), "defaultPlayerStrumY%d", i);
        SetNum(L, k, bf[i].object.position.y);
        snprintf(k, sizeof(k), "defaultOpponentStrumX%d", i);
        SetNum(L, k, dad[i].object.position.x);
        snprintf(k, sizeof(k), "defaultOpponentStrumY%d", i);
        SetNum(L, k, dad[i].object.position.y);
    }
    static const char* const names[3][2] = {
        {"defaultOpponentX", "defaultOpponentY"}, {"defaultBoyfriendX", "defaultBoyfriendY"},
        {"defaultGirlfriendX", "defaultGirlfriendY"}};
    for (int t = 0; t < 3; t++) {
        char path[32];
        snprintf(path, sizeof(path), "%s.x", t == 0 ? "dad" : t == 1 ? "boyfriend" : "gf");
        PropRef r = LuaProp_Resolve(path);
        SetNum(L, names[t][0], LuaProp_Get(&r));
        path[strlen(path) - 1] = 'y';
        r = LuaProp_Resolve(path);
        SetNum(L, names[t][1], LuaProp_Get(&r));
    }
}

/* ------------------------------------------------------------------ */
/* Carregar                                                            */
/* ------------------------------------------------------------------ */

static void* LuaAlloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    (void)ud;
    (void)osize;
    if (nsize == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, nsize);
}

static int Panic(lua_State* L) {
    Log_WarnF("Lua panic: %s", lua_tostring(L, -1));
    return 0;
}

/* Compila o script (o chunk fica na pilha ate o Create). Retorna 1 se entrou. dup = 1: mesmo se ja roda. */
static char AddScriptEx(const char* path, char dup) {
    if (scriptCount >= LUA_SCRIPTS_MAX) return 0;
    for (int i = 0; i < scriptCount && !dup; i++)
        if (strcmp(scripts[i].path, path) == 0 && !scripts[i].dead) return 1;
    char* text = LoadFileText(path);
    if (text == NULL) return 0;

    lua_State* L = lua_newstate(LuaAlloc, NULL);
    if (L == NULL) {
        UnloadFileText(text);
        return 0;
    }
    lua_atpanic(L, Panic);
    *(int*)lua_getextraspace(L) = scriptCount;
    luaL_openlibs(L);
    LuaApi_Register(L);
    SetGlobals(L, path);

    char chunk[320];
    snprintf(chunk, sizeof(chunk), "@%s", path);
    /* LuaJIT aceita BOM UTF-8 no comeco; o 5.4 tambem pula se vier por loadfile, aqui pulamos a mao. */
    const char* code = text;
    if ((unsigned char)code[0] == 0xEF && (unsigned char)code[1] == 0xBB && (unsigned char)code[2] == 0xBF) code += 3;
    if (luaL_loadbufferx(L, code, strlen(code), chunk, "t") != LUA_OK) {
        Log_WarnF("Lua: erro de sintaxe: %s", lua_tostring(L, -1));
        lua_close(L);
        UnloadFileText(text);
        return 0;
    }
    Script* s = &scripts[scriptCount++];
    memset(s, 0, sizeof(*s));
    s->L = L;
    snprintf(s->path, sizeof(s->path), "%s", path);
    s->src = text;
    s->decVars = strstr(text, "curDec") != NULL;
    s->pending = 1;
    return 1;
}

static char AddScript(const char* path) {
    return AddScriptEx(path, 0);
}

static int CmpNoCase(const void* a, const void* b) {
    const char* x = *(char* const*)a;
    const char* y = *(char* const*)b;
    for (;; x++, y++) {
        const int cx = tolower((unsigned char)*x), cy = tolower((unsigned char)*y);
        if (cx != cy || cx == 0) return cx - cy;
    }
}

/* Todos os .lua de uma pasta (ordem alfabetica, como o readDirectory da Psych no Windows). */
static void AddFolder(const char* dir, char skipExtraChars) {
    if (dir[0] == 0 || !DirectoryExists(dir)) return;
    FilePathList files = LoadDirectoryFilesEx(dir, ".lua", false);
    qsort(files.paths, files.count, sizeof(char*), CmpNoCase);
    for (unsigned i = 0; i < files.count; i++) {
        if (skipExtraChars) {   /* personagens extras (modelo ItsCapp) ja rodam em C */
            char* text = LoadFileText(files.paths[i]);
            ExtraCharScript cfg;
            const char extra = text != NULL && ExtraCharScript_Parse(text, &cfg);
            UnloadFileText(text);
            if (extra) continue;
        }
        (void)AddScript(files.paths[i]);
    }
    UnloadDirectoryFiles(files);
}

static void AddEventScript(const char* name, void* user) {
    (void)user;
    if (PlayStateEvents_HandledInC(name)) return;
    char rel[160], path[512];
    snprintf(rel, sizeof(rel), "custom_events/%s.lua", name);
    if (LuaCore_Find(rel, path, sizeof(path))) (void)AddScript(path);
}

static void AddNoteTypeScripts(void) {
    const Note* notes = PlayStateNoteSpawn_Notes();
    const size_t count = PlayStateNoteSpawn_Count();
    uint8_t used[NOTETYPE_MAX] = {0};
    for (size_t i = 0; i < count; i++) used[notes[i].type] = 1;
    for (int t = NOTETYPE_BUILTIN; t < NOTETYPE_MAX; t++) {
        if (!used[t]) continue;
        char rel[160], path[512];
        snprintf(rel, sizeof(rel), "custom_notetypes/%s.lua", NoteTypes_Name(t));
        if (LuaCore_Find(rel, path, sizeof(path))) (void)AddScript(path);
    }
}

static void CloseAll(void) {
    for (int i = 0; i < scriptCount; i++) {
        if (scripts[i].L != NULL) lua_close(scripts[i].L);
        UnloadFileText(scripts[i].src);
    }
    scriptCount = 0;
    deadCount = 0;
}

char PlayStateLua_Load(const Song* song, const char* songDir, const char* stageName) {
    PlayStateLua_Unload();
    luaSong = song;
    snprintf(luaSongDir, sizeof(luaSongDir), "%s", songDir);
    snprintf(luaStageName, sizeof(luaStageName), "%s", stageName ? stageName : "");
    luaRootDir[0] = 0;
    (void)ModPath_Root(songDir, luaRootDir, sizeof(luaRootDir));

    char path[300];
    if (stageName != NULL && stageName[0] != 0 && Stage_FindLua(stageName, songDir, path))
        stageOwned = AddScript(path);

    AddFolder(songDir, 1);
    char dir[300];
    if (luaRootDir[0] != 0) {
        snprintf(dir, sizeof(dir), "%s/scripts", luaRootDir);
        AddFolder(dir, 0);
    }
    /* scripts/ dos mods com runsGlobally rodam em toda musica */
    for (int i = 0; i < ModList_Count(); i++) {
        if (!ModList_Enabled(i) || !ModList_Global(i) || strcmp(ModList_Root(i), luaRootDir) == 0) continue;
        snprintf(dir, sizeof(dir), "%s/scripts", ModList_Root(i));
        AddFolder(dir, 0);
    }
    PlayStateEvents_ForEachName(AddEventScript, NULL);
    return stageOwned;
}

char PlayStateLua_Active(void) {
    return scriptCount > 0;
}

static void RunOne(Script* s) {
    s->pending = 0;
    SetLateGlobals(s->L);
    if (lua_pcall(s->L, 0, 0, 0) != LUA_OK) Warn(s, "topo do script");
    RefreshMask(s);
    CallOne(s, CB_CREATE, NULL);
    RefreshMask(s);
}

static void RunPending(void) {
    for (int i = 0; i < scriptCount; i++)
        if (scripts[i].pending) RunOne(&scripts[i]);
}

/* ------------------------------------------------------------------ */
/* Scripts em jogo: addLuaScript/removeLuaScript/close/isRunning       */
/* ------------------------------------------------------------------ */

/* Psych findScript: <x>.lua no mod da musica, depois assets/ ("mods/" no comeco e ignorado). */
static char ScriptRel(const char* file, char* rel, size_t cap) {
    if (strncmp(file, "mods/", 5) == 0) file += 5;
    if (file[0] == 0 || strstr(file, "..") != NULL) return 0;
    const size_t n = strlen(file);
    snprintf(rel, cap, n > 4 && strcmp(file + n - 4, ".lua") == 0 ? "%s" : "%s.lua", file);
    return 1;
}

/* Caminho do script termina em rel (separador antes). */
static char PathIs(const char* path, const char* rel) {
    const size_t a = strlen(path), b = strlen(rel);
    if (b > a) return 0;
    for (size_t i = 0; i < b; i++) {
        char x = path[a - b + i], y = rel[i];
        if (x == '\\') x = '/';
        if (y == '\\') y = '/';
        if (tolower((unsigned char)x) != tolower((unsigned char)y)) return 0;
    }
    return a == b || path[a - b - 1] == '/' || path[a - b - 1] == '\\';
}

static void SpawnHook(const Note* note);

static void RefreshHooks(void) {
    RefreshAnyMask();
    PlayStateNoteSpawn_SetSpawnHook((anyMask & CB_BIT(CB_SPAWNNOTE)) ? SpawnHook : NULL);
}

char LuaCore_AddScript(const char* file, char dup) {
    char rel[256], path[512];
    if (!ScriptRel(file, rel, sizeof(rel)) || !LuaCore_Find(rel, path, sizeof(path))) {
        Log_WarnF("Lua addLuaScript: nao encontrado: %s", file);
        return 0;
    }
    const int before = scriptCount;
    if (!AddScriptEx(path, dup) || scriptCount == before) return 0;   /* ja rodando */
    Script* s = &scripts[scriptCount - 1];
    SetBool(s->L, "startedCountdown", countStarted);
    RunOne(s);
    RefreshHooks();
    return 1;
}

static void Kill(Script* s) {
    if (s->dead) return;
    s->dead = 1;
    s->mask = 0;
    deadCount++;
}

int LuaCore_RemoveScript(const char* file) {
    char rel[256];
    if (!ScriptRel(file, rel, sizeof(rel))) return 0;
    int n = 0;
    for (int i = 0; i < scriptCount; i++)
        if (!scripts[i].dead && PathIs(scripts[i].path, rel)) { Kill(&scripts[i]); n++; }
    if (n > 0) RefreshHooks();
    return n;
}

void LuaCore_CloseScript(lua_State* L) {
    Script* s = ScriptOf(L);
    if (s == NULL) return;
    Kill(s);
    RefreshHooks();
}

char LuaCore_IsRunning(const char* file) {
    char rel[256];
    if (!ScriptRel(file, rel, sizeof(rel))) return 0;
    for (int i = 0; i < scriptCount; i++)
        if (!scripts[i].dead && PathIs(scripts[i].path, rel)) return 1;
    return 0;
}

void LuaCore_PushRunning(lua_State* L) {
    lua_newtable(L);
    int n = 0;
    for (int i = 0; i < scriptCount; i++) {
        if (scripts[i].dead) continue;
        lua_pushstring(L, scripts[i].path);
        lua_rawseti(L, -2, ++n);
    }
}

/* Fecha os mortos fora de qualquer callback (o script pode ter pedido o proprio fim). */
static void Compact(void) {
    int w = 0;
    for (int i = 0; i < scriptCount; i++) {
        Script* s = &scripts[i];
        if (s->dead) {
            lua_close(s->L);
            UnloadFileText(s->src);
            continue;
        }
        if (w != i) {
            scripts[w] = *s;
            *(int*)lua_getextraspace(scripts[w].L) = w;
        }
        w++;
    }
    scriptCount = w;
    deadCount = 0;
    RefreshHooks();
}

void PlayStateLua_Create(void) {
    AddNoteTypeScripts();
    if (scriptCount == 0) return;
    wasCountdown = 1;
    RunPending();
}

/* onEventPushed + eventEarlyTrigger (ms para adiantar), uma vez por evento antes do onCreatePost. */
static double EventPushed(const char* name, const char* v1, const char* v2, double ms) {
    const Args a = {"sssn", {name, v1, v2, &ms}};
    CallAll(CB_EVENTPUSHED, &a);
    double early = 0.0;
    (void)CallAllR(CB_EARLY, &a, &early);
    return early;
}

/* onSpawnNote: a nota entrou na tela (so ligado se algum script define). */
static void SpawnHook(const Note* note) {
    const int id = (int)(note - PlayStateNoteSpawn_Notes());
    const int dir = note->id;
    const char sus = 0;
    const double ms = (double)note->time * 1000.0;
    const Args a = {"iisbn", {&id, &dir, NoteTypes_Name(note->type), &sus, &ms}};
    CallAll(CB_SPAWNNOTE, &a);
}

void PlayStateLua_CreatePost(void) {
    if (scriptCount == 0) return;
    RefreshAnyMask();
    if (anyMask & (CB_BIT(CB_EVENTPUSHED) | CB_BIT(CB_EARLY))) PlayStateEvents_ForEachPushed(EventPushed);
    CallAll(CB_CREATEPOST, NULL);
    for (int i = 0; i < scriptCount; i++) RefreshMask(&scripts[i]);
    RefreshAnyMask();
    PlayStateNoteSpawn_SetSpawnHook((anyMask & CB_BIT(CB_SPAWNNOTE)) ? SpawnHook : NULL);
    TryCountdown();
}

static void ResetFlow(void) {
    SubstateReset();
    endBlocked = endRetry = inEndSong = 0;
    countHeld = countRetry = inCount = countStarted = 0;
    luaRequest = 0;
    anyMask = 0;
    PlayStateNoteSpawn_SetSpawnHook(NULL);
    LuaApi_Clear();
    LuaIo_Clear();
}

char PlayStateLua_SkipCountdown(void) {
    return scriptCount > 0 && LuaVars_Num("skipCountdown") != 0.0;
}

int PlayStateLua_WorldBackCount(void) {
    return LuaObj_CountWorld(0);
}

int PlayStateLua_WorldFrontCount(void) {
    return LuaObj_CountWorld(1);
}

void PlayStateLua_Restart(void) {
    if (scriptCount == 0) return;
    char (*paths)[300] = malloc(sizeof(char[300]) * (size_t)scriptCount);
    if (paths == NULL) return;
    const int n = scriptCount;
    for (int i = 0; i < n; i++) memcpy(paths[i], scripts[i].path, sizeof(paths[i]));
    seenCutscene = 1;   /* Psych: o restart nao repete a cena */
    ResetFlow();
    CallAll(CB_DESTROY, NULL);
    CloseAll();
    LuaTween_Clear();
    LuaObj_Clear(1);
    LuaShader_Clear(1);
    LuaVars_Clear();
    LuaProp_ResetChars();
    for (int i = 0; i < n; i++) (void)AddScript(paths[i]);
    free(paths);
    wasCountdown = 1;
    RunPending();
    PlayStateLua_CreatePost();
}

void PlayStateLua_Unload(void) {
    ResetFlow();
    if (scriptCount > 0) CallAll(CB_DESTROY, NULL);
    CloseAll();
    LuaTween_Clear();
    LuaObj_Clear(0);
    LuaObj_FreeCache();
    LuaShader_Clear(0);
    LuaVars_Clear();
    LuaProp_ResetChars();
    stageOwned = 0;
    luaSong = NULL;
}

/* ------------------------------------------------------------------ */
/* Frame e callbacks                                                   */
/* ------------------------------------------------------------------ */

static void Compact(void);

void PlayStateLua_Update(float dt) {
    if (deadCount > 0 && callDepth == 0) Compact();
    if (scriptCount == 0) return;
    const char inCountdown = PlayStateBeat_InCountdown();
    if (wasCountdown && !inCountdown) {
        wasCountdown = 0;
        CallAll(CB_SONGSTART, NULL);
    }
    LuaTween_Update(dt);
    LuaObj_UpdateAll(dt);
    LuaApi_PollSounds(dt);   /* onSoundFinished: so com som de tag tocando */

    const double stepMs = PlayStateBeat_StepCrochet() * 1000.0;
    const double ms = PlayStateBeat_Time() * 1000.0;
    for (int i = 0; i < scriptCount; i++) {
        if (!scripts[i].decVars || stepMs <= 0.0) continue;
        SetNum(scripts[i].L, "curDecStep", ms / stepMs);
        SetNum(scripts[i].L, "curDecBeat", ms / stepMs / 4.0);
    }
    const double e = dt;
    const Args a = {"n", {&e}};
    CallAll(CB_UPDATE, &a);
}

void PlayStateLua_UpdatePost(float dt) {
    if (scriptCount == 0) return;
    const double e = dt;
    const Args a = {"n", {&e}};
    CallAll(CB_UPDATEPOST, &a);
    if (subOpen && !subFrozen) SubstateUpdate(dt);   /* substate sem pausa: o jogo segue junto */
}

void PlayStateLua_Beat(int beat) {
    if (scriptCount == 0) return;
    for (int i = 0; i < scriptCount; i++) SetNum(scripts[i].L, "curBeat", beat);
    CallAll(CB_BEAT, NULL);
}

void PlayStateLua_Step(int step) {
    if (scriptCount == 0) return;
    for (int i = 0; i < scriptCount; i++) SetNum(scripts[i].L, "curStep", step);
    CallAll(CB_STEP, NULL);
}

/* Skip time da pausa: os steps pulados passam pelos scripts (onStepHit/onBeatHit + onUpdate com elapsed 0).
   Sem isso, quem espera curStep == N (creditos que saem num step) fica preso a musica inteira. */
void PlayStateLua_SeekSteps(int from, int to) {
    if (scriptCount == 0) return;
    const double e = 0.0;
    const Args a = {"n", {&e}};
    for (int s = from + 1; s <= to; s++) {
        PlayStateLua_Step(s);
        if ((s & 3) == 0) PlayStateLua_Beat(s >> 2);
        CallAll(CB_UPDATE, &a);
    }
}

void PlayStateLua_Section(int section, char mustHit) {
    if (scriptCount == 0) return;
    for (int i = 0; i < scriptCount; i++) {
        SetNum(scripts[i].L, "curSection", section);
        SetBool(scripts[i].L, "mustHitSection", mustHit);
    }
    CallAll(CB_SECTION, NULL);
}

void PlayStateLua_Countdown(int counter) {
    if (scriptCount == 0) return;
    const Args a = {"i", {&counter}};
    CallAll(CB_COUNTTICK, &a);
}

static void SetScoreGlobals(void) {
    const int score = PlayStatePlayerInput_Score(), misses = PlayStatePlayerInput_Misses();
    for (int i = 0; i < scriptCount; i++) {
        SetNum(scripts[i].L, "score", score);
        SetNum(scripts[i].L, "misses", misses);
    }
}

/* RecalculateRating + updateScore da Psych: onRecalculateRating, preUpdateScore (Stop pula), onUpdateScore. */
static void ScoreCallbacks(char miss) {
    if (!(anyMask & CB_SCORE)) return;
    CallAll(CB_RECALC, NULL);
    const Args a = {"b", {&miss}};
    if (!CallAllR(CB_PRESCORE, &a, NULL)) CallAll(CB_UPDSCORE, &a);
}

void PlayStateLua_NoteHit(const Note* note) {
    if (scriptCount == 0 || note == NULL) return;
    const int id = (int)(note - PlayStateNoteSpawn_Notes());
    const int dir = note->id;
    const char sus = 0;
    const Args a = {"iisb", {&id, &dir, NoteTypes_Name(note->type), &sus}};
    CallAll(note->mustHit ? CB_GOODHITPRE : CB_OPPHITPRE, &a);
    if (note->mustHit) {
        SetScoreGlobals();
        if (!gameOptions.botplay) ScoreCallbacks(0);
    }
    CallAll(note->mustHit ? CB_GOODHIT : CB_OPPHIT, &a);
}

void PlayStateLua_NoteMiss(int lane, const Note* note) {
    if (scriptCount == 0) return;
    SetScoreGlobals();
    ScoreCallbacks(1);
    if (note == NULL) {
        const Args a = {"i", {&lane}};
        CallAll(CB_MISSPRESS, &a);
        return;
    }
    const int id = (int)(note - PlayStateNoteSpawn_Notes());
    const int dir = note->id;
    const char sus = 0;
    const Args a = {"iisb", {&id, &dir, NoteTypes_Name(note->type), &sus}};
    CallAll(CB_MISS, &a);
}

void PlayStateLua_Event(const char* name, const char* v1, const char* v2) {
    if (scriptCount == 0) return;
    LuaCore_CallEvent(name, v1, v2);
}

char PlayStateLua_HandlesEvent(const char* name) {
    char quoted[2][80];
    snprintf(quoted[0], sizeof(quoted[0]), "'%s'", name);
    snprintf(quoted[1], sizeof(quoted[1]), "\"%s\"", name);
    for (int i = 0; i < scriptCount; i++) {
        const Script* s = &scripts[i];
        char base[128];
        BaseName(s->path, base, sizeof(base));
        const size_t n = strlen(name);
        if (strncmp(base, name, n) == 0 && strcmp(base + n, ".lua") == 0) return 1;   /* custom_events/<nome>.lua */
        if (s->src != NULL && strstr(s->src, "onEvent") != NULL &&
            (strstr(s->src, quoted[0]) != NULL || strstr(s->src, quoted[1]) != NULL))
            return 1;
    }
    return 0;
}

void PlayStateLua_SetProperty(const char* path, const char* value) {
    if (scriptCount == 0) return;
    lua_State* L = scripts[0].L;
    char* end = NULL;
    const double v = strtod(value, &end);
    if (!strcmp(value, "true") || !strcmp(value, "false")) lua_pushboolean(L, value[0] == 't');
    else if (end != value && *end == 0) lua_pushnumber(L, v);
    else lua_pushstring(L, value);
    LuaProp_SetFromLua(L, path, lua_gettop(L));
    lua_pop(L, 1);
}

void PlayStateLua_MoveCamera(char bf) {
    if (scriptCount == 0) return;
    const Args a = {"s", {bf ? "boyfriend" : "dad"}};
    CallAll(CB_MOVECAM, &a);
}

void PlayStateLua_GameOver(void) {
    if (scriptCount == 0) return;
    for (int i = 0; i < scriptCount; i++) SetBool(scripts[i].L, "inGameOver", 1);
    CallAll(CB_GAMEOVER, NULL);
    CallAll(CB_GAMEOVERSTART, NULL);
}

void PlayStateLua_GameOverConfirm(char retry) {
    if (scriptCount == 0) return;
    const Args a = {"b", {&retry}};
    CallAll(CB_GAMEOVERCONFIRM, &a);
}

char PlayStateLua_Pause(void) {
    return scriptCount == 0 || !CallAllR(CB_PAUSE, NULL, NULL);
}

void PlayStateLua_Resume(void) {
    if (scriptCount > 0) CallAll(CB_RESUME, NULL);
}

void PlayStateLua_Keys(char pre, const char* hit) {
    if (scriptCount == 0 || !(anyMask & CB_KEYS) || gameOptions.botplay) return;
    for (int i = 0; i < 4; i++) {
        const Args a = {"i", {&i}};
        if (PlayStatePlayerInput_Lane(0, i, 0)) {
            if (pre) {
                CallAll(CB_KEYPRESSPRE, &a);
            } else {
                if (hit != NULL && !hit[i] && gameOptions.ghost != 2) CallAll(CB_GHOSTTAP, &a);   /* sem miss */
                CallAll(CB_KEYPRESS, &a);
            }
        }
        if (PlayStatePlayerInput_Lane(0, i, 2)) CallAll(pre ? CB_KEYRELEASEPRE : CB_KEYRELEASE, &a);
    }
}

char LuaCore_StoryMode(void) {
    return storyMode;
}

char PlayStateLua_CountdownHeld(void) {
    return countHeld;
}

void PlayStateLua_SetStory(char story, char seen) {
    storyMode = story;
    seenCutscene = seen;
}

void PlayStateLua_SetDialogueHook(char (*open)(const char* path)) {
    dialogueHook = open;
}

char PlayStateLua_ScriptDialogue(void) {
    for (int i = 0; i < scriptCount; i++)
        if (scripts[i].src != NULL && strstr(scripts[i].src, "startDialogue(") != NULL) return 1;
    return 0;
}

void PlayStateLua_DialogueDone(void) {
    if (scriptCount == 0) return;
    LuaApi_DialogueMusic(NULL, 0);
    LuaCore_MediaSkipped();   /* startAndEnd: fim ou contagem */
}

int PlayStateLua_TakeLoadSong(char* name, size_t cap) {
    snprintf(name, cap, "%s", loadSongName);
    return loadSongDiff;
}

char PlayStateLua_EndSong(void) {
    if (scriptCount == 0) return 1;
    if (endBlocked && !endRetry) return 0;
    endRetry = 0;
    inEndSong = 1;
    endBlocked = CallAllR(CB_ENDSONG, NULL, NULL);
    inEndSong = 0;
    return !endBlocked;
}

int PlayStateLua_TakeRequest(void) {
    const int r = luaRequest;
    luaRequest = 0;
    return r;
}

char PlayStateLua_SubstateFrozen(void) {
    return subOpen && subFrozen;
}

void PlayStateLua_SubstateUpdate(float dt) {
    if (subOpen) SubstateUpdate(dt);
}

void PlayStateLua_Dialogue(char skip, int count) {
    if (scriptCount == 0) return;
    const Args a = {"i", {&count}};
    CallAll(skip ? CB_SKIPDIALOGUE : CB_NEXTDIALOGUE, &a);
}

/* ------------------------------------------------------------------ */
/* Desenho                                                             */
/* ------------------------------------------------------------------ */

void PlayStateLua_DrawWorld(int slot) {
    if (scriptCount == 0) return;
    LuaObj_DrawWorldSlot(slot);
}

void PlayStateLua_DrawHud(char front) {
    if (scriptCount == 0) return;
    LuaObj_DrawLayer(LCAM_HUD, front ? 1 : 0);
}

void PlayStateLua_DrawCams(int layer) {
    if (scriptCount > 0) LuaCam_Draw(layer);
}

void PlayStateLua_DrawOther(void) {
    if (scriptCount == 0) return;
    LuaObj_DrawLayer(LCAM_OTHER, 2);
}
