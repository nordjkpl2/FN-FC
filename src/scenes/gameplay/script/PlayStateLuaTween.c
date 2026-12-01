/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaTween.c - doTween*, noteTween*, runTimer (pools fixos; so os ativos rodam no frame).
 * Easings do FlxEase pelo nome da Psych (linear, quadOut, sineInOut, backOut...).
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define LUA_TWEENS_MAX 1024   /* particulas de mods (2 tweens de 6 s por step a 465 BPM) passam de 256 */
#define LUA_TIMERS_MAX 128
#define LUA_TWEEN_DONEFN 32   /* startTween com onComplete ativos ao mesmo tempo */

typedef struct {
    char tag[LUA_TAG_MAX];
    uint32_t hash;
    uint8_t active, ease, color;
    uint8_t notify;       /* 0 = sem aviso, 1 = onTweenCompleted, 2 = doneFns[done] */
    uint8_t waiting;      /* startDelay: o valor inicial e lido quando comeca */
    uint8_t done;         /* 1 + indice em doneFns; 0 = nenhum */
    PropRef ref;
    float t, dur, from, to;
    Color cFrom, cTo;
} Tween;

typedef struct {
    char tag[LUA_TAG_MAX];
    uint32_t hash;
    uint8_t active;
    float t, dur;
    int loops, done;
} Timer;

static Tween tweens[LUA_TWEENS_MAX];
static int tweenHigh;
static struct { char fn[48]; char tag[LUA_TAG_MAX]; char vars[LUA_TAG_MAX]; uint8_t used; } doneFns[LUA_TWEEN_DONEFN];

static void DropDone(Tween* t) {
    if (t->done > 0) doneFns[t->done - 1].used = 0;
    t->done = 0;
}
static Timer timers[LUA_TIMERS_MAX];
static int timerHigh;

/* ------------------------------------------------------------------ */
/* Easing                                                              */
/* ------------------------------------------------------------------ */

enum { E_LINEAR, E_QUAD, E_CUBE, E_QUART, E_QUINT, E_SINE, E_CIRC, E_EXPO, E_BACK, E_ELASTIC, E_BOUNCE,
       E_SMOOTHSTEP, E_SMOOTHERSTEP, E_KINDS };
enum { M_IN = 0, M_OUT = 1, M_INOUT = 2 };

int LuaEase_Parse(const char* s) {
    static const char* const names[E_KINDS] = {"linear", "quad", "cube", "quart", "quint", "sine", "circ", "expo",
                                               "back", "elastic", "bounce", "smoothstep", "smootherstep"};
    if (s == NULL) return 0;
    char low[32];
    size_t n = 0;
    for (; s[n] && n < sizeof(low) - 1; n++) low[n] = (char)tolower((unsigned char)s[n]);
    low[n] = 0;
    for (int k = 1; k < E_KINDS; k++) {
        const size_t len = strlen(names[k]);
        if (strncmp(low, names[k], len) != 0) continue;
        const char* m = low + len;
        if (k == E_QUAD && strncmp(low, "quart", 5) == 0) continue;
        int mode = M_INOUT;
        if (strcmp(m, "in") == 0) mode = M_IN;
        else if (strcmp(m, "out") == 0) mode = M_OUT;
        return k * 3 + mode;
    }
    return 0;
}

static float BounceOut(float t) {
    if (t < 1.0f / 2.75f) return 7.5625f * t * t;
    if (t < 2.0f / 2.75f) { t -= 1.5f / 2.75f; return 7.5625f * t * t + 0.75f; }
    if (t < 2.5f / 2.75f) { t -= 2.25f / 2.75f; return 7.5625f * t * t + 0.9375f; }
    t -= 2.625f / 2.75f;
    return 7.5625f * t * t + 0.984375f;
}

static float EaseIn(int k, float t) {
    switch (k) {
    case E_QUAD: return t * t;
    case E_CUBE: return t * t * t;
    case E_QUART: return t * t * t * t;
    case E_QUINT: return t * t * t * t * t;
    case E_SINE: return 1.0f - cosf(t * PI * 0.5f);
    case E_CIRC: return 1.0f - sqrtf(1.0f - t * t);
    case E_EXPO: return t <= 0.0f ? 0.0f : powf(2.0f, 10.0f * (t - 1.0f));
    case E_BACK: return t * t * (2.70158f * t - 1.70158f);
    case E_ELASTIC:
        if (t <= 0.0f || t >= 1.0f) return t;
        return -powf(2.0f, 10.0f * (t - 1.0f)) * sinf((t - 1.0f - 0.1f) * (2.0f * PI) / 0.4f);
    case E_BOUNCE: return 1.0f - BounceOut(1.0f - t);
    case E_SMOOTHSTEP: return t * t * (3.0f - 2.0f * t);
    case E_SMOOTHERSTEP: return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    default: return t;
    }
}

static float LuaEase_Apply(int ease, float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const int k = ease / 3, m = ease % 3;
    if (k == E_LINEAR) return t;
    if (k == E_SMOOTHSTEP || k == E_SMOOTHERSTEP) return EaseIn(k, t);
    if (m == M_IN) return EaseIn(k, t);
    if (m == M_OUT) return 1.0f - EaseIn(k, 1.0f - t);
    return t < 0.5f ? EaseIn(k, t * 2.0f) * 0.5f : 1.0f - EaseIn(k, (1.0f - t) * 2.0f) * 0.5f;
}

/* ------------------------------------------------------------------ */
/* Tweens                                                              */
/* ------------------------------------------------------------------ */

static Tween* TweenSlot(const char* tag) {
    const uint32_t h = LuaCore_Hash(tag);
    Tween* free_ = NULL;
    for (int i = 0; i < tweenHigh; i++) {
        Tween* t = &tweens[i];
        if (t->active && t->hash == h && strcmp(t->tag, tag) == 0) return t;   /* mesma tag: substitui */
        if (!t->active && free_ == NULL) free_ = t;
    }
    if (free_ != NULL) return free_;
    if (tweenHigh < LUA_TWEENS_MAX) return &tweens[tweenHigh++];
    /* cheio: termina o mais adiantado (vai ao valor final, sem callback) em vez de perder o novo */
    Tween* old = &tweens[0];
    float best = -1.0f;
    for (int i = 0; i < tweenHigh; i++) {
        const float p = tweens[i].dur > 0.0f ? tweens[i].t / tweens[i].dur : 1.0f;
        if (p > best) { best = p; old = &tweens[i]; }
    }
    if (old->color)
        LuaProp_Set(&old->ref, (double)((unsigned)old->cTo.r << 16 | (unsigned)old->cTo.g << 8 | old->cTo.b));
    else
        LuaProp_Set(&old->ref, old->to);
    return old;
}

void LuaTween_Start(const char* tag, const PropRef* ref, float to, float dur, int ease) {
    if (ref->kind == PR_NONE) return;
    Tween* t = TweenSlot(tag);
    if (t == NULL) return;
    snprintf(t->tag, sizeof(t->tag), "%s", tag);
    t->hash = LuaCore_Hash(t->tag);
    t->active = 1;
    t->color = 0;
    t->notify = 1;
    t->waiting = 0;
    DropDone(t);
    t->ease = (uint8_t)ease;
    t->ref = *ref;
    t->t = 0.0f;
    t->dur = dur;
    t->from = (float)LuaProp_Get(ref);
    t->to = to;
}

static Color UnpackColor(double v) {
    const unsigned int c = (unsigned int)(long long)v;
    return (Color){(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c, 255};
}

void LuaTween_StartColor(const char* tag, const PropRef* ref, Color to, float dur, int ease) {
    if (ref->kind == PR_NONE) return;
    Tween* t = TweenSlot(tag);
    if (t == NULL) return;
    snprintf(t->tag, sizeof(t->tag), "%s", tag);
    t->hash = LuaCore_Hash(t->tag);
    t->active = 1;
    t->color = 1;
    t->notify = 1;
    t->waiting = 0;
    DropDone(t);
    t->ease = (uint8_t)ease;
    t->ref = *ref;
    t->t = 0.0f;
    t->dur = dur;
    t->cFrom = UnpackColor(LuaProp_Get(ref));
    t->cTo = to;
}

void LuaTween_Cancel(const char* tag) {
    const uint32_t h = LuaCore_Hash(tag);
    for (int i = 0; i < tweenHigh; i++)
        if (tweens[i].active && tweens[i].hash == h && strcmp(tweens[i].tag, tag) == 0) {
            tweens[i].active = 0;
            DropDone(&tweens[i]);
        }
}

void LuaTween_StartGroup(const char* tag, const PropRef* refs, const float* to, int n, float dur, int ease,
                         float delay, int notify, const char* doneFn, const char* vars) {
    LuaTween_Cancel(tag);
    char first = 1;
    for (int k = 0; k < n; k++) {
        if (refs[k].kind == PR_NONE) continue;
        Tween* t = NULL;
        for (int i = 0; i < tweenHigh && t == NULL; i++)
            if (!tweens[i].active) t = &tweens[i];
        if (t == NULL) {
            if (tweenHigh >= LUA_TWEENS_MAX) return;
            t = &tweens[tweenHigh++];
        }
        snprintf(t->tag, sizeof(t->tag), "%s", tag);
        t->hash = LuaCore_Hash(t->tag);
        t->active = 1;
        t->color = 0;
        t->ease = (uint8_t)ease;
        t->ref = refs[k];
        t->t = delay > 0.0f ? -delay : 0.0f;
        t->dur = dur;
        t->waiting = delay > 0.0f;
        t->from = t->waiting ? 0.0f : (float)LuaProp_Get(&refs[k]);
        t->to = to[k];
        t->notify = first ? (uint8_t)notify : 0;   /* um aviso por grupo */
        t->done = 0;
        if (first && notify == 2) {
            for (int d = 0; d < LUA_TWEEN_DONEFN && t->done == 0; d++) {
                if (doneFns[d].used) continue;
                doneFns[d].used = 1;
                snprintf(doneFns[d].fn, sizeof(doneFns[d].fn), "%s", doneFn ? doneFn : "");
                snprintf(doneFns[d].tag, sizeof(doneFns[d].tag), "tween_%s", tag);
                snprintf(doneFns[d].vars, sizeof(doneFns[d].vars), "%s", vars ? vars : "");
                t->done = (uint8_t)(d + 1);
            }
        }
        first = 0;
    }
}

void LuaTween_DropObj(int objIndex) {
    for (int i = 0; i < tweenHigh; i++)
        if (tweens[i].active && tweens[i].ref.kind == PR_OBJ && tweens[i].ref.idx == objIndex) {
            tweens[i].active = 0;
            DropDone(&tweens[i]);
        }
}

static unsigned char LerpByte(unsigned char a, unsigned char b, float p) {
    return (unsigned char)((float)a + ((float)b - (float)a) * p + 0.5f);
}

/* ------------------------------------------------------------------ */
/* Timers                                                              */
/* ------------------------------------------------------------------ */

void LuaTimer_Start(const char* tag, float secs, int loops) {
    const uint32_t h = LuaCore_Hash(tag);
    Timer* slot = NULL;
    for (int i = 0; i < timerHigh && slot == NULL; i++)
        if (timers[i].active && timers[i].hash == h && strcmp(timers[i].tag, tag) == 0) slot = &timers[i];
    for (int i = 0; i < timerHigh && slot == NULL; i++)
        if (!timers[i].active) slot = &timers[i];
    if (slot == NULL) {
        if (timerHigh >= LUA_TIMERS_MAX) return;
        slot = &timers[timerHigh++];
    }
    snprintf(slot->tag, sizeof(slot->tag), "%s", tag);
    slot->hash = LuaCore_Hash(slot->tag);
    slot->active = 1;
    slot->t = 0.0f;
    slot->dur = secs > 0.0f ? secs : 0.0f;
    slot->loops = loops < 0 ? 0 : loops;
    slot->done = 0;
}

void LuaTimer_Cancel(const char* tag) {
    const uint32_t h = LuaCore_Hash(tag);
    for (int i = 0; i < timerHigh; i++)
        if (timers[i].active && timers[i].hash == h && strcmp(timers[i].tag, tag) == 0) timers[i].active = 0;
}

/* ------------------------------------------------------------------ */
/* Frame                                                               */
/* ------------------------------------------------------------------ */

void LuaTween_Update(float dt) {
    char tag[LUA_TAG_MAX];
    for (int i = 0; i < tweenHigh; i++) {
        Tween* t = &tweens[i];
        if (!t->active) continue;
        t->t += dt;
        if (t->t < 0.0f) continue;   /* startDelay */
        if (t->waiting) {
            t->waiting = 0;
            t->from = (float)LuaProp_Get(&t->ref);
        }
        const float p = t->dur > 0.0f ? t->t / t->dur : 1.0f;
        const float e = LuaEase_Apply(t->ease, p > 1.0f ? 1.0f : p);
        if (t->color) {
            const unsigned int c = (unsigned)LerpByte(t->cFrom.r, t->cTo.r, e) << 16 |
                                   (unsigned)LerpByte(t->cFrom.g, t->cTo.g, e) << 8 | LerpByte(t->cFrom.b, t->cTo.b, e);
            LuaProp_Set(&t->ref, (double)c);
        } else {
            LuaProp_Set(&t->ref, t->from + (t->to - t->from) * e);
        }
        if (p >= 1.0f) {
            t->active = 0;
            if (t->notify == 1) {
                memcpy(tag, t->tag, sizeof(tag));
                LuaCore_CallTweenDone(tag);   /* pode criar tweens novos: o pool e fixo, seguro */
            } else if (t->notify == 2 && t->done > 0) {
                char fn[48], vars[LUA_TAG_MAX];
                const int d = t->done - 1;
                memcpy(fn, doneFns[d].fn, sizeof(fn));
                memcpy(tag, doneFns[d].tag, sizeof(tag));
                memcpy(vars, doneFns[d].vars, sizeof(vars));
                DropDone(t);
                LuaCore_CallNamed(fn, tag, vars);
            }
        }
    }
    while (tweenHigh > 0 && !tweens[tweenHigh - 1].active) tweenHigh--;

    for (int i = 0; i < timerHigh; i++) {
        Timer* tm = &timers[i];
        if (!tm->active) continue;
        tm->t += dt;
        if (tm->t < tm->dur) continue;
        tm->t -= tm->dur;
        tm->done++;
        const int left = tm->loops > 0 ? tm->loops - tm->done : 0;
        if (tm->loops > 0 && left <= 0) tm->active = 0;
        memcpy(tag, tm->tag, sizeof(tag));
        LuaCore_CallTimerDone(tag, tm->loops, left);
        if (tm->dur <= 0.0f) tm->active = 0;   /* timer de 0 s com loop infinito: uma vez so */
    }
    while (timerHigh > 0 && !timers[timerHigh - 1].active) timerHigh--;
}

void LuaTween_Clear(void) {
    tweenHigh = 0;
    timerHigh = 0;
    memset(tweens, 0, sizeof(tweens));
    memset(timers, 0, sizeof(timers));
    memset(doneFns, 0, sizeof(doneFns));
}
