/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaProps.c - setProperty/getProperty da Psych (caminhos "dad.x", "camHUD.zoom", "tag.scale.x").
 *
 * O caminho vira um PropRef (tipo + campo + indice) uma vez; tweens guardam o PropRef.
 * Nome desconhecido vira variavel livre (getProperty devolve o que setProperty gravou).
 * Coordenadas no espaco da Psych: os personagens descontam o deslocamento que o engine soma.
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "GameData.h"
#include "logic/notes/NoteTypes.h"
#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/events/PlayStateEventsInGameplay.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/notes/PlayStateNoteSpawn.h"
#include "scenes/gameplay/notes/PlayStatePlayerInput.h"
#include "scenes/gameplay/notes/PlayStateStrums.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"
#include "scenes/gameplay/characters/PlayStateBeat.h"

enum {
    F_NONE, F_X, F_Y, F_ALPHA, F_ANGLE, F_SCALEX, F_SCALEY, F_VISIBLE, F_COLOR, F_OFFX, F_OFFY, F_SFX, F_SFY,
    F_FLIPX, F_FLIPY, F_WIDTH, F_HEIGHT, F_ORIGX, F_ORIGY, F_ZOOM, F_ANTIALIAS, F_FRAME, F_FINISHED,
    F_FRAMEW, F_FRAMEH, F_TEXTSIZE, F_HCOLOR0, F_HCOLOR1, F_HCOLOR2, F_PERCENT, F_LENGTH, F_ANIMNAME, F_TEXT
};

enum {
    G_DEFZOOM, G_HEALTH, G_CAMSPEED, G_CAMZOOMING, G_SCORE, G_MISSES, G_HITS, G_GFSPEED, G_FORCEDPOS,
    G_FOLLOWX, G_FOLLOWY, G_RATE, G_SONGSPEED, G_NOTECOUNT, G_COMBO
};

static const struct { const char* name; uint8_t field; } objFields[] = {
    {"x", F_X}, {"y", F_Y}, {"alpha", F_ALPHA}, {"angle", F_ANGLE}, {"scale.x", F_SCALEX}, {"scale.y", F_SCALEY},
    {"visible", F_VISIBLE}, {"color", F_COLOR}, {"offset.x", F_OFFX}, {"offset.y", F_OFFY},
    {"scrollFactor.x", F_SFX}, {"scrollFactor.y", F_SFY}, {"flipX", F_FLIPX}, {"flipY", F_FLIPY},
    {"width", F_WIDTH}, {"height", F_HEIGHT}, {"origin.x", F_ORIGX}, {"origin.y", F_ORIGY},
    {"antialiasing", F_ANTIALIAS}, {"animation.curAnim.curFrame", F_FRAME}, {"animation.frameIndex", F_FRAME},
    {"animation.curAnim.finished", F_FINISHED}, {"animation.finished", F_FINISHED}, {"frameWidth", F_FRAMEW},
    {"frameHeight", F_FRAMEH}, {"size", F_TEXTSIZE}, {"healthColorArray[0]", F_HCOLOR0},
    {"healthColorArray[1]", F_HCOLOR1}, {"healthColorArray[2]", F_HCOLOR2}, {"percent", F_PERCENT},
    {"length", F_LENGTH}, {"animation.curAnim.name", F_ANIMNAME}, {"animation.name", F_ANIMNAME},
    {"curAnim.name", F_ANIMNAME}, {"text", F_TEXT}, {"zoom", F_ZOOM},
};

/* Personagens: escala mexida por script cresce do centro (Psych) e visible separado do alpha. */
static Vector2 charShift[3];
static float charBaseScale[3];
static float charAlpha[3] = {1.0f, 1.0f, 1.0f};
static char charHidden[3];

static uint8_t FieldOf(const char* s) {
    for (size_t i = 0; i < sizeof(objFields) / sizeof(objFields[0]); i++)
        if (strcmp(objFields[i].name, s) == 0) return objFields[i].field;
    return F_NONE;
}

int LuaProp_CharTarget(const char* n) {
    if (!strcmp(n, "boyfriend") || !strcmp(n, "bf") || !strcmp(n, "boyfriendGroup") || !strcmp(n, "player")) return 1;
    if (!strcmp(n, "dad") || !strcmp(n, "dadGroup") || !strcmp(n, "opponent")) return 0;
    if (!strcmp(n, "gf") || !strcmp(n, "gfGroup") || !strcmp(n, "girlfriend")) return 2;
    return -1;
}

static RayAnimatedObject* CharObj(int t) {
    if (t == 0) return &PlayStateAnimations_Dad()->object;
    if (t == 1) return &PlayStateAnimations_Bf()->object;
    Girlfriend* gf = PlayStateAnimations_GfLoaded();
    return gf ? &gf->object : NULL;
}

static Character* CharOf(int t) {
    return t == 0 ? PlayStateAnimations_Dad() : t == 1 ? PlayStateAnimations_Bf() : NULL;
}

/* Deslocamento que o engine soma a posicao da Psych (psychShift, scroll da gf, escala do script). */
static Vector2 CharDelta(int t, const RayAnimatedObject* o) {
    Vector2 d = {640.0f * (1.0f - o->scrollFactor.x), 360.0f * (1.0f - o->scrollFactor.y)};
    const Character* c = CharOf(t);
    if (c != NULL) {
        d.x -= c->psychShift.x;
        d.y -= c->psychShift.y;
    }
    d.x -= charShift[t].x;
    d.y -= charShift[t].y;
    return d;
}

static Vector2 FrameSize(const RayAnimatedObject* o) {
    if (!o->currentAnim.isValid) return (Vector2){0, 0};
    const RayAnimation* a = &o->animationSet.animations[o->currentAnim.animationIndex];
    if (a->frameCount <= 0) return (Vector2){0, 0};
    return (Vector2){(float)a->frames[0].w, (float)a->frames[0].h};
}

/* Nome Psych da animacao atual (papel do JSON: idle, singLEFT...). */
static const char* CharAnimName(int t) {
    const RayAnimatedObject* o = CharObj(t);
    if (o == NULL || !o->currentAnim.isValid) return "";
    const int idx = o->currentAnim.animationIndex;
    const Character* c = CharOf(t);
    const CharNamedAnim* named = c ? c->named : PlayStateAnimations_GfLoaded()->named;
    const int count = c ? c->namedCount : PlayStateAnimations_GfLoaded()->namedCount;
    for (int i = 0; i < count; i++)
        if (named[i].index == idx) return named[i].role;
    if (c != NULL) {
        static const char* const dirs[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};
        if (idx == c->animations.idle) return "idle";
        for (int i = 0; i < 4; i++) {
            if (idx == c->animations.notes[i]) return dirs[i];
            if (idx == c->missAnimations.notes[i]) return i == 0 ? "singLEFTmiss" : i == 1 ? "singDOWNmiss" : i == 2 ? "singUPmiss" : "singRIGHTmiss";
        }
    }
    return o->animationSet.animations[idx].name;
}

/* ------------------------------------------------------------------ */
/* Resolver                                                            */
/* ------------------------------------------------------------------ */

static PropRef Var(const char* path) {
    PropRef r = {.kind = PR_VAR};
    snprintf(r.name, sizeof(r.name), "%s", path);
    return r;
}

PropRef LuaProp_Resolve(const char* path) {
    PropRef r = {0};
    if (path == NULL || path[0] == 0) return r;
    char head[LUA_TAG_MAX];
    const char* dot = strchr(path, '.');
    const char* rest = dot ? dot + 1 : "";
    size_t hn = dot ? (size_t)(dot - path) : strlen(path);
    if (hn >= sizeof(head)) hn = sizeof(head) - 1;
    memcpy(head, path, hn);
    head[hn] = 0;

    /* sprite do script: a tag inteira pode ter ponto (rara), tenta o caminho todo antes */
    LuaObj* o = LuaObj_Find(head);
    if (o != NULL) {
        const uint8_t f = FieldOf(rest);
        if (f == F_NONE) return Var(path);
        r.kind = PR_OBJ;
        r.field = f;
        r.idx = (short)LuaObj_Index(o);
        return r;
    }
    const int ct = LuaProp_CharTarget(head);
    if (ct >= 0) {
        const uint8_t f = FieldOf(rest);
        if (f == F_NONE) return Var(path);
        r.kind = PR_CHAR;
        r.field = f;
        r.idx = (short)ct;
        return r;
    }
    if (!strcmp(head, "camGame") || !strcmp(head, "camHUD") || !strcmp(head, "camOther")) {
        const uint8_t f = FieldOf(rest);
        if (f == F_NONE) return Var(path);
        r.kind = PR_CAM;
        r.field = f;
        r.idx = head[3] == 'G' ? 0 : head[3] == 'H' ? 1 : 2;
        return r;
    }
    const int lc = LuaCam_Find(head);   /* createCamera: idx 3+ */
    if (lc >= 0) {
        const uint8_t f = FieldOf(rest);
        if (f == F_NONE) return Var(path);
        r.kind = PR_CAM;
        r.field = f;
        r.idx = (short)(3 + lc);
        return r;
    }
    static const struct { const char* name; uint8_t g; } globals[] = {
        {"defaultCamZoom", G_DEFZOOM}, {"health", G_HEALTH}, {"cameraSpeed", G_CAMSPEED},
        {"camZooming", G_CAMZOOMING}, {"songScore", G_SCORE}, {"songMisses", G_MISSES}, {"songHits", G_HITS},
        {"gfSpeed", G_GFSPEED}, {"isCameraOnForcedPos", G_FORCEDPOS}, {"camFollow.x", G_FOLLOWX},
        {"camFollow.y", G_FOLLOWY}, {"camFollowPos.x", G_FOLLOWX}, {"camFollowPos.y", G_FOLLOWY},
        {"playbackRate", G_RATE}, {"songSpeed", G_SONGSPEED}, {"unspawnNotes.length", G_NOTECOUNT},
        {"notes.length", G_NOTECOUNT}, {"combo", G_COMBO},
    };
    for (size_t i = 0; i < sizeof(globals) / sizeof(globals[0]); i++) {
        if (strcmp(globals[i].name, path) != 0) continue;
        r.kind = PR_GLOBAL;
        r.field = globals[i].g;
        return r;
    }
    /* HUD da Psych: idx = item * 2 + (1 = healthBarBG/timeBarBG) */
    static const struct { const char* name; uint8_t item, bg; } hud[] = {
        {"healthBar", HUD_X_BAR, 0}, {"healthBarBG", HUD_X_BAR, 1}, {"iconP1", HUD_X_ICON_P1, 0},
        {"iconP2", HUD_X_ICON_P2, 0}, {"scoreTxt", HUD_X_SCORE, 0}, {"timeBar", HUD_X_TIMEBAR, 0},
        {"timeBarBG", HUD_X_TIMEBAR, 1}, {"timeTxt", HUD_X_TIMETXT, 0},
    };
    for (size_t i = 0; i < sizeof(hud) / sizeof(hud[0]); i++) {
        if (strcmp(hud[i].name, head) != 0) continue;
        const uint8_t f = FieldOf(rest);
        const char ok = f == F_X || f == F_Y || f == F_ALPHA || f == F_ANGLE || f == F_SCALEX || f == F_SCALEY ||
                        f == F_VISIBLE || f == F_COLOR || f == F_FLIPX || f == F_ORIGX || f == F_ORIGY ||
                        f == F_WIDTH || f == F_HEIGHT || (f == F_PERCENT && hud[i].item == HUD_X_BAR);
        if (!ok) break;
        r = Var(path);   /* nome guardado para o valor padrao dos textos */
        r.kind = PR_HUDITEM;
        r.field = f;
        r.idx = (short)(hud[i].item * 2 + hud[i].bg);
        return r;
    }
    return Var(path);
}

PropRef LuaProp_Strum(int index, const char* field) {
    PropRef r = {0};
    if (index < 0 || index > 7) return r;
    const uint8_t f = FieldOf(field);
    if (f == F_NONE) {
        char n[LUA_TAG_MAX];
        snprintf(n, sizeof(n), "strum%d.%s", index, field);
        return Var(n);
    }
    r.kind = PR_STRUM;
    r.field = f;
    r.idx = (short)index;
    return r;
}

static StrumNote* Strum(int i) {
    return i < 4 ? &PlayStateStrums_Dad()[i] : &PlayStateStrums_Bf()[i - 4];
}

static double PackColor(Color c) {
    return (double)((unsigned)c.r << 16 | (unsigned)c.g << 8 | c.b);
}

static Color UnpackRgb(double v, unsigned char a) {
    const unsigned int c = (unsigned int)(long long)v;
    return (Color){(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c, a};
}

/* ------------------------------------------------------------------ */
/* Get / Set                                                           */
/* ------------------------------------------------------------------ */

static double ObjGet(const LuaObj* o, int f) {
    switch (f) {
    case F_X: return o->x;
    case F_Y: return o->y;
    case F_ALPHA: return o->alpha;
    case F_ANGLE: return o->angle;
    case F_SCALEX: return o->scaleX;
    case F_SCALEY: return o->scaleY;
    case F_VISIBLE: return o->visible;
    case F_COLOR: return PackColor(o->color);
    case F_OFFX: return o->offX;
    case F_OFFY: return o->offY;
    case F_SFX: return o->sfX;
    case F_SFY: return o->sfY;
    case F_FLIPX: return o->flipX;
    case F_FLIPY: return o->flipY;
    case F_WIDTH: return LuaObj_Width(o);
    case F_HEIGHT: return LuaObj_Height(o);
    case F_ORIGX: return o->originSet ? o->originX : o->gw * 0.5f;
    case F_ORIGY: return o->originSet ? o->originY : o->gh * 0.5f;
    case F_ANTIALIAS: return 1;
    case F_FRAME: return o->frame;
    case F_FINISHED: return o->animFinished;
    case F_FRAMEW: return o->gw;
    case F_FRAMEH: return o->gh;
    case F_TEXTSIZE: return o->textSize;
    default: return 0;
    }
}

static void ObjSet(LuaObj* o, int f, double v) {
    const float x = (float)v;
    switch (f) {
    case F_X: o->x = x; break;
    case F_Y: o->y = x; break;
    case F_ALPHA: o->alpha = x < 0.0f ? 0.0f : x; break;
    case F_ANGLE: o->angle = x; break;
    case F_SCALEX: o->scaleX = x; break;
    case F_SCALEY: o->scaleY = x; break;
    case F_VISIBLE: o->visible = v != 0.0; break;
    case F_COLOR: o->color = UnpackRgb(v, 255); break;
    case F_OFFX: o->offX = x; break;
    case F_OFFY: o->offY = x; break;
    case F_SFX: o->sfX = x; break;
    case F_SFY: o->sfY = x; break;
    case F_FLIPX: o->flipX = v != 0.0; break;
    case F_FLIPY: o->flipY = v != 0.0; break;
    case F_WIDTH: if (o->gw > 0.0f) o->scaleX = x / o->gw; break;
    case F_HEIGHT: if (o->gh > 0.0f) o->scaleY = x / o->gh; break;
    case F_ORIGX:
        if (!o->originSet) o->originY = o->gh * 0.5f;
        o->originX = x;
        o->originSet = 1;
        break;
    case F_ORIGY:
        if (!o->originSet) o->originX = o->gw * 0.5f;
        o->originY = x;
        o->originSet = 1;
        break;
    case F_FRAME: o->frame = (int)v; o->animTime = 0.0f; break;
    case F_TEXTSIZE: o->textSize = x; o->font = -1; break;
    default: break;
    }
}

static double CharGet(int t, int f) {
    const RayAnimatedObject* o = CharObj(t);
    if (o == NULL) return 0;
    const Vector2 d = CharDelta(t, o);
    switch (f) {
    case F_X: return o->position.x + d.x;
    case F_Y: return o->position.y + d.y;
    case F_ALPHA: return charAlpha[t];
    case F_ANGLE: return o->rotation;
    case F_SCALEX: return fabsf(o->scaleX);
    case F_SCALEY: return o->scaleY;
    case F_VISIBLE: return !charHidden[t];
    case F_COLOR: return PackColor(o->color);
    case F_FLIPX: return o->scaleX < 0.0f;
    case F_WIDTH: return FrameSize(o).x * fabsf(o->scaleX);
    case F_HEIGHT: return FrameSize(o).y * o->scaleY;
    case F_HCOLOR0: case F_HCOLOR1: case F_HCOLOR2: {
        const Character* c = CharOf(t);
        if (c == NULL) return 165;
        return f == F_HCOLOR0 ? c->healthColor.r : f == F_HCOLOR1 ? c->healthColor.g : c->healthColor.b;
    }
    case F_FINISHED: return AnimatedObject_FinishedAnimation(o);
    default: return 0;
    }
}

static void CharScale(int t, RayAnimatedObject* o, char yAxis, float s) {
    if (charBaseScale[t] == 0.0f) charBaseScale[t] = fabsf(o->scaleX);
    const Vector2 fs = FrameSize(o);
    const float base = charBaseScale[t];
    if (yAxis) {
        const float shift = fs.y * (base - s) * 0.5f;
        o->position.y += shift - charShift[t].y;
        charShift[t].y = shift;
        o->scaleY = s;
    } else {
        const float shift = fs.x * (base - s) * 0.5f;
        o->position.x += shift - charShift[t].x;
        charShift[t].x = shift;
        o->scaleX = o->scaleX < 0.0f ? -s : s;
    }
}

static void CharApplyAlpha(int t) {
    PlayStateAnimations_SetAlpha(t, charHidden[t] ? 0.0f : charAlpha[t]);
}

static void CharSet(int t, int f, double v) {
    RayAnimatedObject* o = CharObj(t);
    if (o == NULL) return;
    const Vector2 d = CharDelta(t, o);
    const float x = (float)v;
    switch (f) {
    case F_X: o->position.x = x - d.x; break;
    case F_Y: o->position.y = x - d.y; break;
    case F_ALPHA: charAlpha[t] = x; CharApplyAlpha(t); break;
    case F_VISIBLE: charHidden[t] = v == 0.0; CharApplyAlpha(t); break;
    case F_ANGLE: o->rotation = x; break;
    case F_SCALEX: CharScale(t, o, 0, x); break;
    case F_SCALEY: CharScale(t, o, 1, x); break;
    case F_COLOR: o->color = UnpackRgb(v, o->color.a); break;
    case F_FLIPX: if ((o->scaleX < 0.0f) != (v != 0.0)) o->scaleX = -o->scaleX; break;
    default: break;
    }
}

static double CustomCam(LuaCamera* k, int f, const double* set) {
    if (k == NULL) return 0;
    float* v = f == F_X ? &k->x : f == F_Y ? &k->y : f == F_ZOOM ? &k->zoom : f == F_ANGLE ? &k->angle :
               f == F_ALPHA ? &k->alpha : f == F_WIDTH ? &k->w : f == F_HEIGHT ? &k->h : NULL;
    if (f == F_VISIBLE) {
        if (set != NULL) k->visible = *set != 0.0;
        return k->visible;
    }
    if (v == NULL) return 0;
    if (set != NULL) *v = (float)*set;
    return *v;
}

static double CamGet(int c, int f) {
    if (c >= 3) return CustomCam(LuaCam_At(c - 3), f, NULL);
    if (c == 2) return f == F_ZOOM || f == F_ALPHA || f == F_VISIBLE ? 1 : 0;
    const Camera2D* cam = PlayStateCamera_Get((char)c);
    switch (f) {
    case F_ZOOM: return cam->zoom;
    case F_ANGLE: return cam->rotation;
    case F_ALPHA: case F_VISIBLE: return 1;
    default: return 0;
    }
}

static void CamSet(int c, int f, double v) {
    if (c >= 3) {
        (void)CustomCam(LuaCam_At(c - 3), f, &v);
        return;
    }
    if (c == 2) return;
    Camera2D* cam = PlayStateCamera_Get((char)c);
    switch (f) {
    case F_ZOOM: cam->zoom = (float)v; break;
    case F_ANGLE: PlayStateCamera_SetAngle((char)c, (float)v); break;
    case F_ALPHA: case F_VISIBLE: PlayStateEvents_SetLayerVisible((char)c, v > 0.01); break;
    default: break;
    }
}

static double StrumGet(int i, int f) {
    const RayAnimatedObject* o = &Strum(i)->object;
    switch (f) {
    case F_X: return o->position.x;
    case F_Y: return o->position.y;
    case F_ALPHA: return o->color.a / 255.0;
    case F_ANGLE: return o->rotation;
    case F_SCALEX: return o->scaleX;
    case F_SCALEY: return o->scaleY;
    case F_VISIBLE: return o->color.a > 0;
    default: return 0;
    }
}

static void StrumSet(int i, int f, double v) {
    RayAnimatedObject* o = &Strum(i)->object;
    switch (f) {
    case F_X: o->position.x = (float)v; break;
    case F_Y: o->position.y = (float)v; break;
    case F_ALPHA: o->color.a = (unsigned char)(fmin(fmax(v, 0.0), 1.0) * 255.0 + 0.5); break;
    case F_VISIBLE: if (v == 0.0) o->color.a = 0; else if (o->color.a == 0) o->color.a = 255; break;
    case F_ANGLE: o->rotation = (float)v; break;
    case F_SCALEX: o->scaleX = (float)v; break;
    case F_SCALEY: o->scaleY = (float)v; break;
    default: break;
    }
}

static double GlobalGet(int g) {
    switch (g) {
    case G_DEFZOOM: return PlayStateCamera_BaseZoom();
    case G_HEALTH: return PlayStateHealth_Get() * 2.0;
    case G_SCORE: return PlayStatePlayerInput_Score();
    case G_MISSES: return PlayStatePlayerInput_Misses();
    case G_FOLLOWX: return PlayStateCamera_Target().x;
    case G_FOLLOWY: return PlayStateCamera_Target().y;
    case G_RATE: return PlayStateAudio_Speed();
    case G_NOTECOUNT: return (double)PlayStateNoteSpawn_Count();
    case G_CAMSPEED: case G_CAMZOOMING: case G_GFSPEED: case G_SONGSPEED: case G_HITS: case G_COMBO: case G_FORCEDPOS: {
        static const char* const names[] = {[G_CAMSPEED] = "cameraSpeed", [G_CAMZOOMING] = "camZooming",
            [G_GFSPEED] = "gfSpeed", [G_SONGSPEED] = "songSpeed", [G_HITS] = "songHits", [G_COMBO] = "combo",
            [G_FORCEDPOS] = "isCameraOnForcedPos"};
        return LuaVars_Num(names[g]);
    }
    default: return 0;
    }
}

static void GlobalSet(int g, double v) {
    switch (g) {
    case G_DEFZOOM: PlayStateCamera_SetZoomOverride((float)v); break;
    case G_HEALTH: PlayStateHealth_Set((float)(v * 0.5)); break;
    case G_CAMSPEED: PlayStateCamera_SetSpeedOverride((float)v); LuaVars_SetNum("cameraSpeed", v); break;
    case G_CAMZOOMING: PlayStateCamera_SetBopEnabled(v != 0.0); LuaVars_SetBool("camZooming", v != 0.0); break;
    case G_SCORE: PlayStatePlayerInput_AddScore((int)v - PlayStatePlayerInput_Score()); break;
    case G_GFSPEED: PlayStateAnimations_SetGfSpeed((int)v); LuaVars_SetNum("gfSpeed", v); break;
    case G_FORCEDPOS:
        LuaVars_SetBool("isCameraOnForcedPos", v != 0.0);
        if (v == 0.0) PlayStateCamera_ForceFocus(0, 0.0f, 0.0f);
        break;
    case G_FOLLOWX: case G_FOLLOWY: {
        Camera2D* cam = PlayStateCamera_Get(0);
        if (g == G_FOLLOWX) cam->target.x = (float)v;
        else cam->target.y = (float)v;
        break;
    }
    default: break;
    }
}

static char HudDefault(const char* path, double* out);

/* Valor do HUD sem transformacao do script (textos: posicao padrao da Psych). */
static double HudBase(const PropRef* r, int item, char bg) {
    double v = 0.0;
    if (item == HUD_X_BAR) {
        const Rectangle b = PlayStateHealth_BarRect((char)!bg);
        return r->field == F_X ? b.x : r->field == F_Y ? b.y : r->field == F_WIDTH ? b.width : b.height;
    }
    if (item == HUD_X_ICON_P1 || item == HUD_X_ICON_P2) {
        const Vector2 p = PlayStateHealth_IconPos(item == HUD_X_ICON_P1);
        return r->field == F_X ? p.x : r->field == F_Y ? p.y : 150.0;
    }
    (void)HudDefault(r->name, &v);
    return v;
}

static double HudGet(const PropRef* r) {
    const int item = r->idx / 2;
    const HudXform* x = PlayStateHealth_Xform((HudXformItem)item);
    const char icon = item == HUD_X_ICON_P1 || item == HUD_X_ICON_P2;
    switch (r->field) {
    case F_PERCENT: return PlayStateHealth_Get() * 100.0;   /* vida do engine 0..1 */
    case F_ALPHA: return x->alpha;
    case F_VISIBLE: return !x->hidden;
    case F_ANGLE: return x->angle;
    case F_SCALEX: return x->scaleX * (icon ? PlayStateHealth_IconBop() : 1.0f);
    case F_SCALEY: return x->scaleY * (icon ? PlayStateHealth_IconBop() : 1.0f);
    case F_COLOR: return PackColor(x->color);
    case F_FLIPX: return x->flipX;
    case F_ORIGX: return x->originSet ? x->originX : 75.0;
    case F_ORIGY: return x->originSet ? x->originY : 75.0;
    case F_X: case F_Y:
        if (item <= HUD_X_ICON_P2) return HudBase(r, item, (char)(r->idx & 1));
        return HudBase(r, item, 0) + (r->field == F_X ? x->x : x->y);
    default: return HudBase(r, item, (char)(r->idx & 1));
    }
}

static void HudSet(const PropRef* r, double v) {
    const int item = r->idx / 2;
    HudXform* x = PlayStateHealth_Xform((HudXformItem)item);
    const float f = (float)v;
    switch (r->field) {
    case F_ALPHA: x->alpha = f; break;
    case F_VISIBLE: x->hidden = v == 0.0; break;
    case F_ANGLE: x->angle = f; break;
    case F_SCALEX: x->scaleX = f; break;
    case F_SCALEY: x->scaleY = f; break;
    case F_COLOR: x->color = UnpackRgb(v, 255); break;
    case F_FLIPX: x->flipX = v != 0.0; break;
    case F_ORIGX: case F_ORIGY:
        if (!x->originSet) x->originX = x->originY = 75.0f;
        if (r->field == F_ORIGX) x->originX = f;
        else x->originY = f;
        x->originSet = 1;
        break;
    case F_X: case F_Y: {
        /* barra: guarda o x/y do healthBar (BG fica 4 px antes); icones: absoluto; textos: deslocamento */
        const float pad = item == HUD_X_BAR && (r->idx & 1) ? 4.0f : 0.0f;
        const float val = item <= HUD_X_ICON_P2 ? f + pad : f - (float)HudBase(r, item, 0);
        if (r->field == F_X) { x->x = val; x->posX = 1; }
        else { x->y = val; x->posY = 1; }
        break;
    }
    default: break;
    }
}

double LuaProp_Get(const PropRef* r) {
    switch (r->kind) {
    case PR_OBJ: {
        const LuaObj* o = LuaObj_At(r->idx);
        return o ? ObjGet(o, r->field) : 0;
    }
    case PR_CHAR: return CharGet(r->idx, r->field);
    case PR_CAM: return CamGet(r->idx, r->field);
    case PR_STRUM: return StrumGet(r->idx, r->field);
    case PR_GLOBAL: return GlobalGet(r->field);
    case PR_HUDITEM: return HudGet(r);
    case PR_VAR: return LuaVars_Num(r->name);
    default: return 0;
    }
}

void LuaProp_Set(const PropRef* r, double v) {
    switch (r->kind) {
    case PR_OBJ: {
        LuaObj* o = LuaObj_At(r->idx);
        if (o) ObjSet(o, r->field, v);
        break;
    }
    case PR_CHAR: CharSet(r->idx, r->field, v); break;
    case PR_CAM: CamSet(r->idx, r->field, v); break;
    case PR_STRUM: StrumSet(r->idx, r->field, v); break;
    case PR_GLOBAL: GlobalSet(r->field, v); break;
    case PR_HUDITEM: HudSet(r, v); break;
    case PR_VAR: LuaVars_SetNum(r->name, v); break;
    default: break;
    }
}

/* ------------------------------------------------------------------ */
/* Ponte com o Lua                                                     */
/* ------------------------------------------------------------------ */

static void PushNum(lua_State* L, double v) {
    if (v == floor(v) && fabs(v) < 9.0e15) lua_pushinteger(L, (lua_Integer)v);
    else lua_pushnumber(L, v);
}

static char IsBoolField(int f) {
    return f == F_VISIBLE || f == F_FLIPX || f == F_FLIPY || f == F_ANTIALIAS || f == F_FINISHED;
}

/* HUD da Psych sem objeto no engine (healthBarBG.y, iconP1.x...): valores de leitura plausiveis. */
static char HudDefault(const char* path, double* out) {
    static const char* const heads[] = {"healthBar", "healthBarBG", "iconP1", "iconP2", "scoreTxt", "timeBar",
                                        "timeBarBG", "timeTxt", "botplayTxt", "judgementCounter"};
    const char* dot = strchr(path, '.');
    if (dot == NULL) return 0;
    const size_t hn = (size_t)(dot - path);
    char known = 0;
    for (size_t i = 0; i < sizeof(heads) / sizeof(heads[0]) && !known; i++)
        known = strlen(heads[i]) == hn && strncmp(path, heads[i], hn) == 0;
    if (!known) return 0;
    const char* f = dot + 1;
    const float barY = PlayStateHealth_BarY();
    const char icon = path[0] == 'i';
    const char time = path[0] == 't';
    *out = 0.0;
    if (!strcmp(f, "alpha") || !strcmp(f, "visible") || !strncmp(f, "scale.", 6)) *out = 1.0;
    else if (!strcmp(f, "y")) *out = icon ? barY - 75.0f : time ? (SCROLL_IS_DOWN(gameOptions.scroll) ? 676.0 : 19.0)
                                 : path[0] == 's' ? barY + 36.0f : barY;
    else if (!strcmp(f, "x")) *out = icon ? (path[5] == '1' ? 640.0 : 540.0) : time ? 440.0 : 340.0;
    else if (!strcmp(f, "width")) *out = icon ? 150.0 : 601.0;
    else if (!strcmp(f, "height")) *out = icon ? 150.0 : 19.0;
    return 1;
}

static void PushRef(lua_State* L, const PropRef* r) {
    if (r->kind == PR_VAR) {
        double v;
        if (!LuaVars_Push(L, r->name) && HudDefault(r->name, &v)) {
            lua_pop(L, 1);
            PushNum(L, v);
        }
        return;
    }
    if (r->field == F_ANIMNAME) {
        if (r->kind == PR_OBJ) {
            const LuaObj* o = LuaObj_At(r->idx);
            lua_pushstring(L, o ? LuaObj_AnimName(o) : "");
        } else if (r->kind == PR_CHAR) {
            lua_pushstring(L, CharAnimName(r->idx));
        } else {
            lua_pushstring(L, "");
        }
        return;
    }
    if (r->field == F_TEXT && r->kind == PR_OBJ) {
        const LuaObj* o = LuaObj_At(r->idx);
        lua_pushstring(L, o && o->text ? o->text : "");
        return;
    }
    if (r->kind == PR_GLOBAL && (r->field == G_CAMZOOMING || r->field == G_FORCEDPOS)) {
        lua_pushboolean(L, LuaProp_Get(r) != 0.0);
        return;
    }
    const double v = LuaProp_Get(r);
    if (IsBoolField(r->field) && r->kind != PR_GLOBAL) lua_pushboolean(L, v != 0.0);
    else PushNum(L, v);
}

void LuaProp_Push(lua_State* L, const char* path) {
    const char* arr = strstr(path, ".healthColorArray");
    if (arr != NULL && arr[17] == 0) {   /* tabela {r, g, b} como na Psych */
        char head[32];
        snprintf(head, sizeof(head), "%.*s", (int)(arr - path), path);
        const Character* c = CharOf(LuaProp_CharTarget(head));
        const Color hc = c != NULL && c->hasHealthColor ? c->healthColor : (Color){161, 161, 161, 255};
        lua_createtable(L, 3, 0);
        lua_pushinteger(L, hc.r);
        lua_rawseti(L, -2, 1);
        lua_pushinteger(L, hc.g);
        lua_rawseti(L, -2, 2);
        lua_pushinteger(L, hc.b);
        lua_rawseti(L, -2, 3);
        return;
    }
    const PropRef r = LuaProp_Resolve(path);
    PushRef(L, &r);
}

static double LuaNum(lua_State* L, int idx) {
    const int t = lua_type(L, idx);
    if (t == LUA_TBOOLEAN) return lua_toboolean(L, idx) ? 1.0 : 0.0;
    if (t == LUA_TNUMBER) return lua_tonumber(L, idx);
    if (t == LUA_TSTRING) {
        const char* s = lua_tostring(L, idx);
        if (!strcmp(s, "true")) return 1.0;
        if (!strcmp(s, "false")) return 0.0;
        return atof(s);
    }
    return 0.0;
}

void LuaProp_SetFromLua(lua_State* L, const char* path, int idx) {
    const PropRef r = LuaProp_Resolve(path);
    if (r.kind == PR_VAR) {
        LuaVars_SetFromLua(L, r.name, idx);
        return;
    }
    if (r.kind == PR_OBJ && r.field == F_TEXT) {
        LuaObj* o = LuaObj_At(r.idx);
        if (o) LuaObj_SetText(o, luaL_tolstring(L, idx, NULL));
        lua_pop(L, 1);
        return;
    }
    if (r.field == F_COLOR) {
        const Color c = LuaProp_ParseColor(L, idx);
        LuaProp_Set(&r, PackColor(c));
        return;
    }
    LuaProp_Set(&r, LuaNum(L, idx));
}

static PropRef GroupStrum(const char* group, int i, const char* field) {
    if (!strcmp(group, "strumLineNotes")) return LuaProp_Strum(i, field);
    if (!strcmp(group, "opponentStrums")) return LuaProp_Strum(i, field);
    if (!strcmp(group, "playerStrums")) return LuaProp_Strum(4 + i, field);
    return (PropRef){0};
}

void LuaProp_PushGroup(lua_State* L, const char* group, int i, const char* field) {
    const PropRef r = GroupStrum(group, i, field);
    if (r.kind != PR_NONE) {
        PushRef(L, &r);
        return;
    }
    if (!strcmp(group, "notes") || !strcmp(group, "unspawnNotes")) {
        const Note* notes = PlayStateNoteSpawn_Notes();
        if (i < 0 || (size_t)i >= PlayStateNoteSpawn_Count()) {
            lua_pushnil(L);
            return;
        }
        const Note* n = &notes[i];
        if (!strcmp(field, "strumTime")) PushNum(L, n->time * 1000.0);
        else if (!strcmp(field, "noteData")) lua_pushinteger(L, n->id);
        else if (!strcmp(field, "mustPress")) lua_pushboolean(L, n->mustHit);
        else if (!strcmp(field, "noteType")) lua_pushstring(L, n->type ? NoteTypes_Name(n->type) : "");
        else if (!strcmp(field, "isSustainNote")) lua_pushboolean(L, 0);
        else if (!strcmp(field, "sustainLength")) PushNum(L, n->length * 1000.0);
        else if (!strcmp(field, "wasGoodHit")) lua_pushboolean(L, n->pressed);
        else if (!strcmp(field, "tooLate")) lua_pushboolean(L, n->missed);
        else if (!strcmp(field, "gfNote")) lua_pushboolean(L, n->gfSection || NoteTypes_Get(n->type)->gfNote);
        else if (!strcmp(field, "noAnimation")) lua_pushboolean(L, NoteTypes_Get(n->type)->noAnimation);
        else if (!strcmp(field, "ignoreNote"))
            lua_pushboolean(L, n->mustHit ? NoteTypes_Get(n->type)->ignorePlayer : NoteTypes_Get(n->type)->ignoreOpponent);
        else if (!strcmp(field, "hitCausesMiss")) lua_pushboolean(L, NoteTypes_Get(n->type)->hitCausesMiss);
        else if (!strcmp(field, "texture")) lua_pushstring(L, NoteTypes_Get(n->type)->texture);
        else if (!strcmp(field, "visible")) lua_pushboolean(L, 1);
        else if (!strcmp(field, "alpha")) lua_pushinteger(L, 1);
        else lua_pushnil(L);
        return;
    }
    lua_pushnil(L);
}

void LuaProp_SetGroup(lua_State* L, const char* group, int i, const char* field, int idx) {
    const PropRef r = GroupStrum(group, i, field);
    if (r.kind == PR_VAR) LuaVars_SetFromLua(L, r.name, idx);
    else if (r.kind != PR_NONE) LuaProp_Set(&r, LuaNum(L, idx));
    /* notes/unspawnNotes: texture, hitHealth, ignoreNote... ja vem do NoteTypes (custom_notetypes em C) */
}

void LuaProp_PushClass(lua_State* L, const char* cls, const char* field) {
    const char* dot = strrchr(cls, '.');
    const char* c = dot ? dot + 1 : cls;
    if (!strcmp(c, "FlxG")) {
        if (!strcmp(field, "width")) { lua_pushinteger(L, 1280); return; }
        if (!strcmp(field, "height")) { lua_pushinteger(L, 720); return; }
        if (!strcmp(field, "camera.zoom")) { PushNum(L, PlayStateCamera_Get(0)->zoom); return; }
        if (!strcmp(field, "elapsed")) { PushNum(L, GetFrameTime()); return; }
        if (!strncmp(field, "keys.justPressed.", 17) || !strncmp(field, "keys.pressed.", 13)) {
            const char jp = field[5] == 'j';
            const int k = LuaApi_KeyCode(field + (jp ? 17 : 13));
            lua_pushboolean(L, k != 0 && (jp ? IsKeyPressed(k) : IsKeyDown(k)));
            return;
        }
    }
    if (!strcmp(c, "Conductor")) {
        if (!strcmp(field, "songPosition")) { PushNum(L, PlayStateBeat_Time() * 1000.0); return; }
        if (!strcmp(field, "stepCrochet")) { PushNum(L, PlayStateBeat_StepCrochet() * 1000.0); return; }
        if (!strcmp(field, "crochet")) { PushNum(L, PlayStateBeat_StepCrochet() * 4000.0); return; }
    }
    if (!strcmp(c, "ClientPrefs")) {
        const char* f = strncmp(field, "data.", 5) == 0 ? field + 5 : field;
        if (!strcmp(f, "downScroll")) { lua_pushboolean(L, SCROLL_IS_DOWN(gameOptions.scroll)); return; }
        if (!strcmp(f, "middleScroll")) { lua_pushboolean(L, SCROLL_IS_MIDDLE(gameOptions.scroll)); return; }
        if (!strcmp(f, "ghostTapping")) { lua_pushboolean(L, gameOptions.ghost); return; }
        if (!strcmp(f, "framerate")) { lua_pushinteger(L, 60); return; }
        if (!strcmp(f, "shaders")) { lua_pushboolean(L, gameOptions.shaders); return; }
        if (!strcmp(f, "flashing") || !strcmp(f, "camZooms")) { lua_pushboolean(L, 1); return; }
        if (!strcmp(f, "lowQuality")) { lua_pushboolean(L, 0); return; }
    }
    if (!strcmp(c, "PlayState")) {
        if (!strcmp(field, "isStoryMode")) { lua_pushboolean(L, LuaCore_StoryMode()); return; }
    }
    char n[LUA_TAG_MAX];
    snprintf(n, sizeof(n), "%s.%s", c, field);
    (void)LuaVars_Push(L, n);
}

/* ------------------------------------------------------------------ */
/* Cores                                                               */
/* ------------------------------------------------------------------ */

Color LuaProp_ColorFromHex(const char* s) {
    if (s == NULL) return WHITE;
    while (*s == ' ' || *s == '#') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    const size_t n = strlen(s);
    if (n == 0) return WHITE;
    {
        static const struct { const char* n; Color c; } names[] = {
            {"white", WHITE}, {"black", BLACK}, {"red", {255, 0, 0, 255}}, {"green", {0, 128, 0, 255}},
            {"blue", {0, 0, 255, 255}}, {"yellow", {255, 255, 0, 255}}, {"gray", GRAY}, {"grey", GRAY},
            {"purple", {128, 0, 128, 255}}, {"orange", {255, 165, 0, 255}}, {"cyan", {0, 255, 255, 255}},
            {"pink", {255, 192, 203, 255}}, {"lime", {0, 255, 0, 255}}, {"transparent", {0, 0, 0, 0}},
        };
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            size_t k = 0;
            while (names[i].n[k] && tolower((unsigned char)s[k]) == names[i].n[k]) k++;
            if (names[i].n[k] == 0 && s[k] == 0) return names[i].c;
        }
    }
    const unsigned long v = strtoul(s, NULL, 16);
    if (n > 6) return (Color){(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, (unsigned char)(v >> 24)};
    return (Color){(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, 255};
}

Color LuaProp_ParseColor(lua_State* L, int idx) {
    if (lua_type(L, idx) == LUA_TNUMBER) {
        const long long v = (long long)lua_tonumber(L, idx);
        const unsigned int u = (unsigned int)v;
        Color c = {(unsigned char)(u >> 16), (unsigned char)(u >> 8), (unsigned char)u, (unsigned char)(u >> 24)};
        if (c.a == 0 && (u >> 24) == 0) c.a = 255;   /* 0xRRGGBB sem alfa */
        return c;
    }
    return LuaProp_ColorFromHex(lua_tostring(L, idx));
}

void LuaProp_ResetChars(void) {
    for (int t = 0; t < 3; t++) {
        charShift[t] = (Vector2){0, 0};
        charBaseScale[t] = 0.0f;
        charAlpha[t] = 1.0f;
        charHidden[t] = 0;
    }
}
