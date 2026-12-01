/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaShaders.c - shaders dos scripts: initLuaShader/setSpriteShader/setShaderFloat,
 * filtros de camera (camGame/camHUD.setFilters do runHaxeCode) e os add*Effect do JS Engine.
 *
 * runHaxeCode nao tem interpretador Haxe: um leitor de padroes cobre o que os mods usam
 * (createRuntimeShader, setFloat, setFilters([new ShaderFilter(...)]), getLuaObject(..).shader = x, setVar).
 * Filtro de camera custa 1 passe por shader e so existe enquanto ha filtro ligado.
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"
#include "scenes/gameplay/script/PlayStateLua.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "rlgl.h"
#include "Game.h"
#include "GameData.h"
#include "core/Log.h"
#include "rendering/shaders/ShaderFx.h"

#define LUA_SHADERS_MAX 32
#define LUA_FILTERS_MAX 4
#define HX_NAMES_MAX 32

typedef struct {
    char name[64];
    FlixelShader fs;
} LuaShader;

typedef struct {
    char name[32];
    short obj;          /* objeto que guarda os uniforms (sprite ou shader de runtime escondido) */
    char str[64];       /* var x = "texto" */
} HxName;

static LuaShader shaders[LUA_SHADERS_MAX];
static int shaderCount;
static short filters[2][LUA_FILTERS_MAX];   /* [camGame, camHUD] -> objetos */
static int filterCount[2];
static HxName hxNames[HX_NAMES_MAX];
static int hxCount;
static RenderTexture2D passRT[2];
static char hudFiltering;
static unsigned int layerFbo;   /* alvo ativo no Begin (canvas, ou a foto da pausa) */

/* ------------------------------------------------------------------ */
/* Shaders                                                             */
/* ------------------------------------------------------------------ */

int LuaShader_Find(const char* name) {
    for (int i = 0; i < shaderCount; i++)
        if (strcmp(shaders[i].name, name) == 0) return shaders[i].fs.ok ? i : -1;
    return -1;
}

int LuaShader_Init(const char* name) {
    if (!gameOptions.shaders || name == NULL || name[0] == 0) return -1;
    for (int i = 0; i < shaderCount; i++)
        if (strcmp(shaders[i].name, name) == 0) return shaders[i].fs.ok ? i : -1;
    if (shaderCount >= LUA_SHADERS_MAX) return -1;
    LuaShader* s = &shaders[shaderCount++];
    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", name);
    char rel[128], path[300];
    snprintf(rel, sizeof(rel), "shaders/%s.frag", name);
    if (!LuaCore_Find(rel, path, sizeof(path))) {
        Log_WarnF("Lua: shader nao encontrado: %s", name);
        return -1;
    }
    s->fs = FlixelShader_LoadFile(path);
    if (!s->fs.ok) {
        Log_WarnF("Lua: shader nao compilou: %s", name);
        return -1;
    }
    return shaderCount - 1;
}

static FlixelShader* LuaShader_Get(int i) {
    return (i >= 0 && i < shaderCount && shaders[i].fs.ok) ? &shaders[i].fs : NULL;
}

void LuaShader_SetUniform(LuaObj* o, const char* name, const float* v, int n) {
    if (o == NULL || n < 1 || n > 4) return;
    LuaUniform* u = NULL;
    for (int i = 0; i < o->uniCount && u == NULL; i++)
        if (strcmp(o->uni[i].name, name) == 0) u = &o->uni[i];
    if (u == NULL) {
        if (o->uniCount >= LUAOBJ_UNIFORMS) return;
        u = &o->uni[o->uniCount++];
        snprintf(u->name, sizeof(u->name), "%s", name);
        u->locProg = 0;
    }
    memcpy(u->v, v, sizeof(float) * (size_t)n);
    u->n = (uint8_t)n;
}

void LuaShader_Begin(LuaObj* o, float texW, float texH) {
    FlixelShader* fs = LuaShader_Get(o->shader);
    if (fs == NULL) return;
    rlDrawRenderBatchActive();   /* uniforms sao do programa: o sprite anterior com o mesmo shader ja desenha */
    static const int types[5] = {0, SHADER_UNIFORM_FLOAT, SHADER_UNIFORM_VEC2, SHADER_UNIFORM_VEC3, SHADER_UNIFORM_VEC4};
    for (int i = 0; i < o->uniCount; i++) {
        LuaUniform* u = &o->uni[i];
        if (u->locProg != fs->sh.id) {
            u->loc = GetShaderLocation(fs->sh, u->name);
            u->locProg = fs->sh.id;
        }
        if (u->loc >= 0) SetShaderValue(fs->sh, u->loc, u->v, types[u->n]);
    }
    FlixelShader_BeginDraw(fs, texW, texH);
}

void LuaShader_End(const LuaObj* o) {
    FlixelShader_EndDraw(LuaShader_Get(o->shader));
}

/* ------------------------------------------------------------------ */
/* add*Effect (JS Engine) -> ShaderFx                                  */
/* ------------------------------------------------------------------ */

void LuaShader_AddEffect(const char* fn, const char* cam, float a, float b) {
    (void)b;
    const char* f = fn + 3;   /* depois de "add" */
    if (!strcmp(fn, "clearEffects") || !strcmp(fn, "clearShadersFromCamera")) {
        ShaderFx_Reset();
        ShaderFx_SetBackgroundWave(0.0f, 0.0f);
        return;
    }
    /* alvo que e um sprite (addGlitchEffect('bg', ...)): ondulacao so nele */
    LuaObj* o = cam != NULL ? LuaObj_Find(cam) : NULL;
    if (o != NULL) {
        o->glitch = 1;
        ShaderFx_SetBackgroundWave(0.35f, 1.0f);
        return;
    }
    if (!strncmp(f, "VCR", 3)) ShaderFx_Push(SHADERFX_TV, 0.6f, 1.0f);
    else if (!strncmp(f, "Scan", 4) || !strncmp(f, "Grain", 5)) ShaderFx_Push(SHADERFX_TV, 0.3f, 1.0f);
    else if (!strncmp(f, "Bloom", 5)) ShaderFx_Push(SHADERFX_BLOOM, a > 0.0f ? (a > 1.0f ? 1.0f : a) : 0.35f, 1.0f);
    else if (!strncmp(f, "Chromatic", 9)) ShaderFx_Push(SHADERFX_CHROMATIC, a > 0.0f ? (a * 100.0f > 1.0f ? 1.0f : a * 100.0f) : 0.5f, 0.0f);
    else if (!strncmp(f, "Glitch", 6) || !strncmp(f, "Blocked", 7)) ShaderFx_Push(SHADERFX_GLITCH, 0.5f, 1.0f);
    else if (!strncmp(f, "Gr", 2)) ShaderFx_Push(SHADERFX_GRAYSCALE, 1.0f, 0.0f);
    else if (!strncmp(f, "Pulse", 5)) ShaderFx_Push(SHADERFX_PULSE, 0.5f, 1.0f);
    else if (!strncmp(f, "Distortion", 10) || !strncmp(f, "Wiggle", 6)) ShaderFx_Push(SHADERFX_DISTORTION, 0.5f, 1.0f);
    else if (!strncmp(f, "3D", 2)) ShaderFx_Push(SHADERFX_DEPTH, 0.5f, 1.0f);
}

/* ------------------------------------------------------------------ */
/* runHaxeCode                                                         */
/* ------------------------------------------------------------------ */

static HxName* HxFind(const char* name, char create) {
    for (int i = 0; i < hxCount; i++)
        if (strcmp(hxNames[i].name, name) == 0) return &hxNames[i];
    if (!create || hxCount >= HX_NAMES_MAX) return NULL;
    HxName* h = &hxNames[hxCount++];
    memset(h, 0, sizeof(*h));
    snprintf(h->name, sizeof(h->name), "%s", name);
    h->obj = -1;
    return h;
}

static const char* SkipWs(const char* p) {
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char* ReadIdent(const char* p, char* out, size_t cap) {
    size_t n = 0;
    while ((isalnum((unsigned char)*p) || *p == '_') && n + 1 < cap) out[n++] = *p++;
    out[n] = 0;
    return p;
}

/* Argumento: "texto", 'texto' ou um nome (var x = "texto"). */
static const char* ReadArg(const char* p, char* out, size_t cap) {
    p = SkipWs(p);
    out[0] = 0;
    if (*p == '"' || *p == '\'') {
        const char q = *p++;
        size_t n = 0;
        while (*p && *p != q && n + 1 < cap) out[n++] = *p++;
        out[n] = 0;
        return *p == q ? p + 1 : p;
    }
    char id[32];
    p = ReadIdent(p, id, sizeof(id));
    const HxName* h = HxFind(id, 0);
    snprintf(out, cap, "%s", h && h->str[0] ? h->str : id);
    return p;
}

/* Objeto dono dos uniforms de "game.getLuaObject('tag')" ou de um nome de shader de runtime. */
static short HxObjOf(const char* p) {
    p = SkipWs(p);
    if (!strncmp(p, "game.getLuaObject(", 18)) {
        char tag[LUA_TAG_MAX];
        ReadArg(p + 18, tag, sizeof(tag));
        const LuaObj* o = LuaObj_Find(tag);
        return o ? (short)LuaObj_Index(o) : -1;
    }
    char id[32];
    ReadIdent(p, id, sizeof(id));
    const HxName* h = HxFind(id, 0);
    return h ? h->obj : -1;
}

static void HxSetFilters(int cam, const char* p) {
    filterCount[cam] = 0;
    const char* end = strchr(p, ']');
    for (const char* q = strstr(p, "ShaderFilter("); q != NULL && (end == NULL || q < end);
         q = strstr(q + 13, "ShaderFilter(")) {
        const short obj = HxObjOf(q + 13);
        const LuaObj* o = LuaObj_At(obj);
        if (o != NULL && LuaShader_Get(o->shader) != NULL && filterCount[cam] < LUA_FILTERS_MAX)
            filters[cam][filterCount[cam]++] = obj;
    }
}

static void HxStatement(lua_State* L, const char* st) {
    st = SkipWs(st);
    if (!strncmp(st, "var ", 4)) st = SkipWs(st + 4);
    char id[32];
    const char* p = ReadIdent(st, id, sizeof(id));
    p = SkipWs(p);

    if (!strcmp(id, "game")) {
        if (!strncmp(p, ".initLuaShader(", 15)) {
            char name[64];
            ReadArg(p + 15, name, sizeof(name));
            (void)LuaShader_Init(name);
        } else if (!strncmp(p, ".camGame.setFilters(", 20) || !strncmp(p, ".camHUD.setFilters(", 19)) {
            HxSetFilters(p[4] == 'H' ? 1 : 0, p);
        } else if (!strncmp(p, ".getLuaObject(", 14)) {
            char tag[LUA_TAG_MAX];
            const char* q = ReadArg(p + 14, tag, sizeof(tag));
            q = SkipWs(q);
            if (*q == ')') q++;
            if (!strncmp(q, ".shader", 7)) {
                q = SkipWs(q + 7);
                if (*q == '=') {   /* getLuaObject(tag).shader = nome */
                    LuaObj* dst = LuaObj_Find(tag);
                    const short srcIdx = HxObjOf(q + 1);
                    const LuaObj* src = LuaObj_At(srcIdx);
                    if (dst != NULL && src != NULL && src != dst) {
                        const short dIdx = (short)LuaObj_Index(dst);
                        dst->shader = src->shader;
                        memcpy(dst->uni, src->uni, sizeof(dst->uni));
                        dst->uniCount = src->uniCount;
                        for (int c = 0; c < 2; c++)
                            for (int k = 0; k < filterCount[c]; k++)
                                if (filters[c][k] == srcIdx) filters[c][k] = dIdx;
                        for (int k = 0; k < hxCount; k++)
                            if (hxNames[k].obj == srcIdx) hxNames[k].obj = dIdx;
                    }
                } else if (!strncmp(q, ".setFloat(", 10)) {
                    char u[32];
                    q = ReadArg(q + 10, u, sizeof(u));
                    q = SkipWs(q);
                    if (*q == ',') {
                        const float v = strtof(q + 1, NULL);
                        LuaShader_SetUniform(LuaObj_Find(tag), u, &v, 1);
                    }
                }
            }
        }
        return;
    }
    if (!strcmp(id, "setVar")) {
        char name[64];
        const char* q = ReadArg(p + 1, name, sizeof(name));
        q = SkipWs(q);
        if (*q != ',') return;
        q = SkipWs(q + 1);
        if (*q == '"' || *q == '\'') {
            char v[128];
            ReadArg(q, v, sizeof(v));
            LuaVars_SetStr(name, v);
        } else if (!strncmp(q, "true", 4) || !strncmp(q, "false", 5)) {
            LuaVars_SetBool(name, q[0] == 't');
        } else {
            LuaVars_SetNum(name, strtod(q, NULL));
        }
        return;
    }
    if (id[0] == 0) return;
    if (*p == '=' && p[1] != '=') {
        const char* v = SkipWs(p + 1);
        HxName* h = HxFind(id, 1);
        if (h == NULL) return;
        if (*v == '"' || *v == '\'') {
            ReadArg(v, h->str, sizeof(h->str));
        } else if (!strncmp(v, "game.createRuntimeShader(", 25)) {
            char name[64];
            ReadArg(v + 25, name, sizeof(name));
            const int sh = LuaShader_Init(name);
            char tag[LUA_TAG_MAX];
            snprintf(tag, sizeof(tag), "__hx:%s", id);
            LuaObj* o = LuaObj_Make(tag, LOBJ_SPRITE);   /* nunca adicionado: so guarda os uniforms */
            if (o != NULL) {
                o->shader = (short)sh;
                h->obj = (short)LuaObj_Index(o);
            }
        }
        return;
    }
    if (*p == '.' && !strncmp(p, ".setFloat(", 10)) {
        const HxName* h = HxFind(id, 0);
        if (h == NULL) return;
        char u[32];
        const char* q = ReadArg(p + 10, u, sizeof(u));
        q = SkipWs(q);
        if (*q == ',') {
            const float v = strtof(q + 1, NULL);
            LuaShader_SetUniform(LuaObj_At(h->obj), u, &v, 1);
        }
    }
    (void)L;
}

void LuaShader_RunHaxe(lua_State* L, const char* code) {
    if (code == NULL) return;
    const size_t n = strlen(code);
    char* buf = malloc(n + 1);
    if (buf == NULL) return;
    /* tira comentarios // ate o fim da linha */
    size_t w = 0;
    char quote = 0;
    for (size_t i = 0; i < n; i++) {
        const char c = code[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '/' && code[i + 1] == '/') {
            while (i < n && code[i] != '\n') i++;
            buf[w++] = '\n';
            continue;
        }
        buf[w++] = c;
    }
    buf[w] = 0;
    for (char* st = buf; st != NULL;) {   /* instrucoes separadas por ';' */
        char* next = strchr(st, ';');
        if (next != NULL) *next++ = 0;
        HxStatement(L, st);
        st = next;
    }
    free(buf);
}

/* ------------------------------------------------------------------ */
/* Filtros de camera                                                   */
/* ------------------------------------------------------------------ */

static char EnsureRT(int i) {
    if (passRT[i].id != 0) return 1;
    passRT[i] = LoadRenderTexture(RayGame_CanvasWidth(), RayGame_CanvasHeight());
    return passRT[i].id != 0;
}

static int ActiveFilters(int cam) {
    int n = 0;
    for (int k = 0; k < filterCount[cam]; k++) {
        const LuaObj* o = LuaObj_At(filters[cam][k]);
        if (o != NULL && LuaShader_Get(o->shader) != NULL) n++;
    }
    return n;
}

static char BeginLayer(int cam) {
    if (!gameOptions.shaders || ActiveFilters(cam) == 0) return 0;
    rlDrawRenderBatchActive();
    layerFbo = rlGetActiveFramebuffer();
    if (layerFbo == 0 || !EnsureRT(0) || !EnsureRT(1)) return 0;   /* sem canvas: viewport e da janela */
    rlEnableFramebuffer(passRT[0].id);
    ClearBackground(BLANK);
    return 1;
}

/* Copia passRT[0] de volta ao canvas passando pelos shaders (ping-pong entre os 2 alvos). */
static void EndLayer(int cam) {
    rlDrawRenderBatchActive();
    const short* list = filters[cam];
    int last = -1;
    for (int k = 0; k < filterCount[cam]; k++)
        if (LuaShader_Get(LuaObj_At(list[k]) ? LuaObj_At(list[k])->shader : -1) != NULL) last = k;
    int src = 0;
    const float w = (float)RayGame_CanvasWidth(), h = (float)RayGame_CanvasHeight();
    for (int k = 0; k <= last; k++) {
        const LuaObj* o = LuaObj_At(list[k]);
        if (o == NULL || LuaShader_Get(o->shader) == NULL) continue;
        const char toCanvas = k == last;
        rlEnableFramebuffer(toCanvas ? layerFbo : passRT[1 - src].id);
        if (!toCanvas) ClearBackground(BLANK);
        LuaShader_Begin((LuaObj*)o, w, h);
        DrawTextureRec(passRT[src].texture, (Rectangle){0, 0, w, -h}, (Vector2){0, 0}, WHITE);
        LuaShader_End(o);
        rlDrawRenderBatchActive();
        src = 1 - src;
    }
}

/* setCameraShader(cam, shader, index): filtro da camera; os uniforms ficam num objeto nunca adicionado com a
 * tag index (setShaderFloat(index, ...) funciona). Sprite visivel com essa tag: usa "__cam:index". */
static LuaObj* CamShaderObj(const char* index, char create) {
    LuaObj* o = LuaObj_Find(index);
    if (o != NULL && !o->added) return o;
    char tag[LUA_TAG_MAX];
    snprintf(tag, sizeof(tag), "__cam:%s", index);
    o = LuaObj_Find(tag);
    if (o == NULL && create) o = LuaObj_Make(LuaObj_Find(index) ? tag : index, LOBJ_SPRITE);
    return o;
}

char LuaShader_CamAdd(int cam, const char* shader, const char* index) {
    if (cam < 0 || cam > 1 || shader == NULL || shader[0] == 0) return 0;
    int sh = LuaShader_Find(shader);
    if (sh < 0) sh = LuaShader_Init(shader);
    if (sh < 0) return 0;
    LuaObj* o = CamShaderObj(index != NULL && index[0] ? index : shader, 1);
    if (o == NULL) return 0;
    o->shader = (short)sh;
    const short idx = (short)LuaObj_Index(o);
    for (int k = 0; k < filterCount[cam]; k++)
        if (filters[cam][k] == idx) return 1;
    if (filterCount[cam] >= LUA_FILTERS_MAX) return 0;
    filters[cam][filterCount[cam]++] = idx;
    return 1;
}

char LuaShader_CamRemove(int cam, const char* index) {
    if (cam < 0 || cam > 1 || index == NULL) return 0;
    const LuaObj* o = CamShaderObj(index, 0);
    if (o == NULL) return 0;
    const short idx = (short)LuaObj_Index(o);
    for (int k = 0; k < filterCount[cam]; k++) {
        if (filters[cam][k] != idx) continue;
        memmove(&filters[cam][k], &filters[cam][k + 1], sizeof(short) * (size_t)(filterCount[cam] - k - 1));
        filterCount[cam]--;
        return 1;
    }
    return 0;
}

char PlayStateLua_BeginWorldFilters(void) {
    return BeginLayer(0);
}

void PlayStateLua_EndWorldFilters(void) {
    EndLayer(0);
}

char PlayStateLua_BeginHudFilters(void) {
    hudFiltering = BeginLayer(1);
    return hudFiltering;
}

void PlayStateLua_EndHudFilters(void) {
    if (hudFiltering) EndLayer(1);
    hudFiltering = 0;
}

void LuaShader_Clear(char keepCache) {
    filterCount[0] = filterCount[1] = 0;
    hxCount = 0;
    if (keepCache) return;
    for (int i = 0; i < shaderCount; i++) FlixelShader_Unload(&shaders[i].fs);
    shaderCount = 0;
    for (int i = 0; i < 2; i++) {
        if (passRT[i].id != 0) UnloadRenderTexture(passRT[i]);
        passRT[i] = (RenderTexture2D){0};
    }
}
