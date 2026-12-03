/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaApi.c - funcoes da API Lua da Psych/JS Engine (makeLuaSprite, setProperty, doTweenX...).
 *
 * O que o engine nao tem (video, janelas, HScript...) vira funcao vazia: o script segue rodando.
 * Save, arquivos e gamepad ficam em PlayStateLuaIo.c.
 * Numeros chegam como texto em muitos mods ('0.4'): lua_tonumber converte.
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "core/Log.h"
#include "Game.h"
#include "GameData.h"
#include "yyjson.h"
#include "core/ModList.h"
#include "data/mod/ModSettings.h"
#include "scenes/gameplay/script/PlayStateLua.h"
#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/characters/PlayStateBeat.h"
#include "scenes/gameplay/events/PlayStateEventsInGameplay.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/notes/PlayStatePlayerInput.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"

#define LUA_TAGGED_SOUNDS 16

/* soundFadeIn/Out: volume de from a to em dur segundos; stop = para no fim (fim do dialogo). */
typedef struct { float from, to, t, dur; char on, stop; } SndFade;

static struct { char tag[LUA_TAG_MAX]; Sound* snd; float vol, pitch; char loop; SndFade fade; } taggedSounds[LUA_TAGGED_SOUNDS];
static int taggedCount;   /* slots em uso: o poll do onSoundFinished so roda com som de tag */
/* playMusic (FlxG.sound.music dos scripts; a musica da fase e outra): stream so atualizado enquanto toca */
static Music luaMusic;
static char musicOn, musicLoop;
static float musicVol = 1.0f;
static SndFade musicFade;
static int debugPrints;

/* ------------------------------------------------------------------ */
/* Argumentos                                                          */
/* ------------------------------------------------------------------ */

static const char* Str(lua_State* L, int i) {
    const char* s = lua_tostring(L, i);
    return s ? s : "";
}

static float Num(lua_State* L, int i, float def) {
    if (lua_isnoneornil(L, i)) return def;
    if (lua_type(L, i) == LUA_TBOOLEAN) return lua_toboolean(L, i) ? 1.0f : 0.0f;
    int ok = 0;
    const lua_Number v = lua_tonumberx(L, i, &ok);
    return ok ? (float)v : def;
}

static char Bool(lua_State* L, int i, char def) {
    if (lua_isnoneornil(L, i)) return def;
    if (lua_type(L, i) == LUA_TSTRING) return strcmp(lua_tostring(L, i), "false") != 0;
    return (char)lua_toboolean(L, i);
}

static void PushNum(lua_State* L, double v) {
    if (v == floor(v) && fabs(v) < 9.0e15) lua_pushinteger(L, (lua_Integer)v);
    else lua_pushnumber(L, v);
}

static LuaObj* Obj(lua_State* L, int i) {
    return LuaObj_Find(lua_tostring(L, i));
}

static LuaCam CamOf(const char* s) {
    char low[16];
    size_t n = 0;
    for (; s[n] && n < sizeof(low) - 1; n++) low[n] = (char)tolower((unsigned char)s[n]);
    low[n] = 0;
    if (!strcmp(low, "camhud") || !strcmp(low, "hud")) return LCAM_HUD;
    if (!strcmp(low, "camother") || !strcmp(low, "other")) return LCAM_OTHER;
    const int c = LuaCam_Find(s);   /* createCamera */
    return c >= 0 ? (LuaCam)(LCAM_CUSTOM + c) : LCAM_GAME;
}

static char IsHudCam(const char* s) {
    return CamOf(s) == LCAM_HUD;
}

/* ------------------------------------------------------------------ */
/* Sprites                                                             */
/* ------------------------------------------------------------------ */

static int L_makeLuaSprite(lua_State* L) {
    LuaObj* o = LuaObj_Make(Str(L, 1), LOBJ_SPRITE);
    if (o == NULL) return 0;
    o->x = Num(L, 3, 0.0f);
    o->y = Num(L, 4, 0.0f);
    if (lua_type(L, 2) == LUA_TSTRING) LuaObj_LoadImage(o, Str(L, 2), 0);
    return 0;
}

static int L_makeAnimatedLuaSprite(lua_State* L) {
    LuaObj* o = LuaObj_Make(Str(L, 1), LOBJ_SPRITE);
    if (o == NULL) return 0;
    o->x = Num(L, 3, 0.0f);
    o->y = Num(L, 4, 0.0f);
    if (lua_type(L, 2) == LUA_TSTRING) LuaObj_LoadImage(o, Str(L, 2), 1);
    return 0;
}

static int L_loadGraphic(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_LoadImage(o, Str(L, 2), 0);
    return 0;
}

static int L_loadFrames(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_LoadImage(o, Str(L, 2), 1);
    return 0;
}

static int L_makeGraphic(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    const Color c = lua_isnoneornil(L, 4) ? WHITE : LuaProp_ParseColor(L, 4);
    LuaObj_MakeGraphic(o, Num(L, 2, 256.0f), Num(L, 3, 256.0f), c);
    return 0;
}

static int L_addAnimationByPrefix(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_AddAnim(o, Str(L, 2), Str(L, 3), Num(L, 4, 24.0f), Bool(L, 5, 1), NULL);
    return 0;
}

static void IndicesString(lua_State* L, int i, char* out, size_t cap) {
    out[0] = 0;
    if (lua_type(L, i) == LUA_TTABLE) {
        size_t w = 0;
        const lua_Integer n = luaL_len(L, i);
        for (lua_Integer k = 1; k <= n && w + 8 < cap; k++) {
            lua_geti(L, i, k);
            w += (size_t)snprintf(out + w, cap - w, "%s%d", k > 1 ? "," : "", (int)lua_tointeger(L, -1));
            lua_pop(L, 1);
        }
    } else {
        snprintf(out, cap, "%s", Str(L, i));
    }
}

static int AddByIndices(lua_State* L, char loopDefault) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    char idx[512];
    IndicesString(L, 4, idx, sizeof(idx));
    LuaObj_AddAnim(o, Str(L, 2), Str(L, 3), Num(L, 5, 24.0f), Bool(L, 6, loopDefault), idx[0] ? idx : NULL);
    return 0;
}

static int L_addAnimationByIndices(lua_State* L) { return AddByIndices(L, 0); }
static int L_addAnimationByIndicesLoop(lua_State* L) { return AddByIndices(L, 1); }

/* addAnimation(tag, nome, {frames}, fps, loop): frames do primeiro prefixo do atlas */
static int L_addAnimation(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    char idx[512];
    IndicesString(L, 3, idx, sizeof(idx));
    LuaObj_AddAnim(o, Str(L, 2), "", Num(L, 4, 24.0f), Bool(L, 5, 1), idx[0] ? idx : NULL);
    return 0;
}

static int L_addOffset(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_AddOffset(o, Str(L, 2), Num(L, 3, 0.0f), Num(L, 4, 0.0f));
    return 0;
}

static int L_characterPlayAnim(lua_State* L);

static int L_playAnim(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        LuaObj_Play(o, Str(L, 2), Bool(L, 3, 0));
        if (!lua_isnoneornil(L, 5)) o->frame = (int)Num(L, 5, 0.0f);
        return 0;
    }
    if (LuaProp_CharTarget(Str(L, 1)) >= 0) return L_characterPlayAnim(L);
    return 0;
}

static int L_setScrollFactor(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        o->sfX = Num(L, 2, 1.0f);
        o->sfY = Num(L, 3, o->sfX);
    }
    return 0;
}

static int L_addLuaSprite(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_Add(o, Bool(L, 2, 0));
    return 0;
}

static int L_addLuaText(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_Add(o, 1);
    return 0;
}

static int L_removeLuaSprite(lua_State* L) {
    LuaObj_Remove(Str(L, 1), Bool(L, 2, 1));
    return 0;
}

static int L_scaleObject(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        o->scaleX = Num(L, 2, 1.0f);
        o->scaleY = Num(L, 3, o->scaleX);
        if (Bool(L, 4, 1)) LuaObj_UpdateHitbox(o);
    } else {
        const int t = LuaProp_CharTarget(Str(L, 1));
        if (t >= 0) {
            char p[32];
            snprintf(p, sizeof(p), "%s.scale.x", Str(L, 1));
            PropRef r = LuaProp_Resolve(p);
            LuaProp_Set(&r, Num(L, 2, 1.0f));
            p[strlen(p) - 1] = 'y';
            r = LuaProp_Resolve(p);
            LuaProp_Set(&r, Num(L, 3, Num(L, 2, 1.0f)));
        }
    }
    return 0;
}

static int L_setGraphicSize(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        LuaObj_SetGraphicSize(o, Num(L, 2, 0.0f), Num(L, 3, 0.0f));
        if (Bool(L, 4, 1)) LuaObj_UpdateHitbox(o);
    }
    return 0;
}

static int L_updateHitbox(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_UpdateHitbox(o);
    return 0;
}

static int L_screenCenter(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    const char* p = lua_isnoneornil(L, 2) ? "xy" : Str(L, 2);
    const char axis = (char)tolower((unsigned char)p[0]);
    LuaObj_ScreenCenter(o, strlen(p) >= 2 ? 0 : axis);
    return 0;
}

static int L_setObjectCamera(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) o->cam = (uint8_t)CamOf(lua_isnoneornil(L, 2) ? "game" : Str(L, 2));
    return 0;
}

static int L_setObjectOrder(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_SetOrder(o, (int)Num(L, 2, 0.0f));
    return 0;
}

static int L_getObjectOrder(lua_State* L) {
    lua_pushinteger(L, LuaObj_GetOrder(Str(L, 1)));
    return 1;
}

static int L_luaSpriteExists(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    lua_pushboolean(L, o != NULL && o->kind == LOBJ_SPRITE);
    return 1;
}

static int L_luaTextExists(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    lua_pushboolean(L, o != NULL && o->kind == LOBJ_TEXT);
    return 1;
}

static int L_setPropertyLuaSprite(lua_State* L) {
    char p[160];
    snprintf(p, sizeof(p), "%s.%s", Str(L, 1), Str(L, 2));
    LuaProp_SetFromLua(L, p, 3);
    return 0;
}

static int L_getPropertyLuaSprite(lua_State* L) {
    char p[160];
    snprintf(p, sizeof(p), "%s.%s", Str(L, 1), Str(L, 2));
    LuaProp_Push(L, p);
    return 1;
}

static int Midpoint(lua_State* L, char y) {
    const LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        PushNum(L, y ? o->y + LuaObj_Height(o) * 0.5f : o->x + LuaObj_Width(o) * 0.5f);
        return 1;
    }
    char p[64];
    snprintf(p, sizeof(p), "%s.%c", Str(L, 1), y ? 'y' : 'x');
    const PropRef r = LuaProp_Resolve(p);
    PushNum(L, LuaProp_Get(&r));
    return 1;
}

static int L_getMidpointX(lua_State* L) { return Midpoint(L, 0); }
static int L_getMidpointY(lua_State* L) { return Midpoint(L, 1); }

/* ------------------------------------------------------------------ */
/* Texto                                                               */
/* ------------------------------------------------------------------ */

static int L_makeLuaText(lua_State* L) {
    LuaObj* o = LuaObj_Make(Str(L, 1), LOBJ_TEXT);
    if (o == NULL) return 0;
    LuaObj_SetText(o, luaL_optstring(L, 2, ""));
    o->fieldWidth = Num(L, 3, 0.0f);
    o->x = Num(L, 4, 0.0f);
    o->y = Num(L, 5, 0.0f);
    return 0;
}

static int L_setTextString(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        LuaObj_SetText(o, luaL_tolstring(L, 2, NULL));
        lua_pop(L, 1);
    }
    return 0;
}

static int L_setTextSize(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        o->textSize = Num(L, 2, 16.0f);
        o->font = -1;   /* fonte e recarregada no tamanho novo no proximo desenho */
    }
    return 0;
}

static int L_setTextWidth(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) o->fieldWidth = Num(L, 2, 0.0f);
    return 0;
}

static int L_setTextBorder(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) {
        o->borderSize = Num(L, 2, 0.0f);
        if (!lua_isnoneornil(L, 3)) o->borderColor = LuaProp_ParseColor(L, 3);
    }
    return 0;
}

static int L_setTextColor(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) o->color = LuaProp_ParseColor(L, 2);
    return 0;
}

static int L_setTextFont(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) LuaObj_SetFont(o, Str(L, 2));
    return 0;
}

static int L_setTextAlignment(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    const char c = (char)tolower((unsigned char)Str(L, 2)[0]);
    o->align = c == 'c' ? 1 : c == 'r' ? 2 : 0;
    return 0;
}

static int L_getTextString(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    lua_pushstring(L, o && o->text ? o->text : "");
    return 1;
}

static int L_getTextSize(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    PushNum(L, o ? o->textSize : 0);
    return 1;
}

static int L_getTextWidth(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    PushNum(L, o ? LuaObj_Width(o) : 0);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Propriedades                                                        */
/* ------------------------------------------------------------------ */

static int L_setProperty(lua_State* L) {
    LuaProp_SetFromLua(L, Str(L, 1), 2);
    return 0;
}

static int L_getProperty(lua_State* L) {
    LuaProp_Push(L, Str(L, 1));
    return 1;
}

static int L_setPropertyFromGroup(lua_State* L) {
    LuaProp_SetGroup(L, Str(L, 1), (int)Num(L, 2, 0.0f), Str(L, 3), 4);
    return 0;
}

static int L_getPropertyFromGroup(lua_State* L) {
    LuaProp_PushGroup(L, Str(L, 1), (int)Num(L, 2, 0.0f), Str(L, 3));
    return 1;
}

static int L_getPropertyFromClass(lua_State* L) {
    LuaProp_PushClass(L, Str(L, 1), Str(L, 2));
    return 1;
}

static int L_setPropertyFromClass(lua_State* L) {
    const char* cls = Str(L, 1);
    const char* dot = strrchr(cls, '.');
    char n[LUA_TAG_MAX];
    snprintf(n, sizeof(n), "%s.%s", dot ? dot + 1 : cls, Str(L, 2));
    if (!strcmp(n, "FlxG.camera.zoom")) PlayStateCamera_Get(0)->zoom = Num(L, 3, 1.0f);
    else LuaVars_SetFromLua(L, n, 3);
    return 0;
}

static int L_setVar(lua_State* L) {
    LuaVars_SetFromLua(L, Str(L, 1), 2);
    return 0;
}

static int L_getVar(lua_State* L) {
    (void)LuaVars_Push(L, Str(L, 1));
    return 1;
}

/* ------------------------------------------------------------------ */
/* Tweens e timers                                                     */
/* ------------------------------------------------------------------ */

static int TweenField(lua_State* L, const char* field) {
    char p[160];
    snprintf(p, sizeof(p), "%s.%s", Str(L, 2), field);
    const PropRef r = LuaProp_Resolve(p);
    LuaTween_Start(Str(L, 1), &r, Num(L, 3, 0.0f), Num(L, 4, 1.0f), LuaEase_Parse(lua_tostring(L, 5)));
    return 0;
}

static int L_doTweenX(lua_State* L) { return TweenField(L, "x"); }
static int L_doTweenY(lua_State* L) { return TweenField(L, "y"); }
static int L_doTweenAngle(lua_State* L) { return TweenField(L, "angle"); }
static int L_doTweenAlpha(lua_State* L) { return TweenField(L, "alpha"); }
static int L_doTweenZoom(lua_State* L) { return TweenField(L, "zoom"); }

static int L_doTweenColor(lua_State* L) {
    char p[160];
    snprintf(p, sizeof(p), "%s.color", Str(L, 2));
    const PropRef r = LuaProp_Resolve(p);
    LuaTween_StartColor(Str(L, 1), &r, LuaProp_ParseColor(L, 3), Num(L, 4, 1.0f), LuaEase_Parse(lua_tostring(L, 5)));
    return 0;
}

static int NoteTween(lua_State* L, const char* field) {
    const PropRef r = LuaProp_Strum((int)Num(L, 2, 0.0f) % 8, field);
    LuaTween_Start(Str(L, 1), &r, Num(L, 3, 0.0f), Num(L, 4, 1.0f), LuaEase_Parse(lua_tostring(L, 5)));
    return 0;
}

static int L_noteTweenX(lua_State* L) { return NoteTween(L, "x"); }
static int L_noteTweenY(lua_State* L) { return NoteTween(L, "y"); }
static int L_noteTweenAngle(lua_State* L) { return NoteTween(L, "angle"); }
static int L_noteTweenAlpha(lua_State* L) { return NoteTween(L, "alpha"); }
static int L_noteTweenScaleX(lua_State* L) { return NoteTween(L, "scale.x"); }
static int L_noteTweenScaleY(lua_State* L) { return NoteTween(L, "scale.y"); }
static int L_noteTweenDirection(lua_State* L) { return NoteTween(L, "direction"); }

static int L_cancelTween(lua_State* L) {
    LuaTween_Cancel(Str(L, 1));
    return 0;
}

static int L_runTimer(lua_State* L) {
    LuaTimer_Start(Str(L, 1), Num(L, 2, 1.0f), (int)Num(L, 3, 1.0f));
    return 0;
}

static int L_cancelTimer(lua_State* L) {
    LuaTimer_Cancel(Str(L, 1));
    return 0;
}

/* doTweenScale(tag, obj, valor, duracao, ease) - JS Engine */
static int L_doTweenScale(lua_State* L) {
    char p[2][160];
    snprintf(p[0], sizeof(p[0]), "%s.scale.x", Str(L, 2));
    snprintf(p[1], sizeof(p[1]), "%s.scale.y", Str(L, 2));
    const PropRef r[2] = {LuaProp_Resolve(p[0]), LuaProp_Resolve(p[1])};
    const float v = Num(L, 3, 1.0f);
    const float to[2] = {v, v};
    LuaTween_StartGroup(Str(L, 1), r, to, 2, Num(L, 4, 1.0f), LuaEase_Parse(lua_tostring(L, 5)), 0.0f, 1, NULL, NULL);
    return 0;
}

/* startTween(tag, obj, {campo = valor}, duracao, {ease, startDelay, onComplete}) - Psych 1.0 */
static int L_startTween(lua_State* L) {
    if (lua_type(L, 3) != LUA_TTABLE) return 0;
    enum { MAXF = 8 };
    PropRef r[MAXF];
    float to[MAXF];
    int n = 0;
    lua_pushnil(L);
    while (lua_next(L, 3) != 0) {
        if (n < MAXF && lua_type(L, -2) == LUA_TSTRING && lua_isnumber(L, -1)) {
            char p[160];
            snprintf(p, sizeof(p), "%s.%s", Str(L, 2), lua_tostring(L, -2));
            r[n] = LuaProp_Resolve(p);
            to[n++] = (float)lua_tonumber(L, -1);
        }
        lua_pop(L, 1);
    }
    int ease = 0;
    float delay = 0.0f;
    char fn[48] = "";
    if (lua_type(L, 5) == LUA_TTABLE) {
        if (lua_getfield(L, 5, "ease") == LUA_TSTRING) ease = LuaEase_Parse(lua_tostring(L, -1));
        if (lua_getfield(L, 5, "startDelay") == LUA_TNUMBER) delay = (float)lua_tonumber(L, -1);
        if (lua_getfield(L, 5, "onComplete") == LUA_TSTRING) snprintf(fn, sizeof(fn), "%s", lua_tostring(L, -1));
        lua_pop(L, 3);
    }
    LuaTween_StartGroup(Str(L, 1), r, to, n, Num(L, 4, 1.0f), ease, delay, fn[0] ? 2 : 0, fn, Str(L, 2));
    lua_pushstring(L, Str(L, 1));
    return 1;
}

/* ------------------------------------------------------------------ */
/* Camera, personagens, eventos                                        */
/* ------------------------------------------------------------------ */

static int L_cameraShake(lua_State* L) {
    PlayStateCamera_Shake(IsHudCam(Str(L, 1)), Num(L, 2, 0.05f), Num(L, 3, 0.5f));
    return 0;
}

static int L_cameraFlash(lua_State* L) {
    PlayStateEvents_Flash(lua_isnoneornil(L, 2) ? WHITE : LuaProp_ParseColor(L, 2), Num(L, 3, 1.0f));
    return 0;
}

static int L_cameraSetTarget(lua_State* L) {
    const char* t = Str(L, 1);
    const char bf = !strcmp(t, "boyfriend") || !strcmp(t, "bf");
    PlayStateCamera_Follow(bf ? PlayStateAnimations_Bf() : PlayStateAnimations_Dad());
    return 0;
}

static int L_characterPlayAnim(lua_State* L) {
    const int t = LuaProp_CharTarget(Str(L, 1));
    if (t >= 0) (void)PlayStateAnimations_PlaySpecial(t, Str(L, 2), 0.0f);
    return 0;
}

static int L_characterDance(lua_State* L) {
    const int t = LuaProp_CharTarget(Str(L, 1));
    if (t >= 0 && t < 2) PlayStateAnimations_SetIdleSuffix(t, "");
    return 0;
}

static int CharXY(lua_State* L, char y, char set) {
    char p[48];
    const char* who = Str(L, 1);
    const int t = LuaProp_CharTarget(who);
    snprintf(p, sizeof(p), "%s.%c", t == 1 ? "boyfriend" : t == 2 ? "gf" : "dad", y ? 'y' : 'x');
    const PropRef r = LuaProp_Resolve(p);
    if (set) {
        LuaProp_Set(&r, Num(L, 2, 0.0f));
        return 0;
    }
    PushNum(L, LuaProp_Get(&r));
    return 1;
}

static int L_getCharacterX(lua_State* L) { return CharXY(L, 0, 0); }
static int L_getCharacterY(lua_State* L) { return CharXY(L, 1, 0); }
static int L_setCharacterX(lua_State* L) { return CharXY(L, 0, 1); }
static int L_setCharacterY(lua_State* L) { return CharXY(L, 1, 1); }

static int L_addCharacterToList(lua_State* L) {
    const char* type = luaL_optstring(L, 2, "boyfriend");
    const int t = LuaProp_CharTarget(type);
    PlayStateAnimations_PreloadCharacter(t < 0 ? 1 : (t == 0 ? 0 : t == 1 ? 1 : 2), Str(L, 1));
    return 0;
}

static int L_triggerEvent(lua_State* L) {
    const char* name = Str(L, 1);
    const char* v1 = luaL_tolstring(L, 2, NULL);
    const char* v2 = luaL_tolstring(L, 3, NULL);
    char a[128], b[128];
    snprintf(a, sizeof(a), "%s", lua_isnoneornil(L, 2) ? "" : v1);
    snprintf(b, sizeof(b), "%s", lua_isnoneornil(L, 3) ? "" : v2);
    lua_pop(L, 2);
    PlayStateEvents_Trigger(name, a, b);
    LuaCore_CallEvent(name, a, b);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Vida e pontos                                                       */
/* ------------------------------------------------------------------ */

static int L_getHealth(lua_State* L) {
    PushNum(L, PlayStateHealth_Get() * 2.0);
    return 1;
}

static int L_setHealth(lua_State* L) {
    PlayStateHealth_Set(Num(L, 1, 1.0f) * 0.5f);
    return 0;
}

static int L_addHealth(lua_State* L) {
    PlayStateHealth_Set(PlayStateHealth_Get() + Num(L, 1, 0.0f) * 0.5f);
    return 0;
}

static int L_getScore(lua_State* L) {
    lua_pushinteger(L, PlayStatePlayerInput_Score());
    return 1;
}

static int L_addScore(lua_State* L) {
    PlayStatePlayerInput_AddScore((int)Num(L, 1, 0.0f));
    return 0;
}

static int L_setScore(lua_State* L) {
    PlayStatePlayerInput_AddScore((int)Num(L, 1, 0.0f) - PlayStatePlayerInput_Score());
    return 0;
}

static int L_getMisses(lua_State* L) {
    lua_pushinteger(L, PlayStatePlayerInput_Misses());
    return 1;
}

static int L_getSongPosition(lua_State* L) {
    PushNum(L, PlayStateBeat_Time() * 1000.0);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Sons                                                                */
/* ------------------------------------------------------------------ */

static int TaggedFind(const char* tag) {
    for (int i = 0; i < LUA_TAGGED_SOUNDS; i++)
        if (taggedSounds[i].snd != NULL && !strcmp(taggedSounds[i].tag, tag)) return i;
    return -1;
}

static void TaggedDrop(int i) {
    taggedSounds[i].snd = NULL;
    taggedCount--;
}

static float SndLevel(void) {
    return RayGame_MusicVolumeLevel();
}

static void MusicStop(void) {
    if (!musicOn) return;
    StopMusicStream(luaMusic);
    UnloadMusicStream(luaMusic);
    musicOn = 0;
    musicFade.on = 0;
}

/* playMusic(som, volume, loop): music/<som>.ogg num stream proprio. */
static char MusicPlay(const char* name, float vol, char loop) {
    MusicStop();
    char rel[200], path[300];
    snprintf(rel, sizeof(rel), "music/%s.ogg", name);
    if (strstr(name, "..") != NULL || !LuaCore_Find(rel, path, sizeof(path))) return 0;
    luaMusic = LoadMusicStream(path);
    if (luaMusic.frameCount == 0) return 0;
    luaMusic.looping = loop;
    musicLoop = loop;
    musicVol = vol;
    SetMusicVolume(luaMusic, vol * SndLevel());
    PlayMusicStream(luaMusic);
    musicOn = 1;
    return 1;
}

static void FadeStart(SndFade* f, float dur, float from, float to, char stop) {
    const float rate = PlayStateAudio_Speed();
    f->from = from;
    f->to = to;
    f->t = 0.0f;
    f->dur = rate > 0.0f ? dur / rate : dur;
    f->stop = stop;
    f->on = 1;
}

/* Avanca o fade e devolve o volume (on = 0 no fim). */
static float FadeStep(SndFade* f, float dt) {
    f->t += dt;
    if (f->dur <= 0.0f || f->t >= f->dur) {
        f->on = 0;
        return f->to;
    }
    return f->from + (f->to - f->from) * (f->t / f->dur);
}

void LuaApi_DialogueMusic(const char* name, char start) {
    if (start) {   /* Psych: playMusic(musica, 0) + fadeIn(2, 0, 1) */
        if (MusicPlay(name, 0.0f, 1)) FadeStart(&musicFade, 2.0f, 0.0f, 1.0f, 0);
    } else if (musicOn) {
        FadeStart(&musicFade, 1.0f, musicVol, 0.0f, 1);
    }
}

/* playSound(som, volume, tag, loop) */
static int L_playSound(lua_State* L) {
    Sound* s = LuaObj_Sound(Str(L, 1));
    if (s == NULL) return 0;
    const float vol = Num(L, 2, 1.0f);
    SetSoundVolume(*s, vol * SndLevel());
    SetSoundPitch(*s, 1.0f);
    PlaySound(*s);
    if (lua_type(L, 3) != LUA_TSTRING || Str(L, 3)[0] == 0) return 0;
    int slot = TaggedFind(Str(L, 3));
    for (int i = 0; i < LUA_TAGGED_SOUNDS && slot < 0; i++)
        if (taggedSounds[i].snd == NULL) {
            slot = i;
            taggedCount++;
        }
    if (slot < 0) return 0;
    snprintf(taggedSounds[slot].tag, sizeof(taggedSounds[slot].tag), "%s", Str(L, 3));
    taggedSounds[slot].snd = s;
    taggedSounds[slot].vol = vol;
    taggedSounds[slot].pitch = 1.0f;
    taggedSounds[slot].loop = Bool(L, 4, 0);
    taggedSounds[slot].fade.on = 0;
    lua_pushstring(L, Str(L, 3));
    return 1;
}

static int L_stopSound(lua_State* L) {
    const int i = TaggedFind(Str(L, 1));
    if (i < 0) return 0;
    StopSound(*taggedSounds[i].snd);
    TaggedDrop(i);
    return 0;
}

static int L_playMusic(lua_State* L) {
    (void)MusicPlay(Str(L, 1), Num(L, 2, 1.0f), Bool(L, 3, 0));
    return 0;
}

/* op: 0 pause, 1 resume, 2 setVolume, 3 setPitch, 4 getVolume, 5 getPitch, 6 getTime, 7 setTime (ms).
 * Tag vazia = musica do playMusic (FlxG.sound.music). */
static int SoundOp(lua_State* L, int op) {
    const char* tag = Str(L, 1);
    if (tag[0] == 0 && musicOn) {
        switch (op) {
        case 0: PauseMusicStream(luaMusic); return 0;
        case 1: ResumeMusicStream(luaMusic); return 0;
        case 2: musicVol = Num(L, 2, 1.0f); SetMusicVolume(luaMusic, musicVol * SndLevel()); return 0;
        case 3: SetMusicPitch(luaMusic, Num(L, 2, 1.0f)); return 0;
        case 4: lua_pushnumber(L, musicVol); return 1;
        case 5: lua_pushinteger(L, 1); return 1;
        case 6: PushNum(L, GetMusicTimePlayed(luaMusic) * 1000.0); return 1;
        default: SeekMusicStream(luaMusic, Num(L, 2, 0.0f) / 1000.0f); return 0;
        }
    }
    const int i = TaggedFind(tag);
    if (i < 0) {
        if (op >= 4 && op <= 6) { lua_pushinteger(L, op == 5 ? 1 : 0); return 1; }
        return 0;
    }
    Sound* s = taggedSounds[i].snd;
    switch (op) {
    case 0: PauseSound(*s); return 0;
    case 1: ResumeSound(*s); return 0;
    case 2:
        taggedSounds[i].vol = Num(L, 2, 1.0f);
        SetSoundVolume(*s, taggedSounds[i].vol * SndLevel());
        return 0;
    case 3:
        taggedSounds[i].pitch = Num(L, 2, 1.0f);
        SetSoundPitch(*s, taggedSounds[i].pitch);
        return 0;
    case 4: lua_pushnumber(L, taggedSounds[i].vol); return 1;
    case 5: lua_pushnumber(L, taggedSounds[i].pitch); return 1;
    case 6: PushNum(L, GetSoundTimePlayed(*s) * 1000.0); return 1;
    default: SeekSound(*s, Num(L, 2, 0.0f) / 1000.0f); return 0;
    }
}

static int L_pauseSound(lua_State* L) { return SoundOp(L, 0); }
static int L_resumeSound(lua_State* L) { return SoundOp(L, 1); }
static int L_setSoundVolume(lua_State* L) { return SoundOp(L, 2); }
static int L_setSoundPitch(lua_State* L) { return SoundOp(L, 3); }
static int L_getSoundVolume(lua_State* L) { return SoundOp(L, 4); }
static int L_getSoundPitch(lua_State* L) { return SoundOp(L, 5); }
static int L_getSoundTime(lua_State* L) { return SoundOp(L, 6); }
static int L_setSoundTime(lua_State* L) { return SoundOp(L, 7); }

/* Fade do som com tag (ou da musica com tag vazia). */
static SndFade* FadeOf(const char* tag, float* cur) {
    if (tag[0] == 0) {
        *cur = musicVol;
        return musicOn ? &musicFade : NULL;
    }
    const int i = TaggedFind(tag);
    if (i < 0) return NULL;
    *cur = taggedSounds[i].vol;
    return &taggedSounds[i].fade;
}

static int L_soundFadeIn(lua_State* L) {
    float cur;
    SndFade* f = FadeOf(Str(L, 1), &cur);
    if (f != NULL) FadeStart(f, Num(L, 2, 1.0f), Num(L, 3, 0.0f), Num(L, 4, 1.0f), 0);
    return 0;
}

static int L_soundFadeOut(lua_State* L) {
    float cur;
    SndFade* f = FadeOf(Str(L, 1), &cur);
    if (f != NULL) FadeStart(f, Num(L, 2, 1.0f), cur, Num(L, 3, 0.0f), 0);
    return 0;
}

static int L_soundFadeCancel(lua_State* L) {
    float cur;
    SndFade* f = FadeOf(Str(L, 1), &cur);
    if (f != NULL) f->on = 0;
    return 0;
}

static int L_musicFadeIn(lua_State* L) {
    if (musicOn) FadeStart(&musicFade, Num(L, 1, 1.0f), Num(L, 2, 0.0f), Num(L, 3, 1.0f), 0);
    return 0;
}

static int L_musicFadeOut(lua_State* L) {
    if (musicOn) FadeStart(&musicFade, Num(L, 1, 1.0f), musicVol, Num(L, 2, 0.0f), 0);
    return 0;
}

static int L_luaSoundExists(lua_State* L) {
    lua_pushboolean(L, TaggedFind(Str(L, 1)) >= 0);
    return 1;
}

/* So roda com som de tag ou musica tocando: onSoundFinished, loop, fades e o stream da musica. */
void LuaApi_PollSounds(float dt) {
    if (musicOn) {
        UpdateMusicStream(luaMusic);
        if (musicFade.on) {
            musicVol = FadeStep(&musicFade, dt);
            SetMusicVolume(luaMusic, musicVol * SndLevel());
            if (!musicFade.on && musicFade.stop) MusicStop();
        }
        if (musicOn && !musicLoop && !IsMusicStreamPlaying(luaMusic)) MusicStop();
    }
    if (taggedCount <= 0) return;
    char tag[LUA_TAG_MAX];
    for (int i = 0; i < LUA_TAGGED_SOUNDS; i++) {
        if (taggedSounds[i].snd == NULL) continue;
        if (taggedSounds[i].fade.on) {
            taggedSounds[i].vol = FadeStep(&taggedSounds[i].fade, dt);
            SetSoundVolume(*taggedSounds[i].snd, taggedSounds[i].vol * SndLevel());
        }
        if (IsSoundPlaying(*taggedSounds[i].snd)) continue;
        memcpy(tag, taggedSounds[i].tag, sizeof(tag));
        if (taggedSounds[i].loop) PlaySound(*taggedSounds[i].snd);
        else TaggedDrop(i);
        LuaCore_CallSoundDone(tag);
    }
}

void LuaApi_Clear(void) {
    memset(taggedSounds, 0, sizeof(taggedSounds));
    taggedCount = 0;
    MusicStop();
}

static int L_precacheSound(lua_State* L) {
    (void)LuaObj_Sound(Str(L, 1));
    return 0;
}

static int L_precacheImage(lua_State* L) {
    (void)LuaObj_Precache(Str(L, 1));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Shaders                                                             */
/* ------------------------------------------------------------------ */

static int L_initLuaShader(lua_State* L) {
    lua_pushboolean(L, LuaShader_Init(Str(L, 1)) >= 0);
    return 1;
}

static int L_setSpriteShader(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    int s = LuaShader_Find(Str(L, 2));
    if (s < 0) s = LuaShader_Init(Str(L, 2));
    o->shader = (short)s;
    return 0;
}

static int L_removeSpriteShader(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) o->shader = -1;
    return 0;
}

static int L_setShaderFloat(lua_State* L) {
    const float v = Num(L, 3, 0.0f);
    LuaShader_SetUniform(Obj(L, 1), Str(L, 2), &v, 1);
    return 0;
}

static int L_setShaderFloatArray(lua_State* L) {
    if (lua_type(L, 3) != LUA_TTABLE) return 0;
    float v[4] = {0};
    lua_Integer n = luaL_len(L, 3);
    if (n > 4) n = 4;
    for (lua_Integer k = 1; k <= n; k++) {
        lua_geti(L, 3, k);
        v[k - 1] = (float)lua_tonumber(L, -1);
        lua_pop(L, 1);
    }
    LuaShader_SetUniform(Obj(L, 1), Str(L, 2), v, (int)n);
    return 0;
}

static int L_getShaderFloat(lua_State* L) {
    const LuaObj* o = Obj(L, 1);
    for (int i = 0; o != NULL && i < o->uniCount; i++)
        if (!strcmp(o->uni[i].name, Str(L, 2))) {
            lua_pushnumber(L, o->uni[i].v[0]);
            return 1;
        }
    lua_pushnil(L);
    return 1;
}

static int L_runHaxeCode(lua_State* L) {
    LuaShader_RunHaxe(L, Str(L, 1));
    return 0;
}

static int L_effect(lua_State* L) {
    const char* fn = lua_tostring(L, lua_upvalueindex(1));
    LuaShader_AddEffect(fn, lua_tostring(L, 1), Num(L, 2, 0.0f), Num(L, 3, 0.0f));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Utilidades                                                          */
/* ------------------------------------------------------------------ */

static int L_getRandomInt(lua_State* L) {
    const int lo = (int)Num(L, 1, 0.0f), hi = (int)Num(L, 2, 2147483647.0f);
    int excl[16], ne = 0;
    if (lua_type(L, 3) == LUA_TSTRING) {   /* "1,3,5" */
        for (const char* p = lua_tostring(L, 3); *p && ne < 16;) {
            char* end;
            const long v = strtol(p, &end, 10);
            if (end == p) { p++; continue; }
            excl[ne++] = (int)v;
            p = end;
        }
    }
    int v = lo;
    for (int tries = 0; tries < 32; tries++) {
        v = GetRandomValue(lo, hi);
        char bad = 0;
        for (int k = 0; k < ne && !bad; k++) bad = excl[k] == v;
        if (!bad) break;
    }
    lua_pushinteger(L, v);
    return 1;
}

static int L_getRandomFloat(lua_State* L) {
    const float lo = Num(L, 1, 0.0f), hi = Num(L, 2, 1.0f);
    lua_pushnumber(L, lo + (hi - lo) * ((float)GetRandomValue(0, 1000000) / 1000000.0f));
    return 1;
}

static int L_getRandomBool(lua_State* L) {
    lua_pushboolean(L, GetRandomValue(0, 9999) < (int)(Num(L, 1, 50.0f) * 100.0f));
    return 1;
}

static int L_getColorFromHex(lua_State* L) {
    const Color c = LuaProp_ColorFromHex(Str(L, 1));
    const unsigned int u = (unsigned)c.a << 24 | (unsigned)c.r << 16 | (unsigned)c.g << 8 | c.b;
    lua_pushinteger(L, (lua_Integer)(int)u);   /* FlxColor e Int com sinal */
    return 1;
}

static int L_debugPrint(lua_State* L) {
    if (debugPrints >= 20) return 0;   /* sem spam no log */
    char buf[256];
    size_t w = 0;
    const int n = lua_gettop(L);
    for (int i = 1; i <= n && w + 2 < sizeof(buf); i++) {
        const char* s = luaL_tolstring(L, i, NULL);
        w += (size_t)snprintf(buf + w, sizeof(buf) - w, "%s", s);
        lua_pop(L, 1);
    }
    buf[w] = 0;
    char line[320];
    snprintf(line, sizeof(line), "Lua (%s): %s", LuaCore_ScriptName(L), buf);
    Log_Info(line);
    debugPrints++;
    return 0;
}

/* close(): o script para de receber callbacks (fechado fora do callback). */
static int L_close(lua_State* L) {
    LuaCore_CloseScript(L);
    lua_pushboolean(L, 1);
    return 1;
}

int LuaApi_KeyCode(const char* name) {
    char up[24];
    size_t n = 0;
    for (; name[n] && n < sizeof(up) - 1; n++) up[n] = (char)toupper((unsigned char)name[n]);
    up[n] = 0;
    if (n == 1 && up[0] >= 'A' && up[0] <= 'Z') return KEY_A + (up[0] - 'A');
    static const struct { const char* n; int k; } keys[] = {
        {"SPACE", KEY_SPACE}, {"ENTER", KEY_ENTER}, {"ESCAPE", KEY_ESCAPE}, {"BACKSPACE", KEY_BACKSPACE},
        {"SHIFT", KEY_LEFT_SHIFT}, {"CONTROL", KEY_LEFT_CONTROL}, {"ALT", KEY_LEFT_ALT}, {"TAB", KEY_TAB},
        {"LEFT", KEY_LEFT}, {"RIGHT", KEY_RIGHT}, {"UP", KEY_UP}, {"DOWN", KEY_DOWN},
        {"ZERO", KEY_ZERO}, {"ONE", KEY_ONE}, {"TWO", KEY_TWO}, {"THREE", KEY_THREE}, {"FOUR", KEY_FOUR},
        {"FIVE", KEY_FIVE}, {"SIX", KEY_SIX}, {"SEVEN", KEY_SEVEN}, {"EIGHT", KEY_EIGHT}, {"NINE", KEY_NINE},
        {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4}, {"F5", KEY_F5}, {"F6", KEY_F6},
        {"F7", KEY_F7}, {"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (!strcmp(keys[i].n, up)) return keys[i].k;
    return 0;
}

/* keyJustPressed('left'/'accept'...): controles do jogo. */
static char ControlKey(const char* name, char mode) {
    static const char* const lanes[4] = {"left", "down", "up", "right"};
    for (int l = 0; l < 4; l++) {
        if (strcmp(name, lanes[l]) != 0) continue;
        return PlayStatePlayerInput_Lane(0, l, mode);
    }
    int k1 = 0, k2 = 0;
    if (!strcmp(name, "accept")) { k1 = KEY_ENTER; k2 = KEY_SPACE; }
    else if (!strcmp(name, "back")) { k1 = KEY_ESCAPE; k2 = KEY_BACKSPACE; }
    else if (!strcmp(name, "pause")) { k1 = KEY_ENTER; k2 = KEY_ESCAPE; }
    else if (!strcmp(name, "reset")) k1 = KEY_R;
    else if (!strcmp(name, "space")) k1 = KEY_SPACE;
    if (k1 == 0) return 0;
    if (mode == 0) return IsKeyPressed(k1) || (k2 && IsKeyPressed(k2));
    if (mode == 1) return IsKeyDown(k1) || (k2 && IsKeyDown(k2));
    return IsKeyReleased(k1) || (k2 && IsKeyReleased(k2));
}

static int L_keyJustPressed(lua_State* L) { lua_pushboolean(L, ControlKey(Str(L, 1), 0)); return 1; }
static int L_keyPressed(lua_State* L) { lua_pushboolean(L, ControlKey(Str(L, 1), 1)); return 1; }
static int L_keyReleased(lua_State* L) { lua_pushboolean(L, ControlKey(Str(L, 1), 2)); return 1; }

static int L_keyboardJustPressed(lua_State* L) {
    const int k = LuaApi_KeyCode(Str(L, 1));
    lua_pushboolean(L, k && IsKeyPressed(k));
    return 1;
}

static int L_keyboardPressed(lua_State* L) {
    const int k = LuaApi_KeyCode(Str(L, 1));
    lua_pushboolean(L, k && IsKeyDown(k));
    return 1;
}

static int L_keyboardReleased(lua_State* L) {
    const int k = LuaApi_KeyCode(Str(L, 1));
    lua_pushboolean(L, k && IsKeyReleased(k));
    return 1;
}

static int L_getMouseX(lua_State* L) { lua_pushnumber(L, GetMouseX()); return 1; }
static int L_getMouseY(lua_State* L) { lua_pushnumber(L, GetMouseY()); return 1; }
static int L_mouseClicked(lua_State* L) { lua_pushboolean(L, IsMouseButtonPressed(MOUSE_BUTTON_LEFT)); return 1; }
static int L_mousePressed(lua_State* L) { lua_pushboolean(L, IsMouseButtonDown(MOUSE_BUTTON_LEFT)); return 1; }
static int L_mouseReleased(lua_State* L) { lua_pushboolean(L, IsMouseButtonReleased(MOUSE_BUTTON_LEFT)); return 1; }

static int L_stringStartsWith(lua_State* L) {
    const char* s = Str(L, 1);
    const char* p = Str(L, 2);
    lua_pushboolean(L, strncmp(s, p, strlen(p)) == 0);
    return 1;
}

static int L_stringEndsWith(lua_State* L) {
    const char* s = Str(L, 1);
    const char* p = Str(L, 2);
    const size_t a = strlen(s), b = strlen(p);
    lua_pushboolean(L, a >= b && strcmp(s + a - b, p) == 0);
    return 1;
}

static int L_stringTrim(lua_State* L) {
    const char* s = Str(L, 1);
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) n--;
    lua_pushlstring(L, s, n);
    return 1;
}

static int L_stringSplit(lua_State* L) {
    const char* s = Str(L, 1);
    const char* sep = Str(L, 2);
    const size_t sl = strlen(sep);
    lua_newtable(L);
    int k = 1;
    for (;;) {
        const char* p = sl ? strstr(s, sep) : NULL;
        if (p == NULL) {
            lua_pushstring(L, s);
            lua_rawseti(L, -2, k);
            break;
        }
        lua_pushlstring(L, s, (size_t)(p - s));
        lua_rawseti(L, -2, k++);
        s = p + sl;
    }
    return 1;
}

static int L_callOnLuas(lua_State* L) {
    (void)LuaCore_CallGlobalFrom(Bool(L, 4, 1) ? NULL : L, Str(L, 1));
    return 0;
}

static int L_setOnLuas(lua_State* L) {
    LuaCore_SetGlobalAll(Str(L, 1), Num(L, 2, 0.0f));
    return 0;
}

static int L_clearEffects(lua_State* L) {
    LuaShader_AddEffect("clearEffects", lua_tostring(L, 1), 0.0f, 0.0f);
    return 0;
}

/* camFollow/scroll da Psych 1.0: o centro da camera do engine e o camFollow */
static int CamPoint(lua_State* L, char op) {   /* 0 = get x, 1 = get y, 2 = set, 3 = add */
    const PropRef rx = LuaProp_Resolve("camFollow.x"), ry = LuaProp_Resolve("camFollow.y");
    if (op < 2) {
        PushNum(L, LuaProp_Get(op ? &ry : &rx));
        return 1;
    }
    const double bx = op == 3 ? LuaProp_Get(&rx) : 0.0, by = op == 3 ? LuaProp_Get(&ry) : 0.0;
    LuaProp_Set(&rx, bx + Num(L, 1, 0.0f));
    LuaProp_Set(&ry, by + Num(L, 2, 0.0f));
    return 0;
}

static int L_getCameraX(lua_State* L) { return CamPoint(L, 0); }
static int L_getCameraY(lua_State* L) { return CamPoint(L, 1); }
static int L_setCameraPoint(lua_State* L) { return CamPoint(L, 2); }
static int L_addCameraPoint(lua_State* L) { return CamPoint(L, 3); }

/* getShaderInt/Bool/...Array: o que o script gravou no uniform do sprite */
static int ShaderGet(lua_State* L, char kind, char array) {   /* kind: n numero, i inteiro, b bool */
    const LuaObj* o = Obj(L, 1);
    const LuaUniform* u = NULL;
    for (int i = 0; o != NULL && i < o->uniCount && u == NULL; i++)
        if (!strcmp(o->uni[i].name, Str(L, 2))) u = &o->uni[i];
    if (u == NULL) { lua_pushnil(L); return 1; }
    const int n = array ? u->n : 1;
    if (array) lua_createtable(L, n, 0);
    for (int k = 0; k < n; k++) {
        if (kind == 'b') lua_pushboolean(L, u->v[k] != 0.0f);
        else if (kind == 'i') lua_pushinteger(L, (lua_Integer)u->v[k]);
        else lua_pushnumber(L, u->v[k]);
        if (array) lua_seti(L, -2, k + 1);
    }
    return 1;
}

static int L_getShaderInt(lua_State* L) { return ShaderGet(L, 'i', 0); }
static int L_getShaderBool(lua_State* L) { return ShaderGet(L, 'b', 0); }
static int L_getShaderFloatArray(lua_State* L) { return ShaderGet(L, 'n', 1); }
static int L_getShaderIntArray(lua_State* L) { return ShaderGet(L, 'i', 1); }
static int L_getShaderBoolArray(lua_State* L) { return ShaderGet(L, 'b', 1); }

/* getModSetting(save, mod): valor salvo no menu de Mods; senao o padrao de <mod>/data/settings.json. */
static void PushYy(lua_State* L, yyjson_val* v) {
    if (yyjson_is_bool(v)) lua_pushboolean(L, yyjson_get_bool(v));
    else if (yyjson_is_num(v)) PushNum(L, yyjson_get_num(v));
    else if (yyjson_is_str(v)) lua_pushstring(L, yyjson_get_str(v));
    else if (yyjson_is_obj(v)) {   /* keybind: {keyboard, gamepad} */
        lua_newtable(L);
        size_t i, max;
        yyjson_val *k, *x;
        yyjson_obj_foreach(v, i, max, k, x) {
            PushYy(L, x);
            lua_setfield(L, -2, yyjson_get_str(k));
        }
    } else lua_pushnil(L);
}

static int L_getModSetting(lua_State* L) {
    char root[300], path[512];
    const char* mod;
    if (lua_type(L, 2) == LUA_TSTRING) {
        mod = Str(L, 2);
        snprintf(root, sizeof(root), "assets/mods/%s", mod);
    } else {
        snprintf(root, sizeof(root), "%s", luaRootDir);
        mod = ModList_NameOfRoot(luaRootDir);
    }
    yyjson_val* saved = ModSettings_Saved(mod, Str(L, 1));
    if (saved != NULL) {
        PushYy(L, saved);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/data/settings.json", root);
    if ((root[0] == 0 || !FileExists(path)) && !LuaCore_Find("data/settings.json", path, sizeof(path))) {
        lua_pushnil(L);
        return 1;
    }
    yyjson_doc* doc = yyjson_read_file(path, YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS, NULL, NULL);
    yyjson_val* arr = doc ? yyjson_doc_get_root(doc) : NULL;
    yyjson_val* found = NULL;
    size_t i, max;
    yyjson_val* it;
    yyjson_arr_foreach(arr, i, max, it) {
        const char* save = yyjson_get_str(yyjson_obj_get(it, "save"));
        if (save != NULL && strcmp(save, Str(L, 1)) == 0) { found = yyjson_obj_get(it, "value"); break; }
    }
    PushYy(L, found);
    yyjson_doc_free(doc);
    return 1;
}

static int L_loadMultipleFrames(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL) return 0;
    if (lua_type(L, 2) == LUA_TTABLE) {
        lua_geti(L, 2, 1);
        if (lua_type(L, -1) == LUA_TSTRING) LuaObj_LoadImage(o, lua_tostring(L, -1), 1);
        lua_pop(L, 1);
    } else if (lua_type(L, 2) == LUA_TSTRING) {
        LuaObj_LoadImage(o, Str(L, 2), 1);
    }
    return 0;
}

/* makeFlxAnimateSprite: sem Animate atlas, vira sprite vazio (o script segue mexendo nele). */
static int L_makeFlxAnimateSprite(lua_State* L) {
    LuaObj* o = LuaObj_Make(Str(L, 1), LOBJ_SPRITE);
    if (o == NULL) return 0;
    o->x = Num(L, 2, 0.0f);
    o->y = Num(L, 3, 0.0f);
    return 0;
}

/* Fluxo: pedidos atendidos pelo PlayState no proximo frame (fora do callback). */
static int Request(lua_State* L, int kind) {
    LuaCore_Request(kind);
    lua_pushboolean(L, 1);
    return 1;
}

static int L_endSong(lua_State* L) { return Request(L, PLAYSTATE_LUA_REQ_END); }
static int L_restartSong(lua_State* L) { return Request(L, PLAYSTATE_LUA_REQ_RESTART); }
static int L_exitSong(lua_State* L) { return Request(L, PLAYSTATE_LUA_REQ_EXIT); }

/* startVideo sem suporte: como a Psych sem video (startAndEnd), segue o fim ou a contagem. */
static int L_mediaSkipped(lua_State* L) {
    LuaCore_MediaSkipped();
    lua_pushboolean(L, 1);
    return 1;
}

static int L_startCountdown(lua_State* L) {
    LuaCore_StartCountdown();
    lua_pushboolean(L, 1);
    return 1;
}

/* startDialogue(arquivo, musica) */
static int L_startDialogue(lua_State* L) {
    lua_pushboolean(L, LuaCore_StartDialogue(Str(L, 1), lua_isnoneornil(L, 2) ? NULL : Str(L, 2)));
    return 1;
}

/* loadSong(nome, dificuldade): sem nome = a mesma musica (restart). */
static int L_loadSong(lua_State* L) {
    const char* name = lua_isnoneornil(L, 1) ? "" : Str(L, 1);
    if (name[0] == 0) return Request(L, PLAYSTATE_LUA_REQ_RESTART);
    LuaCore_LoadSong(name, lua_type(L, 2) == LUA_TNUMBER ? (int)lua_tonumber(L, 2) : -1);
    lua_pushboolean(L, 1);
    return 1;
}

static int L_addLuaScript(lua_State* L) {
    lua_pushboolean(L, LuaCore_AddScript(Str(L, 1), Bool(L, 2, 0)));
    return 1;
}

static int L_removeLuaScript(lua_State* L) {
    lua_pushboolean(L, LuaCore_RemoveScript(Str(L, 1)) > 0);
    return 1;
}

static int L_isRunning(lua_State* L) {
    lua_pushboolean(L, LuaCore_IsRunning(Str(L, 1)));
    return 1;
}

static int L_getRunningScripts(lua_State* L) {
    LuaCore_PushRunning(L);
    return 1;
}

/* setBlendMode(obj, 'add'/'multiply'/...) */
static int L_setBlendMode(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o != NULL) o->blend = (uint8_t)LuaObj_BlendOf(Str(L, 2));
    lua_pushboolean(L, o != NULL);
    return 1;
}

static float Field(lua_State* L, int idx, const char* key, float def) {
    lua_getfield(L, idx, key);
    const float v = Num(L, -1, def);
    lua_pop(L, 1);
    return v;
}

/* createCamera(nome, {x, y, width, height, zoom}): so existe; addCamera poe na tela. */
static int L_createCamera(lua_State* L) {
    LuaCamera* c = LuaCam_At(LuaCam_Create(Str(L, 1)));
    if (c == NULL) return 0;
    if (lua_istable(L, 2)) {
        c->x = Field(L, 2, "x", 0.0f);
        c->y = Field(L, 2, "y", 0.0f);
        c->w = Field(L, 2, "width", 0.0f);
        c->h = Field(L, 2, "height", 0.0f);
        c->zoom = Field(L, 2, "zoom", 0.0f);
        if (c->zoom <= 0.0f) c->zoom = 1.0f;   /* Flixel: 0 = zoom padrao */
    }
    return 0;
}

/* addCamera(nome, posicao): FlxG.cameras.insert; [0 camGame, 1 camHUD, 2 camOther]. Sem posicao = topo. */
static int L_addCamera(lua_State* L) {
    const int pos = lua_isnoneornil(L, 2) ? 99 : (int)Num(L, 2, 99.0f);
    LuaCam_SetAdded(LuaCam_Find(Str(L, 1)), 1, pos <= 1 ? 1 : pos == 2 ? 2 : 3);
    return 0;
}

static int L_removeCamera(lua_State* L) {
    LuaCam_SetAdded(LuaCam_Find(Str(L, 1)), 0, 0);
    return 0;
}

static int CamFilterIndex(const char* cam) {
    const LuaCam c = CamOf(cam);
    return c == LCAM_GAME ? 0 : c == LCAM_HUD ? 1 : -1;
}

/* setCameraShader(cam, shader, index): index nomeia o filtro (setShaderFloat(index, ...)) */
static int L_setCameraShader(lua_State* L) {
    lua_pushboolean(L, LuaShader_CamAdd(CamFilterIndex(Str(L, 1)), Str(L, 2),
                                        lua_isnoneornil(L, 3) ? NULL : Str(L, 3)));
    return 1;
}

static int L_removeCameraShader(lua_State* L) {
    lua_pushboolean(L, LuaShader_CamRemove(CamFilterIndex(Str(L, 1)), Str(L, 2)));
    return 1;
}

static int L_openCustomSubstate(lua_State* L) {
    LuaCore_OpenSubstate(Str(L, 1), Bool(L, 2, 0));
    return 0;
}

static int L_closeCustomSubstate(lua_State* L) {
    lua_pushboolean(L, LuaCore_CloseSubstate());
    return 1;
}

static int L_insertToCustomSubstate(lua_State* L) {
    LuaObj* o = Obj(L, 1);
    if (o == NULL || !LuaCore_SubstateOpen()) { lua_pushboolean(L, 0); return 1; }
    LuaObj_Add(o, 1);   /* o substate desenha por cima: frente da camera do sprite */
    lua_pushboolean(L, 1);
    return 1;
}

static int L_getHits(lua_State* L) {
    LuaProp_Push(L, "songHits");
    return 1;
}

static int L_getPlaybackSpeed(lua_State* L) {
    LuaProp_Push(L, "playbackRate");
    return 1;
}

static int L_getMaxHealth(lua_State* L) {
    lua_pushinteger(L, 2);   /* Psych: vida 0..2 */
    return 1;
}

static int L_zero(lua_State* L) {
    lua_pushinteger(L, 0);
    return 1;
}

static int L_nop(lua_State* L) {
    (void)L;
    return 0;
}

static int L_false(lua_State* L) {
    lua_pushboolean(L, 0);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Registro                                                            */
/* ------------------------------------------------------------------ */

static const luaL_Reg api[] = {
    {"makeLuaSprite", L_makeLuaSprite}, {"makeAnimatedLuaSprite", L_makeAnimatedLuaSprite},
    {"loadGraphic", L_loadGraphic}, {"loadFrames", L_loadFrames},
    {"makeGraphic", L_makeGraphic}, {"luaSpriteMakeGraphic", L_makeGraphic},
    {"addAnimationByPrefix", L_addAnimationByPrefix}, {"luaSpriteAddAnimationByPrefix", L_addAnimationByPrefix},
    {"addAnimationByIndices", L_addAnimationByIndices}, {"luaSpriteAddAnimationByIndices", L_addAnimationByIndices},
    {"addAnimationByIndicesLoop", L_addAnimationByIndicesLoop}, {"addAnimation", L_addAnimation},
    {"addOffset", L_addOffset}, {"objectPlayAnimation", L_playAnim}, {"luaSpritePlayAnimation", L_playAnim},
    {"playAnim", L_playAnim}, {"setScrollFactor", L_setScrollFactor}, {"setLuaSpriteScrollFactor", L_setScrollFactor},
    {"addLuaSprite", L_addLuaSprite}, {"removeLuaSprite", L_removeLuaSprite},
    {"scaleObject", L_scaleObject}, {"scaleLuaSprite", L_scaleObject}, {"setGraphicSize", L_setGraphicSize},
    {"updateHitbox", L_updateHitbox}, {"screenCenter", L_screenCenter},
    {"setObjectCamera", L_setObjectCamera}, {"setLuaSpriteCamera", L_setObjectCamera},
    {"setObjectOrder", L_setObjectOrder}, {"getObjectOrder", L_getObjectOrder},
    {"luaSpriteExists", L_luaSpriteExists}, {"luaTextExists", L_luaTextExists},
    {"setPropertyLuaSprite", L_setPropertyLuaSprite}, {"getPropertyLuaSprite", L_getPropertyLuaSprite},
    {"getMidpointX", L_getMidpointX}, {"getMidpointY", L_getMidpointY},
    {"getGraphicMidpointX", L_getMidpointX}, {"getGraphicMidpointY", L_getMidpointY},
    {"getScreenPositionX", L_getMidpointX}, {"getScreenPositionY", L_getMidpointY},
    {"makeLuaText", L_makeLuaText}, {"addLuaText", L_addLuaText}, {"removeLuaText", L_removeLuaSprite},
    {"setTextString", L_setTextString}, {"setTextSize", L_setTextSize}, {"setTextWidth", L_setTextWidth},
    {"setTextBorder", L_setTextBorder}, {"setTextColor", L_setTextColor}, {"setTextFont", L_setTextFont},
    {"setTextAlignment", L_setTextAlignment}, {"getTextString", L_getTextString}, {"getTextSize", L_getTextSize},
    {"getTextWidth", L_getTextWidth},
    {"setProperty", L_setProperty}, {"getProperty", L_getProperty},
    {"setPropertyFromGroup", L_setPropertyFromGroup}, {"getPropertyFromGroup", L_getPropertyFromGroup},
    {"setPropertyFromClass", L_setPropertyFromClass}, {"getPropertyFromClass", L_getPropertyFromClass},
    {"setVar", L_setVar}, {"getVar", L_getVar},
    {"doTweenX", L_doTweenX}, {"doTweenY", L_doTweenY}, {"doTweenAngle", L_doTweenAngle},
    {"doTweenAlpha", L_doTweenAlpha}, {"doTweenZoom", L_doTweenZoom}, {"doTweenColor", L_doTweenColor},
    {"noteTweenX", L_noteTweenX}, {"noteTweenY", L_noteTweenY}, {"noteTweenAngle", L_noteTweenAngle},
    {"noteTweenAlpha", L_noteTweenAlpha}, {"noteTweenScaleX", L_noteTweenScaleX}, {"noteTweenScaleY", L_noteTweenScaleY},
    {"noteTweenDirection", L_noteTweenDirection},
    {"cancelTween", L_cancelTween}, {"runTimer", L_runTimer}, {"cancelTimer", L_cancelTimer},
    {"cameraShake", L_cameraShake}, {"cameraFlash", L_cameraFlash}, {"cameraFade", L_cameraFlash},
    {"cameraSetTarget", L_cameraSetTarget},
    {"characterPlayAnim", L_characterPlayAnim}, {"characterDance", L_characterDance},
    {"getCharacterX", L_getCharacterX}, {"getCharacterY", L_getCharacterY},
    {"setCharacterX", L_setCharacterX}, {"setCharacterY", L_setCharacterY},
    {"addCharacterToList", L_addCharacterToList}, {"triggerEvent", L_triggerEvent},
    {"getHealth", L_getHealth}, {"setHealth", L_setHealth}, {"addHealth", L_addHealth},
    {"getScore", L_getScore}, {"addScore", L_addScore}, {"setScore", L_setScore}, {"getMisses", L_getMisses},
    {"getSongPosition", L_getSongPosition},
    {"playSound", L_playSound}, {"stopSound", L_stopSound}, {"precacheSound", L_precacheSound},
    {"precacheMusic", L_precacheSound}, {"precacheImage", L_precacheImage},
    {"initLuaShader", L_initLuaShader}, {"setSpriteShader", L_setSpriteShader},
    {"removeSpriteShader", L_removeSpriteShader}, {"setShaderFloat", L_setShaderFloat},
    {"setShaderInt", L_setShaderFloat}, {"setShaderFloatArray", L_setShaderFloatArray},
    {"getShaderFloat", L_getShaderFloat}, {"runHaxeCode", L_runHaxeCode},
    {"getRandomInt", L_getRandomInt}, {"getRandomFloat", L_getRandomFloat}, {"getRandomBool", L_getRandomBool},
    {"getColorFromHex", L_getColorFromHex}, {"debugPrint", L_debugPrint}, {"close", L_close},
    {"keyJustPressed", L_keyJustPressed}, {"keyPressed", L_keyPressed}, {"keyReleased", L_keyReleased},
    {"keyboardJustPressed", L_keyboardJustPressed}, {"keyboardPressed", L_keyboardPressed},
    {"keyboardReleased", L_keyboardReleased},
    {"getMouseX", L_getMouseX}, {"getMouseY", L_getMouseY}, {"mouseClicked", L_mouseClicked},
    {"mousePressed", L_mousePressed}, {"mouseReleased", L_mouseReleased},
    {"stringStartsWith", L_stringStartsWith}, {"stringEndsWith", L_stringEndsWith},
    {"stringTrim", L_stringTrim}, {"stringSplit", L_stringSplit},
    {"callOnLuas", L_callOnLuas}, {"setOnLuas", L_setOnLuas}, {"clearEffects", L_clearEffects},
    {"clearShadersFromCamera", L_clearEffects},
    {"callOnScripts", L_callOnLuas}, {"setOnScripts", L_setOnLuas},
    {"FlxColor", L_getColorFromHex}, {"getColorFromName", L_getColorFromHex},
    {"getColorFromString", L_getColorFromHex},
    {"doTweenScale", L_doTweenScale}, {"startTween", L_startTween},
    {"getCameraScrollX", L_getCameraX}, {"getCameraScrollY", L_getCameraY},
    {"getCameraFollowX", L_getCameraX}, {"getCameraFollowY", L_getCameraY},
    {"setCameraScroll", L_setCameraPoint}, {"setCameraFollowPoint", L_setCameraPoint},
    {"addCameraScroll", L_addCameraPoint}, {"addCameraFollowPoint", L_addCameraPoint},
    {"getShaderInt", L_getShaderInt}, {"getShaderBool", L_getShaderBool},
    {"getShaderFloatArray", L_getShaderFloatArray}, {"getShaderIntArray", L_getShaderIntArray},
    {"getShaderBoolArray", L_getShaderBoolArray}, {"getModSetting", L_getModSetting},
    {"loadMultipleFrames", L_loadMultipleFrames}, {"makeFlxAnimateSprite", L_makeFlxAnimateSprite},
    {"pauseSound", L_pauseSound}, {"resumeSound", L_resumeSound}, {"setSoundVolume", L_setSoundVolume},
    {"getSoundVolume", L_getSoundVolume}, {"setSoundPitch", L_setSoundPitch}, {"getSoundPitch", L_getSoundPitch},
    {"luaSoundExists", L_luaSoundExists},
    {"endSong", L_endSong}, {"restartSong", L_restartSong}, {"exitSong", L_exitSong},
    {"startVideo", L_mediaSkipped}, {"startDialogue", L_startDialogue}, {"startCountdown", L_startCountdown},
    {"loadSong", L_loadSong}, {"addLuaScript", L_addLuaScript}, {"removeLuaScript", L_removeLuaScript},
    {"isRunning", L_isRunning}, {"getRunningScripts", L_getRunningScripts}, {"setBlendMode", L_setBlendMode},
    {"createCamera", L_createCamera}, {"addCamera", L_addCamera}, {"removeCamera", L_removeCamera},
    {"setCameraShader", L_setCameraShader}, {"removeCameraShader", L_removeCameraShader},
    {"playMusic", L_playMusic}, {"soundFadeIn", L_soundFadeIn}, {"soundFadeOut", L_soundFadeOut},
    {"soundFadeCancel", L_soundFadeCancel}, {"musicFadeIn", L_musicFadeIn}, {"musicFadeOut", L_musicFadeOut},
    {"getSoundTime", L_getSoundTime}, {"setSoundTime", L_setSoundTime},
    {"openCustomSubstate", L_openCustomSubstate}, {"closeCustomSubstate", L_closeCustomSubstate},
    {"insertToCustomSubstate", L_insertToCustomSubstate},
    {"getHits", L_getHits}, {"getPlaybackSpeed", L_getPlaybackSpeed}, {"getMaxHealth", L_getMaxHealth},
    {NULL, NULL}
};

/* Sem equivalente no engine: existem para o script nao quebrar. */
static const char* const nops[] = {
    "setTextItalic", "removeFromGroup", "updateHitboxFromGroup", "setHealthBarColors",
    "setTimeBarColors", "addMisses", "addHits", "addCombo", "addNPS", "setMisses", "setHits",
    "setRatingPercent", "setRatingName", "setRatingFC", "changePresence", "addHaxeLibrary", "runHaxeFunction",
    "setShaderSampler2D", "setShaderBool", "setShaderBoolArray", "setShaderIntArray",
    "changeCursor", "setGlobalFromScript", "loopTheSong",
    "setPlaybackSpeed", "addPlaybackSpeed", "changeMaxHealth", "addTiltshiftEffect", "addInvertEffect",
    "addGlitchShader", "luaTrace", "callScript", "setRatingString", "resetCamCache", "loadScript",
    "doChromaticPulse", "addHScript", "removeHScript", "callOnHScript", "setOnHScript", "addInstance",
    "callMethod", "callMethodFromClass", "createInstance", "instanceArg", "addToGroup",
    "setTextAutoSize", "setTextHeight", "updateScoreText", "unlockAchievement", "changeDiscordPresence",
    "changeDiscordClientID", "loadAnimateAtlas", "addAnimationBySymbol", "addAnimationBySymbolIndices",
};
static const char* const falses[] = {
    "objectsOverlap", "getPixelColor", "getGlobalFromScript", "getTextFont", "achievementExists",
    "isAchievementUnlocked",
};
/* Getters numericos sem equivalente: 0 (false quebraria contas no script). */
static const char* const zeros[] = {
    "getAchievementScore", "setAchievementScore", "addAchievementScore",
};
static const char* const effects[] = {
    "addChromaticAbberationEffect", "addScanlineEffect", "addScanLineEffect", "addGrainEffect", "addVCREffect",
    "addWiggleEffect", "addGlitchEffect", "addPulseEffect", "addDistortionEffect", "addGreyscaleEffect",
    "addGrayscaleEffect", "add3DEffect", "addBloomEffect", "addBlockedGlitchEffect",
};

/* LuaJIT/5.1 que os mods usam; require("mods/scripts/x") resolvido pela raiz do mod. */
static const char kCompat[] =
    "unpack = unpack or table.unpack\n"
    "loadstring = loadstring or load\n"
    "table.getn = table.getn or function(t) return #t end\n"
    "math.pow = math.pow or function(a, b) return a ^ b end\n"
    "math.mod = math.mod or math.fmod\n"
    "string.gfind = string.gfind or string.gmatch\n"
    /* LuaJIT: random(m, n) com m > n e random(0) nao dao erro; floats sao truncados */
    "do local r = math.random\n"
    "  math.random = function(a, b)\n"
    "    if a == nil then return r() end\n"
    "    a = math.floor(a)\n"
    "    if b == nil then if a < 1 then return 1 end return r(a) end\n"
    "    b = math.floor(b)\n"
    "    if a > b then a, b = b, a end\n"
    "    return r(a, b)\n"
    "  end\n"
    "end\n"
    "bit = bit or {band=function(a,b) return math.tointeger(a) & math.tointeger(b) end,"
    " bor=function(a,b) return math.tointeger(a) | math.tointeger(b) end,"
    " bxor=function(a,b) return math.tointeger(a) ~ math.tointeger(b) end,"
    " lshift=function(a,b) return math.tointeger(a) << math.tointeger(b) end,"
    " rshift=function(a,b) return math.tointeger(a) >> math.tointeger(b) end}\n"
    "local root = ...\n"
    "table.insert(package.searchers, 2, function(name)\n"
    "  local rel = name:gsub('^mods/', ''):gsub('%.lua$', '')\n"
    "  for _, base in ipairs({root .. '/', 'assets/', ''}) do\n"
    "    local f = base .. rel .. '.lua'\n"
    "    local h = io.open(f, 'r')\n"
    "    if h then h:close(); return assert(loadfile(f)), f end\n"
    "  end\n"
    "  return nil\n"
    "end)\n";

void LuaApi_Register(lua_State* L) {
    lua_pushglobaltable(L);
    luaL_setfuncs(L, api, 0);
    for (size_t i = 0; i < sizeof(nops) / sizeof(nops[0]); i++) {
        lua_pushcfunction(L, L_nop);
        lua_setfield(L, -2, nops[i]);
    }
    for (size_t i = 0; i < sizeof(falses) / sizeof(falses[0]); i++) {
        lua_pushcfunction(L, L_false);
        lua_setfield(L, -2, falses[i]);
    }
    for (size_t i = 0; i < sizeof(zeros) / sizeof(zeros[0]); i++) {
        lua_pushcfunction(L, L_zero);
        lua_setfield(L, -2, zeros[i]);
    }
    for (size_t i = 0; i < sizeof(effects) / sizeof(effects[0]); i++) {
        lua_pushstring(L, effects[i]);
        lua_pushcclosure(L, L_effect, 1);
        lua_setfield(L, -2, effects[i]);
    }
    lua_pop(L, 1);
    LuaIo_Register(L);
    if (luaL_loadbufferx(L, kCompat, sizeof(kCompat) - 1, "=compat", "t") == LUA_OK) {
        lua_pushstring(L, luaRootDir[0] ? luaRootDir : "assets");
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
    } else {
        lua_pop(L, 1);
    }
    debugPrints = 0;
}
