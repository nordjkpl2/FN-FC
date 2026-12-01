/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaObjects.c - sprites e textos dos scripts (makeLuaSprite, makeAnimatedLuaSprite, makeLuaText).
 *
 * Desenho no modelo do Flixel: x/y, offset, origin (centro), scale e angle em volta da origem.
 * Ordem = members da Psych: [atras...][gf][dad][bf][frente...]. addLuaSprite(tag, false) entra antes da gf.
 * Texturas, atlas .xml, fontes e sons ficam em cache (restart nao recarrega).
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "rlgl.h"
#include "core/Log.h"
#include "rendering/shaders/ShaderFx.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"

typedef struct {
    char path[300];
    uint32_t hash;
    Texture2D tex;
    RayAnimationHandler atlas;
    char hasAtlas;
} LuaTex;

typedef struct {
    char file[160];
    int size;
    Font font;
} LuaFont;

typedef struct {
    char name[96];
    Sound snd;
} LuaSnd;

#define LUA_FONTS_MAX 16
#define LUA_SOUNDS_MAX 48

static LuaObj* objs[LUAOBJ_MAX];
static int objHigh;                 /* slots usados ate aqui */
static short members[LUA_MEMBERS_MAX];
static int memberCount;
static LuaTex* texs;
static int texCount, texCap;
static LuaFont fonts[LUA_FONTS_MAX];
static int fontCount;
static LuaSnd sounds[LUA_SOUNDS_MAX];
static int soundCount;
static LuaCamera cams[LUA_CAMS_MAX];
static int camsAdded;     /* cameras adicionadas: o desenho delas so custa com alguma */
static float camAlpha = 1.0f;   /* alpha da camera de script sendo desenhada */

/* ------------------------------------------------------------------ */
/* Membros (ordem de desenho)                                          */
/* ------------------------------------------------------------------ */

static void MembersInit(void) {
    members[0] = LUA_MARK_GF;
    members[1] = LUA_MARK_DAD;
    members[2] = LUA_MARK_BF;
    memberCount = 3;
}

static int MemberPos(short id) {
    for (int i = 0; i < memberCount; i++)
        if (members[i] == id) return i;
    return -1;
}

static void MemberRemove(short id) {
    const int p = MemberPos(id);
    if (p < 0) return;
    memmove(members + p, members + p + 1, sizeof(short) * (size_t)(memberCount - p - 1));
    memberCount--;
}

static void MemberInsert(short id, int pos) {
    if (memberCount >= LUA_MEMBERS_MAX) return;
    if (pos < 0) pos = 0;
    if (pos > memberCount) pos = memberCount;
    memmove(members + pos + 1, members + pos, sizeof(short) * (size_t)(memberCount - pos));
    members[pos] = id;
    memberCount++;
}

/* ------------------------------------------------------------------ */
/* Objetos                                                             */
/* ------------------------------------------------------------------ */

LuaObj* LuaObj_At(int i) {
    return (i >= 0 && i < objHigh) ? objs[i] : NULL;
}

int LuaObj_Index(const LuaObj* o) {
    for (int i = 0; i < objHigh; i++)
        if (objs[i] == o) return i;
    return -1;
}

LuaObj* LuaObj_Find(const char* tag) {
    if (tag == NULL) return NULL;
    const uint32_t h = LuaCore_Hash(tag);
    for (int i = 0; i < objHigh; i++)
        if (objs[i] != NULL && objs[i]->hash == h && strcmp(objs[i]->tag, tag) == 0) return objs[i];
    return NULL;
}

static void FreeObj(int i) {
    LuaObj* o = objs[i];
    if (o == NULL) return;
    for (int a = 0; a < o->animCount; a++) free(o->anims[a].idx);
    free(o->anims);
    free(o->text);
    free(o);
    objs[i] = NULL;
    MemberRemove((short)i);
    LuaTween_DropObj(i);
}

void LuaObj_Remove(const char* tag, char destroy) {
    LuaObj* o = LuaObj_Find(tag);
    if (o == NULL) return;
    const int i = LuaObj_Index(o);
    if (destroy) FreeObj(i);
    else {
        MemberRemove((short)i);
        o->added = 0;
    }
}

LuaObj* LuaObj_Make(const char* tag, LuaObjKind kind) {
    LuaObj* old = LuaObj_Find(tag);
    int slot = -1;
    if (old != NULL) {   /* Psych: resetSpriteTag tira o antigo */
        slot = LuaObj_Index(old);
        FreeObj(slot);
    } else {
        for (int i = 0; i < objHigh && slot < 0; i++)
            if (objs[i] == NULL) slot = i;
        if (slot < 0) {
            if (objHigh >= LUAOBJ_MAX) {
                Log_WarnF("Lua: limite de %d sprites", LUAOBJ_MAX);
                return NULL;
            }
            slot = objHigh++;
        }
    }
    LuaObj* o = calloc(1, sizeof(LuaObj));
    if (o == NULL) return NULL;
    snprintf(o->tag, sizeof(o->tag), "%s", tag);
    o->hash = LuaCore_Hash(o->tag);
    o->kind = (uint8_t)kind;
    o->visible = 1;
    o->sfX = o->sfY = 1.0f;
    o->scaleX = o->scaleY = 1.0f;
    o->alpha = 1.0f;
    o->color = WHITE;
    o->tex = -1;
    o->shader = -1;
    o->font = -1;
    o->curAnim = -1;
    o->cam = kind == LOBJ_TEXT ? LCAM_HUD : LCAM_GAME;
    if (kind == LOBJ_TEXT) {
        o->textSize = 16.0f;
        o->borderSize = 2.0f;   /* setFormat da Psych: OUTLINE preto */
        o->borderColor = BLACK;
        o->align = 0;
    }
    objs[slot] = o;
    return o;
}

void LuaObj_Add(LuaObj* o, char front) {
    const short id = (short)LuaObj_Index(o);
    if (id < 0) return;
    MemberRemove(id);
    MemberInsert(id, front ? memberCount : MemberPos(LUA_MARK_GF));
    o->added = 1;
}

void LuaObj_SetOrder(LuaObj* o, int pos) {
    const short id = (short)LuaObj_Index(o);
    if (id < 0) return;
    MemberRemove(id);
    MemberInsert(id, pos);
    o->added = 1;
}

int LuaObj_GetOrder(const char* tag) {
    if (strcmp(tag, "gfGroup") == 0 || strcmp(tag, "gf") == 0) return MemberPos(LUA_MARK_GF);
    if (strcmp(tag, "dadGroup") == 0 || strcmp(tag, "dad") == 0) return MemberPos(LUA_MARK_DAD);
    if (strcmp(tag, "boyfriendGroup") == 0 || strcmp(tag, "boyfriend") == 0) return MemberPos(LUA_MARK_BF);
    const LuaObj* o = LuaObj_Find(tag);
    return o ? MemberPos((short)LuaObj_Index(o)) : -1;
}

int LuaObj_CountWorld(char front) {
    const int gf = MemberPos(LUA_MARK_GF);
    int n = 0;
    for (int i = 0; i < memberCount; i++) {
        if (members[i] < 0) continue;
        const LuaObj* o = objs[members[i]];
        if (o == NULL || o->cam != LCAM_GAME) continue;
        if ((i > gf) == (front != 0)) n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Imagens                                                             */
/* ------------------------------------------------------------------ */

static int TexLoad(const char* image, char wantAtlas) {
    char rel[256], png[300];
    snprintf(rel, sizeof(rel), "images/%s.png", image);
    if (!LuaCore_Find(rel, png, sizeof(png))) {
        snprintf(rel, sizeof(rel), "%s.png", image);   /* caminho ja relativo ao mod */
        if (!LuaCore_Find(rel, png, sizeof(png))) return -1;
    }
    const uint32_t h = LuaCore_Hash(png);
    for (int i = 0; i < texCount; i++) {
        LuaTex* t = &texs[i];
        if (t->hash != h || strcmp(t->path, png) != 0) continue;
        if (wantAtlas && !t->hasAtlas) break;   /* carrega o atlas abaixo */
        return i;
    }
    int idx = -1;
    for (int i = 0; i < texCount; i++)
        if (texs[i].hash == h && strcmp(texs[i].path, png) == 0) idx = i;
    if (idx < 0) {
        if (texCount >= texCap) {
            const int nc = texCap ? texCap * 2 : 32;
            LuaTex* n = realloc(texs, sizeof(LuaTex) * (size_t)nc);
            if (n == NULL) return -1;
            texs = n;
            texCap = nc;
        }
        LuaTex* t = &texs[texCount];
        memset(t, 0, sizeof(*t));
        t->tex = Render_LoadTexture(png);
        if (t->tex.id == 0) {
            Log_WarnF("Lua: imagem invalida: %s", png);
            return -1;
        }
        snprintf(t->path, sizeof(t->path), "%s", png);
        t->hash = h;
        idx = texCount++;
    }
    if (wantAtlas && !texs[idx].hasAtlas) {
        char xml[300];
        snprintf(xml, sizeof(xml), "%s", png);
        memcpy(xml + strlen(xml) - 4, ".xml", 4);
        if (FileExists(xml)) {
            texs[idx].atlas = AnimationSet_LoadAnimations(xml, texs[idx].tex);
            texs[idx].hasAtlas = texs[idx].atlas.animationCount > 0;
        }
    }
    return idx;
}

Texture2D LuaObj_Precache(const char* image) {
    const int i = TexLoad(image, 0);
    return i >= 0 ? texs[i].tex : (Texture2D){0};
}

char LuaObj_LoadImage(LuaObj* o, const char* image, char animated) {
    o->tex = -1;
    o->isGraphic = 0;
    o->gw = o->gh = 0.0f;
    if (image == NULL || image[0] == 0) return 0;
    const int i = TexLoad(image, animated);
    if (i < 0) {
        Log_WarnF("Lua: imagem nao encontrada: %s", image);
        return 0;
    }
    o->tex = (short)i;
    if (animated && texs[i].hasAtlas) {
        const RayAnimation* a = &texs[i].atlas.animations[0];
        if (a->frameCount > 0) {
            o->gw = (float)(a->frames[0].w - a->frames[0].fx);
            o->gh = (float)(a->frames[0].h - a->frames[0].fy);
        }
    } else {
        o->gw = (float)texs[i].tex.width;
        o->gh = (float)texs[i].tex.height;
    }
    return 1;
}

void LuaObj_MakeGraphic(LuaObj* o, float w, float h, Color c) {
    o->isGraphic = 1;
    o->tex = -1;
    o->gw = w;
    o->gh = h;
    o->color = c;
    o->originSet = 0;
}

float LuaObj_Width(const LuaObj* o) {
    if (o->kind == LOBJ_TEXT) {
        if (o->fieldWidth > 0.0f) return o->fieldWidth;
        return o->text ? (float)MeasureText(o->text, (int)o->textSize) : 0.0f;
    }
    return fabsf(o->scaleX) * o->gw;
}

float LuaObj_Height(const LuaObj* o) {
    if (o->kind == LOBJ_TEXT) return o->textSize * 1.2f;
    return fabsf(o->scaleY) * o->gh;
}

/* updateHitbox: a caixa escalada comeca em x,y. */
void LuaObj_UpdateHitbox(LuaObj* o) {
    o->offX = -0.5f * (LuaObj_Width(o) - o->gw);
    o->offY = -0.5f * (LuaObj_Height(o) - o->gh);
    o->originSet = 0;
    o->hitboxSet = 1;
}

void LuaObj_SetGraphicSize(LuaObj* o, float w, float h) {
    if (o->gw <= 0.0f || o->gh <= 0.0f) return;
    if (w <= 0.0f && h <= 0.0f) return;
    const float sx = w > 0.0f ? w / o->gw : 0.0f;
    const float sy = h > 0.0f ? h / o->gh : 0.0f;
    o->scaleX = sx > 0.0f ? sx : sy;
    o->scaleY = sy > 0.0f ? sy : sx;
}

void LuaObj_ScreenCenter(LuaObj* o, char axis) {
    if (axis != 'y') o->x = (1280.0f - LuaObj_Width(o)) * 0.5f;
    if (axis != 'x') o->y = (720.0f - LuaObj_Height(o)) * 0.5f;
}

/* ------------------------------------------------------------------ */
/* Animacoes                                                           */
/* ------------------------------------------------------------------ */

static int AnimFind(const LuaObj* o, const char* name) {
    for (int i = o->animCount - 1; i >= 0; i--)
        if (strcmp(o->anims[i].name, name) == 0) return i;
    return -1;
}

static const RayAnimationHandler* AtlasOf(const LuaObj* o) {
    return (o->tex >= 0 && texs[o->tex].hasAtlas) ? &texs[o->tex].atlas : NULL;
}

char LuaObj_AddAnim(LuaObj* o, const char* name, const char* prefix, float fps, char loop, const char* indices) {
    const RayAnimationHandler* atlas = AtlasOf(o);
    if (atlas == NULL) return 0;
    const int src = AnimationSet_FindPrefix(atlas, prefix);
    if (src < 0) return 0;
    int a = AnimFind(o, name);
    if (a < 0) {
        if (o->animCount >= o->animCap) {
            const int nc = o->animCap ? o->animCap * 2 : 4;
            LuaAnim* n = realloc(o->anims, sizeof(LuaAnim) * (size_t)nc);
            if (n == NULL) return 0;
            o->anims = n;
            o->animCap = nc;
        }
        a = o->animCount++;
        memset(&o->anims[a], 0, sizeof(LuaAnim));
    }
    LuaAnim* an = &o->anims[a];
    free(an->idx);
    an->idx = NULL;
    an->idxCount = 0;
    snprintf(an->name, sizeof(an->name), "%s", name);
    an->atlasAnim = (short)src;
    an->fps = fps > 0.0f ? fps : 24.0f;
    an->loop = loop;
    if (indices != NULL && indices[0] != 0) {
        uint8_t tmp[255];
        int n = 0;
        const int frames = atlas->animations[src].frameCount;
        for (const char* p = indices; *p && n < 255;) {
            char* end;
            const long v = strtol(p, &end, 10);
            if (end == p) { p++; continue; }
            if (v >= 0 && v < frames && v < 256) tmp[n++] = (uint8_t)v;
            p = end;
        }
        if (n > 0) {
            an->idx = malloc((size_t)n);
            if (an->idx != NULL) {
                memcpy(an->idx, tmp, (size_t)n);
                an->idxCount = (uint8_t)n;
            }
        }
    }
    if (o->curAnim < 0) LuaObj_Play(o, name, 1);   /* Psych: a primeira animacao comeca tocando */
    return 1;
}

void LuaObj_AddOffset(LuaObj* o, const char* name, float x, float y) {
    const int a = AnimFind(o, name);
    if (a < 0) return;
    o->anims[a].offX = x;
    o->anims[a].offY = y;
    if (o->curAnim == a) {
        o->offX = x;
        o->offY = y;
    }
}

char LuaObj_Play(LuaObj* o, const char* name, char forced) {
    const int a = AnimFind(o, name);
    if (a < 0) return 0;
    if (!forced && o->curAnim == a && !o->animFinished) return 1;
    o->curAnim = a;
    o->frame = 0;
    o->animTime = 0.0f;
    o->animFinished = 0;
    if (o->anims[a].offX != 0.0f || o->anims[a].offY != 0.0f) {
        o->offX = o->anims[a].offX;
        o->offY = o->anims[a].offY;
    }
    return 1;
}

const char* LuaObj_AnimName(const LuaObj* o) {
    return o->curAnim >= 0 ? o->anims[o->curAnim].name : "";
}

static int AnimFrames(const LuaObj* o, const LuaAnim* an) {
    if (an->idxCount > 0) return an->idxCount;
    const RayAnimationHandler* atlas = AtlasOf(o);
    return atlas ? atlas->animations[an->atlasAnim].frameCount : 0;
}

void LuaObj_UpdateAll(float dt) {
    for (int i = 0; i < objHigh; i++) {
        LuaObj* o = objs[i];
        if (o == NULL || o->curAnim < 0 || o->animFinished) continue;
        const LuaAnim* an = &o->anims[o->curAnim];
        const int frames = AnimFrames(o, an);
        if (frames <= 1) {
            o->animFinished = 1;
            continue;
        }
        o->animTime += dt;
        const float ft = 1.0f / an->fps;
        while (o->animTime >= ft) {
            o->animTime -= ft;
            if (++o->frame >= frames) {
                if (an->loop) o->frame = 0;
                else {
                    o->frame = frames - 1;
                    o->animFinished = 1;
                    break;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Texto                                                               */
/* ------------------------------------------------------------------ */

void LuaObj_SetText(LuaObj* o, const char* text) {
    const size_t n = strlen(text) + 1;
    char* t = realloc(o->text, n);
    if (t == NULL) return;
    memcpy(t, text, n);
    o->text = t;
}

static int FontGet(const char* file, int size) {
    if (size < 8) size = 8;
    if (size > 160) size = 160;
    for (int i = 0; i < fontCount; i++)
        if (fonts[i].size == size && strcmp(fonts[i].file, file) == 0) return i;
    if (fontCount >= LUA_FONTS_MAX) return -1;
    char rel[200], path[300];
    snprintf(rel, sizeof(rel), "fonts/%s", file);
    LuaFont* f = &fonts[fontCount];
    if (!LuaCore_Find(rel, path, sizeof(path))) return -1;
    f->font = LoadFontEx(path, size, NULL, 0);
    if (f->font.texture.id == 0) return -1;
    SetTextureFilter(f->font.texture, TEXTURE_FILTER_BILINEAR);
    snprintf(f->file, sizeof(f->file), "%s", file);
    f->size = size;
    return fontCount++;
}

void LuaObj_SetFont(LuaObj* o, const char* file) {
    const int f = FontGet(file, (int)o->textSize);
    o->font = (short)(f >= 0 ? f : -2);
}

static void DrawTextObj(const LuaObj* o, float x, float y, Color tint) {
    if (o->text == NULL || o->text[0] == 0) return;
    if (o->font == -1) {   /* padrao da Psych; -2 = fonte do raylib (sem procurar de novo a cada frame) */
        const int f = FontGet("vcr.ttf", (int)o->textSize);
        ((LuaObj*)o)->font = (short)(f >= 0 ? f : -2);
    }
    const Font font = o->font >= 0 ? fonts[o->font].font : GetFontDefault();
    const float size = o->textSize * fabsf(o->scaleY);
    const float spacing = 0.0f;
    const Vector2 m = MeasureTextEx(font, o->text, size, spacing);
    float dx = 0.0f;
    if (o->fieldWidth > 0.0f) {
        if (o->align == 1) dx = (o->fieldWidth - m.x) * 0.5f;
        else if (o->align == 2) dx = o->fieldWidth - m.x;
    }
    const Vector2 pos = {x + dx, y};
    const Vector2 origin = {0.0f, 0.0f};
    if (o->borderSize > 0.0f && o->borderColor.a > 0) {
        Color bc = o->borderColor;
        bc.a = (unsigned char)(bc.a * (tint.a / 255.0f));
        const float b = o->borderSize;
        static const float dirs[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
        for (int d = 0; d < 8; d++)
            DrawTextPro(font, o->text, (Vector2){pos.x + dirs[d][0] * b, pos.y + dirs[d][1] * b}, origin, o->angle, size, spacing, bc);
    }
    DrawTextPro(font, o->text, pos, origin, o->angle, size, spacing, tint);
}

/* ------------------------------------------------------------------ */
/* Desenho                                                             */
/* ------------------------------------------------------------------ */

static void DrawObjRaw(const LuaObj* o, char world) {
    if (!o->visible || o->alpha <= 0.0f) return;
    float x = o->x, y = o->y;
    if (world && (o->sfX != 1.0f || o->sfY != 1.0f)) {   /* Flixel: scroll do canto da tela */
        const Vector2 t = PlayStateCamera_Target();
        x += (1.0f - o->sfX) * (t.x - 640.0f);
        y += (1.0f - o->sfY) * (t.y - 360.0f);
    }
    Color tint = o->color;
    const float a = (o->alpha > 1.0f ? 1.0f : o->alpha) * camAlpha;
    tint.a = (unsigned char)(tint.a * a);
    if (tint.a == 0) return;

    if (o->kind == LOBJ_TEXT) {
        DrawTextObj(o, x - o->offX, y - o->offY, tint);
        return;
    }
    const float sx = o->scaleX, sy = o->scaleY;
    const float ox = o->originSet ? o->originX : o->gw * 0.5f;
    const float oy = o->originSet ? o->originY : o->gh * 0.5f;
    const float cx = x - o->offX + ox, cy = y - o->offY + oy;   /* centro de giro na tela */

    if (o->isGraphic) {
        const float w = o->gw * fabsf(sx), h = o->gh * fabsf(sy);
        if (o->shader >= 0) LuaShader_Begin((LuaObj*)o, o->gw, o->gh);
        DrawRectanglePro((Rectangle){cx, cy, w, h}, (Vector2){ox * fabsf(sx), oy * fabsf(sy)}, o->angle, tint);
        if (o->shader >= 0) LuaShader_End(o);
        return;
    }
    if (o->tex < 0) return;
    const LuaTex* t = &texs[o->tex];
    Rectangle src;
    float qx = 0.0f, qy = 0.0f;   /* canto do recorte dentro do frame (trim do Sparrow) */
    if (o->curAnim >= 0 && t->hasAtlas) {
        const LuaAnim* an = &o->anims[o->curAnim];
        const RayAnimation* ra = &t->atlas.animations[an->atlasAnim];
        int f = an->idxCount > 0 ? an->idx[o->frame < an->idxCount ? o->frame : an->idxCount - 1] : o->frame;
        if (f >= ra->frameCount) f = ra->frameCount - 1;
        if (f < 0) return;
        const Frame* fr = &ra->frames[f];
        src = (Rectangle){(float)fr->x, (float)fr->y, (float)fr->w, (float)fr->h};
        qx = (float)-fr->fx;
        qy = (float)-fr->fy;
        if (o->flipX) qx = o->gw - qx - src.width;
        if (o->flipY) qy = o->gh - qy - src.height;
    } else if (t->hasAtlas) {
        const Frame* fr = &t->atlas.animations[0].frames[0];   /* sem animacao: 1o frame */
        src = (Rectangle){(float)fr->x, (float)fr->y, (float)fr->w, (float)fr->h};
        qx = (float)-fr->fx;
        qy = (float)-fr->fy;
    } else {
        src = (Rectangle){0.0f, 0.0f, (float)t->tex.width, (float)t->tex.height};
    }
    const float w = src.width * fabsf(sx), h = src.height * fabsf(sy);
    if (o->flipX != (sx < 0.0f)) src.width = -src.width;
    if (o->flipY != (sy < 0.0f)) src.height = -src.height;
    const Rectangle dst = {cx, cy, w, h};
    const Vector2 org = {(ox - qx) * fabsf(sx), (oy - qy) * fabsf(sy)};

    const char glitch = o->glitch && ShaderFx_BeginBackgroundWave();
    if (o->shader >= 0) LuaShader_Begin((LuaObj*)o, (float)t->tex.width, (float)t->tex.height);
    DrawTexturePro(t->tex, src, dst, org, o->angle, tint);
    if (o->shader >= 0) LuaShader_End(o);
    if (glitch) ShaderFx_EndBackgroundWave();
}

LuaBlend LuaObj_BlendOf(const char* name) {
    static const struct { const char* n; LuaBlend b; } modes[] = {
        {"add", LBLEND_ADD}, {"multiply", LBLEND_MULTIPLY}, {"subtract", LBLEND_SUBTRACT},
        {"screen", LBLEND_SCREEN}, {"lighten", LBLEND_LIGHTEN}, {"darken", LBLEND_DARKEN},
    };
    char low[16];
    size_t n = 0;
    for (; name[n] && n < sizeof(low) - 1; n++) low[n] = (char)((name[n] >= 'A' && name[n] <= 'Z') ? name[n] + 32 : name[n]);
    low[n] = 0;
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++)
        if (!strcmp(modes[i].n, low)) return modes[i].b;
    return LBLEND_NORMAL;
}

/* Blend do Flixel (texturas com alfa normal): so troca o estado do GL nos sprites que pedem. */
static void DrawObj(const LuaObj* o, char world) {
    if (o->blend == LBLEND_NORMAL) {
        DrawObjRaw(o, world);
        return;
    }
    switch (o->blend) {
    case LBLEND_ADD: BeginBlendMode(BLEND_ADDITIVE); break;
    case LBLEND_MULTIPLY: BeginBlendMode(BLEND_MULTIPLIED); break;
    case LBLEND_SUBTRACT: BeginBlendMode(BLEND_SUBTRACT_COLORS); break;
    case LBLEND_SCREEN: rlSetBlendFactors(RL_ONE, RL_ONE_MINUS_SRC_COLOR, RL_FUNC_ADD); BeginBlendMode(BLEND_CUSTOM); break;
    case LBLEND_LIGHTEN: rlSetBlendFactors(RL_ONE, RL_ONE, RL_MAX); BeginBlendMode(BLEND_CUSTOM); break;
    default: rlSetBlendFactors(RL_ONE, RL_ONE, RL_MIN); BeginBlendMode(BLEND_CUSTOM); break;
    }
    DrawObjRaw(o, world);
    EndBlendMode();
}

/* ------------------------------------------------------------------ */
/* Cameras de script                                                   */
/* ------------------------------------------------------------------ */

int LuaCam_Find(const char* name) {
    if (name == NULL || name[0] == 0) return -1;
    for (int i = 0; i < LUA_CAMS_MAX; i++)
        if (cams[i].used && !strcmp(cams[i].name, name)) return i;
    return -1;
}

LuaCamera* LuaCam_At(int i) {
    return (i >= 0 && i < LUA_CAMS_MAX && cams[i].used) ? &cams[i] : NULL;
}

int LuaCam_Create(const char* name) {
    int i = LuaCam_Find(name);
    for (int k = 0; k < LUA_CAMS_MAX && i < 0; k++)
        if (!cams[k].used) i = k;
    if (i < 0 || name == NULL || name[0] == 0) return -1;
    if (cams[i].added) camsAdded--;
    LuaCamera* c = &cams[i];
    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", name);
    c->zoom = 1.0f;
    c->alpha = 1.0f;
    c->visible = 1;
    c->layer = 3;
    c->used = 1;
    return i;
}

/* Chamado pelo Api ao (re)adicionar/remover: mantem a contagem. */
void LuaCam_SetAdded(int i, char on, int layer) {
    LuaCamera* c = LuaCam_At(i);
    if (c == NULL) return;
    if (c->added != (uint8_t)on) camsAdded += on ? 1 : -1;
    c->added = (uint8_t)on;
    if (on) c->layer = (uint8_t)layer;
}

void LuaCam_Draw(int layer) {
    if (camsAdded <= 0) return;
    for (int i = 0; i < LUA_CAMS_MAX; i++) {
        const LuaCamera* c = &cams[i];
        if (!c->used || !c->added || c->layer != layer || !c->visible || c->alpha <= 0.0f) continue;
        const float w = c->w > 0.0f ? c->w : 1280.0f, h = c->h > 0.0f ? c->h : 720.0f;
        const Camera2D cam = {
            .offset = {c->x + w * 0.5f, c->y + h * 0.5f},
            .target = {w * 0.5f, h * 0.5f},
            .rotation = c->angle,
            .zoom = c->zoom > 0.0f ? c->zoom : 1.0f,
        };
        BeginMode2D(cam);
        camAlpha = c->alpha > 1.0f ? 1.0f : c->alpha;
        for (int m = 0; m < memberCount; m++) {
            const short id = members[m];
            const LuaObj* o = id >= 0 ? objs[id] : NULL;
            if (o != NULL && o->cam == LCAM_CUSTOM + i) DrawObj(o, 0);
        }
        camAlpha = 1.0f;
        EndMode2D();
    }
}

void LuaCam_Clear(void) {
    memset(cams, 0, sizeof(cams));
    camsAdded = 0;
}

void LuaObj_DrawLayer(LuaCam cam, int part) {
    const int gf = MemberPos(LUA_MARK_GF);
    for (int i = 0; i < memberCount; i++) {
        const short id = members[i];
        if (id < 0) continue;
        if (part == 0 && i > gf) break;
        if (part == 1 && i < gf) continue;
        const LuaObj* o = objs[id];
        if (o != NULL && o->cam == cam) DrawObj(o, cam == LCAM_GAME);
    }
}

void LuaObj_DrawWorldSlot(int slot) {
    static const short marks[3] = {LUA_MARK_GF, LUA_MARK_DAD, LUA_MARK_BF};
    const int lo = slot <= 0 ? -1 : MemberPos(marks[slot - 1]);
    const int hi = slot >= 3 ? memberCount : MemberPos(marks[slot]);
    for (int i = lo + 1; i < hi; i++) {
        const short id = members[i];
        if (id < 0) continue;
        const LuaObj* o = objs[id];
        if (o != NULL && o->cam == LCAM_GAME) DrawObj(o, 1);
    }
}

/* ------------------------------------------------------------------ */
/* Sons                                                                */
/* ------------------------------------------------------------------ */

Sound* LuaObj_Sound(const char* name) {
    for (int i = 0; i < soundCount; i++)
        if (strcmp(sounds[i].name, name) == 0) return &sounds[i].snd;
    if (soundCount >= LUA_SOUNDS_MAX) return NULL;
    char rel[200], path[300];
    snprintf(rel, sizeof(rel), "sounds/%s.ogg", name); // ModPath: aceita mp3/wav/flac tambem
    if (LuaCore_Find(rel, path, sizeof(path))) {
        LuaSnd* s = &sounds[soundCount];
        s->snd = LoadSound(path);
        if (s->snd.frameCount == 0) return NULL;
        snprintf(s->name, sizeof(s->name), "%s", name);
        return &sounds[soundCount++].snd;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Limpeza                                                             */
/* ------------------------------------------------------------------ */

void LuaObj_Clear(char keepCache) {
    LuaCam_Clear();
    for (int i = 0; i < objHigh; i++) FreeObj(i);
    objHigh = 0;
    MembersInit();
    if (!keepCache) LuaObj_FreeCache();
}

void LuaObj_FreeCache(void) {
    for (int i = 0; i < texCount; i++) {
        if (texs[i].hasAtlas) AnimationSet_FreeAll(&texs[i].atlas);   /* descarrega a textura junto */
        else UnloadTexture(texs[i].tex);
    }
    free(texs);
    texs = NULL;
    texCount = texCap = 0;
    for (int i = 0; i < fontCount; i++) UnloadFont(fonts[i].font);
    fontCount = 0;
    for (int i = 0; i < soundCount; i++) {
        StopSound(sounds[i].snd);
        UnloadSound(sounds[i].snd);
    }
    soundCount = 0;
}
