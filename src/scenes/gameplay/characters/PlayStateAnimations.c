/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateAnimations.c - personagens do PlayState (oponente, BF, GF).
 */

#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/flow/PlayStateDeath.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/stage/PlayStateStage.h"
#include "scenes/gameplay/characters/PlayStateBeat.h"
#include "scenes/gameplay/characters/PlayStateExtraChars.h"
#include "logic/notes/NoteTypes.h"
#include "GameData.h"
#include "Game.h"
#include "core/Log.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Girlfriend gf;
static char gfLoaded;   /* GF carregada nesta musica (descarregar so se sim) */
static char gfHidden;   /* GF nao e desenhada (chart, stage ou "empty"); pode estar carregada */
static Character bf;
static Character dad;

static Sound missSFX[3];
static Sound hitSFX;

static const char* const noGfNames[] = {
    "empty", "none", "nogf", "no-gf", "nogirlfriend", "no_gf", "__not_have_a_gf", "air", ""
};

Character* PlayStateAnimations_Dad(void) { return &dad; }
Character* PlayStateAnimations_Bf(void)  { return &bf; }
Girlfriend* PlayStateAnimations_Gf(void) { return &gf; }
Girlfriend* PlayStateAnimations_GfLoaded(void) { return gfLoaded ? &gf : NULL; }

/* ---- Estado dos eventos Psych (ResetEvents) ---- */
typedef struct {
    char on;
    double until;   /* tempo da musica em que acaba; < 0 = quando a animacao terminar */
} SpecialAnim;
static SpecialAnim special[3];   /* 0 = oponente, 1 = BF, 2 = GF */
static int gfSpeed = 1;
static int baseIdle[2];          /* idle original do oponente / BF (Alt Idle Animation volta a ele) */
static int baseGfAnims[2];

static void SaveBaseIdles(void) {
    baseIdle[0] = dad.animations.idle;
    baseIdle[1] = bf.animations.idle;
    baseGfAnims[0] = gf.anims[0];
    baseGfAnims[1] = gf.anims[1];
}

/* ------------------------------------------------------------------ */
/* Pool de personagens: todo personagem da musica (inicial ou de Change Character) e carregado
 * uma vez e fica aqui ate o Unload. dad/bf/gf sao copias rasas de uma entrada (textura e
 * animacoes ficam no pool), entao trocar e copiar o struct, sem disco. */
/* ------------------------------------------------------------------ */

typedef struct {
    char name[64];
    int side;                       /* 0 = oponente, 1 = BF, 2 = GF */
    union { Character c; Girlfriend g; };
} PoolChar;

static PoolChar* pool;
static int poolCount, poolCap;
static int active[3] = { -1, -1, -1 };     /* entrada em uso em cada lado; -1 = nenhuma (GF escondida) */
static int startChar[3] = { -1, -1, -1 };  /* personagem do inicio da musica (Reset volta a ele) */
static char startGfHidden;

static int PoolFind(int side, const char* name) {
    for (int i = 0; i < poolCount; i++)
        if (pool[i].side == side && strncmp(pool[i].name, name, sizeof(pool[i].name) - 1) == 0) return i;
    return -1;
}

/* Acha ou carrega (uma vez) o personagem do lado. */
static int PoolGet(int side, const char* name) {
    const int found = PoolFind(side, name);
    if (found >= 0) return found;
    if (poolCount == poolCap) {
        const int cap = poolCap ? poolCap * 2 : 8;
        PoolChar* p = realloc(pool, (size_t)cap * sizeof(*p));
        if (p == NULL) Log_Fatal("PlayStateAnimations: sem memoria para o pool de personagens");
        pool = p;
        poolCap = cap;
    }
    PoolChar* e = &pool[poolCount];
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->side = side;
    if (side == 2) Girlfriend_Load(&e->g, name);
    else Character_Load(&e->c, name, side == 0 ? CHAR_DAD : CHAR_BF);
    return poolCount++;
}

static void PoolFree(void) {
    for (int i = 0; i < poolCount; i++) {
        if (pool[i].side == 2) {
            AnimationSet_FreeAll(&pool[i].g.object.animationSet);
        } else {
            UnloadTexture(pool[i].c.icon);
            AnimationSet_FreeAll(&pool[i].c.object.animationSet);
        }
    }
    free(pool);
    pool = NULL;
    poolCount = poolCap = 0;
    for (int s = 0; s < 3; s++) active[s] = startChar[s] = -1;
}

void PlayStateAnimations_Prefetch(const Song* song, const char* songDir, const char* opponent) {
    /* GF escondida no chart (gfVersion "empty"/"none"...) ou no stage: nao carrega nada dela. */
    gfHidden = 0;
    for (size_t i = 0; i < sizeof(noGfNames) / sizeof(noGfNames[0]); i++) {
        if (strcmp(song->gfVersion, noGfNames[i]) == 0) {
            gfHidden = 1;
            break;
        }
    }
    if (!gfHidden && PlayStateStage_HidesGirlfriend(song->stage, songDir))
        gfHidden = 1;

    Character_SetSongDir(songDir);  /* personagens do mod da musica */

    if (!gfHidden)
        Character_PrefetchTexture(song->gfVersion, CHAR_GF);
    Character_PrefetchTexture(opponent, CHAR_DAD);
    Character_PrefetchTexture(song->player1, CHAR_BF);
}

void PlayStateAnimations_Load(const Song* song, const char* opponent) {
    PoolFree();   /* no-op depois do Unload */
    if (gfHidden) {
        /* Objeto vazio: o stage so soma posicao nele; nada e desenhado nem animado. */
        Render_DefaultAnimated(&gf.object);
        gf.f = 0;
        gf.anims[0] = gf.anims[1] = 0;
        gfLoaded = 0;
    } else {
        active[2] = PoolGet(2, song->gfVersion);
        gf = pool[active[2]].g;
        gfLoaded = 1;
    }

    active[0] = PoolGet(0, opponent);
    dad = pool[active[0]].c;
    active[1] = PoolGet(1, song->player1);
    bf = pool[active[1]].c;
    for (int s = 0; s < 3; s++) startChar[s] = active[s];
    startGfHidden = gfHidden;
    PlayStateDeath_LoadAnimations(&bf);
    PlayStateHealth_SetCharacterColors(&dad, &bf);
    SaveBaseIdles();
}

/* Volume base do hitsound; o volume global (+/-) multiplica por cima. */
/* BnW bg: silhueta (shader carregado so quando o evento liga). */
static const char kFsSilhouette[] =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "in vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "out vec4 finalColor;\n"
    "void main() { finalColor = vec4(fragColor.rgb, texture(texture0, fragTexCoord).a * fragColor.a); }\n";
static Shader silShader;
static char silShaderOk;
static char silOn;
static Color silColor;

#define HIT_SOUND_BASE_VOLUME 0.5f
/* Intervalo minimo entre dois hitsounds: notas em rajada nao empilham a mesma amostra. */
#define HIT_SOUND_COOLDOWN 0.10

void PlayStateAnimations_LoadSounds(void) {
    static const char* const missFiles[3] = {
        "assets/sounds/missnote1.ogg", "assets/sounds/missnote2.ogg", "assets/sounds/missnote3.ogg"
    };

    for (int i = 0; i < 3; i++) {
        missSFX[i] = LoadSound(missFiles[i]);
        SetSoundVolume(missSFX[i], 0.4f);
    }

    hitSFX = LoadSound("assets/sounds/hitosu!mania.ogg");
    SetSoundVolume(hitSFX, HIT_SOUND_BASE_VOLUME * RayGame_MusicVolumeLevel());
}

void PlayStateAnimations_SetHitVolume(float volume) {
    SetSoundVolume(hitSFX, HIT_SOUND_BASE_VOLUME * volume);
}

static void PlayHitSound(void) {
    static double lastHitSound = -1.0;

    const double now = GetTime();
    if (lastHitSound >= 0.0 && now - lastHitSound < HIT_SOUND_COOLDOWN)
        return;

    lastHitSound = now;
    PlaySound(hitSFX);
}

/* Hitsound do botplay: some quando ha spam (mais de HIT_SOUND_SPAM_MAX notas seguidas). */
#define HIT_SOUND_SPAM_MAX 4

static void PlayBotHitSound(void) {
    static double lastBotHit = -1.0;
    static int streak = 0;

    const double now = GetTime();
    if (lastBotHit >= 0.0 && now - lastBotHit < HIT_SOUND_COOLDOWN)
        streak++;
    else
        streak = 1;
    lastBotHit = now;

    if (streak > HIT_SOUND_SPAM_MAX)
        return;
    PlayHitSound();
}

static void ResetSingTriggers(void);

void PlayStateAnimations_Restart(void) {
    ResetSingTriggers();
    AnimatedObject_SetAnimation(&dad.object, dad.animations.idle);
    AnimatedObject_SetAnimation(&bf.object, bf.animations.idle);
    if (gfLoaded)
        AnimatedObject_SetAnimation(&gf.object, gf.anims[gf.f]);

    bf.object.color.a = 255;
}

void PlayStateAnimations_HideGirlfriend(void) {
    gfHidden = 1;
    startGfHidden = 1;   /* so chamado no load (stage sem GF) */
}

void PlayStateAnimations_Unload(void) {
    PoolFree();          /* dad/bf/gf sao copias do pool: libera cada personagem uma vez */
    gfLoaded = 0;
    if (silShaderOk) UnloadShader(silShader);
    silShaderOk = 0;
    silOn = 0;
}

/* ------------------------------------------------------------------ */
/* Evento Change Character                                             */
/* ------------------------------------------------------------------ */

static int IsNoGfName(const char* name) {
    for (size_t i = 0; i < sizeof(noGfNames) / sizeof(noGfNames[0]); i++)
        if (strcmp(name, noGfNames[i]) == 0) return 1;
    return 0;
}

/* Devolve ao pool o estado do lado antes de trocar (stage pode ter mexido nele), sem o idle de evento. */
static void PoolStore(int side) {
    const int a = active[side];
    if (a < 0) return;
    if (side == 2) {
        pool[a].g = gf;
        pool[a].g.anims[0] = baseGfAnims[0];
        pool[a].g.anims[1] = baseGfAnims[1];
    } else {
        pool[a].c = side == 0 ? dad : bf;
        pool[a].c.animations.idle = baseIdle[side];
    }
}

/* Troca oponente/BF pela entrada idx do pool. Mantem a posicao do slot e o alpha (Psych). */
static void SwapSideTo(int side, int idx) {
    if (idx == active[side]) return;   /* ja e ele (Psych tambem ignora) */
    Character* c = side == 0 ? &dad : &bf;
    const Vector2 pos = c->object.position;
    const unsigned char alpha = c->object.color.a;
    PoolStore(side);
    *c = pool[idx].c;
    active[side] = idx;
    c->object.position = pos;
    c->object.color.a = alpha;
    c->idleTimer = 0.0f;
    c->idled = false;
    AnimatedObject_SetAnimation(&c->object, c->animations.idle);
    baseIdle[side] = c->animations.idle;   /* personagem novo: sem sufixo nem animacao especial */
    special[side].on = 0;
    ResetSingTriggers();
    if (side == 1) PlayStateDeath_LoadAnimations(&bf);
    PlayStateHealth_SetCharacterColors(&dad, &bf);
}

/* "empty"/"none": GF some da cena (fica no pool). */
static void HideGfSlot(void) {
    PoolStore(2);
    const Vector2 pos = gf.object.position;
    Render_DefaultAnimated(&gf.object);
    gf.object.position = pos;
    gf.f = 0;
    gf.anims[0] = gf.anims[1] = 0;
    active[2] = -1;
    gfLoaded = 0;
    gfHidden = 1;
}

static void SwapGfTo(int idx) {
    gfHidden = 0;
    if (idx == active[2]) return;
    const Vector2 pos = gf.object.position;
    const unsigned char alpha = gf.object.color.a;
    PoolStore(2);
    gf = pool[idx].g;
    active[2] = idx;
    gf.object.position = pos;
    gf.object.color.a = alpha;
    gfLoaded = 1;
    AnimatedObject_SetAnimation(&gf.object, gf.anims[gf.f]);
    baseGfAnims[0] = gf.anims[0];
    baseGfAnims[1] = gf.anims[1];
    special[2].on = 0;
}

/* Reset (restart/seek): volta aos personagens do inicio da musica. */
static void RestoreStartCharacters(void) {
    if (startChar[0] < 0) return;   /* nada carregado */
    SwapSideTo(0, startChar[0]);
    SwapSideTo(1, startChar[1]);
    if (startChar[2] < 0) {
        if (active[2] >= 0) HideGfSlot();
    } else {
        SwapGfTo(startChar[2]);
    }
    gfHidden = startGfHidden;
}

void PlayStateAnimations_ChangeCharacter(int target, const char* name) {
    if (name == NULL) name = "";
    if (target == 0 || target == 1) SwapSideTo(target, PoolGet(target, name));
    else if (target == 2 && IsNoGfName(name)) HideGfSlot();
    else if (target == 2) SwapGfTo(PoolGet(2, name));
}

void PlayStateAnimations_PrefetchCharacter(int target, const char* name) {
    if (name == NULL || target < 0 || target > 2 || (target == 2 && IsNoGfName(name))) return;
    Character_PrefetchTexture(name, target == 2 ? CHAR_GF : target == 0 ? CHAR_DAD : CHAR_BF);
}

void PlayStateAnimations_PreloadCharacter(int target, const char* name) {
    if (name == NULL || target < 0 || target > 2 || (target == 2 && IsNoGfName(name))) return;
    (void)PoolGet(target, name);
}

/* ------------------------------------------------------------------ */
/* Eventos Psych: Play Animation, Hey!, Alt Idle, GF Speed, alpha      */
/* ------------------------------------------------------------------ */

/* Nomes do atlas padrao para papeis comuns (personagem sem JSON). */
static const char* const animAliases[][2] = {
    {"hey", "BF HEY!!"}, {"cheer", "GF Cheer"}, {"scared", "GF FEAR "},
};

/* Papel do JSON primeiro; senao o nome direto no atlas (XML / Codename); senao o alias padrao. */
static int FindNamed(const RayAnimatedObject* obj, const CharNamedAnim* named, int count, const char* name) {
    if (name == NULL || name[0] == 0 || obj->animationSet.animationCount <= 0) return -1;
    for (int i = 0; i < count; i++)
        if (strcmp(named[i].role, name) == 0) return named[i].index;
    int idx = AnimationSet_FindAnimation(&obj->animationSet, name);
    for (size_t i = 0; idx < 0 && i < sizeof(animAliases) / sizeof(animAliases[0]); i++)
        if (strcmp(animAliases[i][0], name) == 0) idx = AnimationSet_FindAnimation(&obj->animationSet, animAliases[i][1]);
    return idx;
}

static Character* SideChar(int target) {
    return target == 0 ? &dad : target == 1 ? &bf : NULL;
}

char PlayStateAnimations_PlaySpecial(int target, const char* anim, float holdSecs) {
    if (target < 0 || target > 2) return 0;
    const double until = holdSecs > 0.0f ? PlayStateBeat_Time() + (double)holdSecs : -1.0;
    if (target == 2) {
        if (!gfLoaded || gfHidden) return 0;
        const int idx = FindNamed(&gf.object, gf.named, gf.namedCount, anim);
        if (idx < 0) return 0;
        AnimatedObject_SetAnimation(&gf.object, idx);
        special[2] = (SpecialAnim){1, until};
        return 1;
    }
    Character* c = SideChar(target);
    const int idx = FindNamed(&c->object, c->named, c->namedCount, anim);
    if (idx < 0) return 0;
    AnimatedObject_SetAnimation(&c->object, idx);
    c->idleTimer = -1.0e9f;   /* o idle automatico (PlayStateBeat) nao interrompe */
    special[target] = (SpecialAnim){1, until};
    return 1;
}

/* Fim da animacao especial: volta a dancar. Uma vez por frame (Step). */
static void UpdateSpecial(int target) {
    SpecialAnim* s = &special[target];
    if (!s->on) return;
    RayAnimatedObject* obj = target == 2 ? &gf.object : &SideChar(target)->object;
    const char done = s->until >= 0.0 ? (PlayStateBeat_Time() >= s->until) : AnimatedObject_FinishedAnimation(obj);
    if (!done) return;
    s->on = 0;
    if (target == 2) {
        AnimatedObject_SetAnimation(&gf.object, gf.anims[gf.f]);
        return;
    }
    Character* c = SideChar(target);
    c->idleTimer = 0.0f;
    AnimatedObject_SetAnimation(&c->object, c->animations.idle);
}

void PlayStateAnimations_SetIdleSuffix(int target, const char* suffix) {
    if (suffix == NULL) suffix = "";
    char name[48];
    if (target == 2) {
        if (!gfLoaded) return;
        if (suffix[0] == 0) {
            gf.anims[0] = baseGfAnims[0];
            gf.anims[1] = baseGfAnims[1];
            return;
        }
        snprintf(name, sizeof(name), "danceLeft%s", suffix);
        int left = FindNamed(&gf.object, gf.named, gf.namedCount, name);
        snprintf(name, sizeof(name), "danceRight%s", suffix);
        int right = FindNamed(&gf.object, gf.named, gf.namedCount, name);
        if (left < 0) {
            snprintf(name, sizeof(name), "idle%s", suffix);
            left = right = FindNamed(&gf.object, gf.named, gf.namedCount, name);
        }
        if (left < 0) return;
        gf.anims[0] = left;
        gf.anims[1] = right >= 0 ? right : left;
        return;
    }
    Character* c = SideChar(target);
    if (c == NULL) return;
    if (suffix[0] == 0) {
        c->animations.idle = baseIdle[target];
        return;
    }
    snprintf(name, sizeof(name), "idle%s", suffix);
    const int idx = FindNamed(&c->object, c->named, c->namedCount, name);
    if (idx >= 0) c->animations.idle = idx;   /* o idle automatico troca na proxima volta ao idle */
}

void PlayStateAnimations_SetGfSpeed(int beats) {
    gfSpeed = beats >= 1 ? beats : 1;
}

void PlayStateAnimations_GfBeat(int beat) {
    if (!gfLoaded || special[2].on) return;
    if (gfSpeed > 1 && beat % gfSpeed != 0) return;
    gf.f = !gf.f;
    AnimatedObject_SetAnimation(&gf.object, gf.anims[gf.f]);
}

void PlayStateAnimations_SetAlpha(int target, float alpha) {
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    RayAnimatedObject* obj = target == 2 ? &gf.object : target == 0 ? &dad.object : target == 1 ? &bf.object : NULL;
    if (obj != NULL) obj->color.a = (unsigned char)(alpha * 255.0f + 0.5f);
}

void PlayStateAnimations_SetSilhouette(char on, Color color) {
    silOn = on;
    silColor = color;
    if (on && !silShaderOk) {
        silShader = LoadShaderFromMemory(NULL, kFsSilhouette);
        silShaderOk = IsShaderValid(silShader);
    }
}

void PlayStateAnimations_ResetEvents(void) {
    RestoreStartCharacters();   /* antes: baseIdle/baseGfAnims passam a ser os do inicial */
    silOn = 0;
    for (int i = 0; i < 3; i++) {
        if (special[i].on && i < 2) SideChar(i)->idleTimer = 0.0f;
        special[i].on = 0;
    }
    gfSpeed = 1;
    dad.animations.idle = baseIdle[0];
    bf.animations.idle = baseIdle[1];
    if (gfLoaded) {
        gf.anims[0] = baseGfAnims[0];
        gf.anims[1] = baseGfAnims[1];
    }
    dad.object.color.a = 255;
    bf.object.color.a = 255;
    gf.object.color.a = 255;
}
/* ------------------------------------------------------------------ */
/* Eventos                                                             */
/* ------------------------------------------------------------------ */

/* Anti-spam do canto. Fora de spam (notas mais espacadas que SING_SPAM_GAP) tudo e igual a Psych:
 * cada nota reinicia a pose. Em spam:
 *  - a mesma pose nao reinicia (ficava presa no frame 0); so recomeca quando termina;
 *  - trocar de pose espera SING_SWITCH_MIN na pose atual; a ultima pedida fica pendente
 *    e entra no Step (o personagem nao fica trocando de animacao a cada nota). */
#define SING_SPAM_GAP 0.06
#define SING_SWITCH_MIN 0.075

typedef struct {
    int anim;       /* pose aplicada por ultimo */
    int pending;    /* pose pedida durante o SING_SWITCH_MIN; -1 = nenhuma */
    double time;    /* ultimo pedido (detecta spam) */
    double since;   /* quando a pose atual comecou */
} SingTrigger;

#define SING_TRIGGER_INIT { -1, -1, -1.0, -1.0 }
static SingTrigger dadSing = SING_TRIGGER_INIT;
static SingTrigger bfSing = SING_TRIGGER_INIT;   /* hit e miss do BF dividem: os dois mexem na mesma pose */
static SingTrigger gfSing = SING_TRIGGER_INIT;

static void ResetSingTriggers(void) {
    dadSing = bfSing = gfSing = (SingTrigger)SING_TRIGGER_INIT;
}

static void ApplySing(RayAnimatedObject* obj, int anim, SingTrigger* last, double now) {
    last->anim = anim;
    last->pending = -1;
    last->since = now;
    AnimatedObject_SetAnimation(obj, anim);
}

static void TriggerSing(RayAnimatedObject* obj, int anim, SingTrigger* last) {
    const double now = GetTime();
    const char spam = last->time >= 0.0 && now - last->time < SING_SPAM_GAP;
    const char posing = last->anim >= 0 && obj->currentAnim.animationIndex == last->anim; /* ainda na pose (nao foi idle/especial) */
    last->time = now;

    if (!spam || !posing) { ApplySing(obj, anim, last, now); return; }
    if (anim == last->anim) {
        last->pending = -1;
        if (AnimatedObject_FinishedAnimation(obj)) ApplySing(obj, anim, last, now);
        return;
    }
    if (now - last->since < SING_SWITCH_MIN) { last->pending = anim; return; }
    ApplySing(obj, anim, last, now);
}

/* Aplica a pose pendente quando o tempo minimo passa (descarta se o personagem saiu da pose). */
static void FlushSing(RayAnimatedObject* obj, SingTrigger* last) {
    if (last->pending < 0) return;
    if (obj->currentAnim.animationIndex != last->anim) { last->pending = -1; return; }
    const double now = GetTime();
    if (now - last->since >= SING_SWITCH_MIN) ApplySing(obj, last->pending, last, now);
}

static const char* const singRoles[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};
#define GF_SING_SECS 0.45   /* GF segura a pose de canto e volta a dancar */
#define HEY_SECS 0.6f       /* heyTimer da Psych */

/* Animacao de canto (miss = singLEFTmiss...) com sufixo; sem a variante, cai na normal. */
static int SingAnim(const Character* c, int lane, const char* suffix, char miss) {
    const int base = miss ? c->missAnimations.notes[lane] : c->animations.notes[lane];
    if (suffix == NULL || suffix[0] == 0) return base;
    char name[48];
    snprintf(name, sizeof(name), "%s%s%s", singRoles[lane], miss ? "miss" : "", suffix);
    const int idx = FindNamed(&c->object, c->named, c->namedCount, name);
    return idx >= 0 ? idx : base;
}

/* Sufixo do canto: altAnim da secao (so o oponente, como a Psych) ou o do tipo. */
static const char* NoteSuffix(int side, const Note* note, const NoteTypeInfo* t) {
    if (side == 0 && note->altSection) return "-alt";
    return t->animSuffix;
}

/* GF Sing / gfSection: a GF canta no lugar; Hey! vira cheer. */
static void GfSingNote(const Note* note, const char* suffix, char hey) {
    if (!gfLoaded || gfHidden) return;
    char name[48];
    snprintf(name, sizeof(name), "%s%s", singRoles[note->id], suffix);
    int idx = FindNamed(&gf.object, gf.named, gf.namedCount, name);
    if (idx < 0 && suffix[0] != 0) idx = FindNamed(&gf.object, gf.named, gf.namedCount, singRoles[note->id]);
    if (idx >= 0) {
        TriggerSing(&gf.object, idx, &gfSing);
        special[2] = (SpecialAnim){1, PlayStateBeat_Time() + GF_SING_SECS};
    }
    if (hey) (void)PlayStateAnimations_PlaySpecial(2, "cheer", HEY_SECS);
}

/* characterPlayAnim do script do tipo (goodNoteHit / noteMiss). */
static void PlayTypeAnims(const NoteTypeAnim* anims) {
    for (int i = 0; i < NOTETYPE_ANIMS; i++)
        if (anims[i].target >= 0)
            (void)PlayStateAnimations_PlaySpecial(anims[i].target, anims[i].name, 0.0f);
}

/* Canto de uma nota acertada (Psych goodNoteHit / opponentNoteHit). side: 0 = oponente, 1 = BF. */
static void SingNote(int side, const Note* note) {
    const NoteTypeInfo* t = NoteTypes_Get(note->type);
    if (!t->noAnimation && note->id >= 0 && note->id < 4) {
        const char* suffix = NoteSuffix(side, note, t);
        if (t->gfNote || note->gfSection) {
            GfSingNote(note, suffix, (char)t->hey);
        } else {
            Character* c = side ? &bf : &dad;
            special[side].on = 0;   /* nota cantada interrompe Play Animation / Hey! */
            c->idleTimer = 0;
            TriggerSing(&c->object, SingAnim(c, note->id, suffix, 0), side ? &bfSing : &dadSing);
            if (t->hey) {   /* Psych: BF hey + GF cheer; oponente so hey */
                (void)PlayStateAnimations_PlaySpecial(side, "hey", HEY_SECS);
                if (side == 1) (void)PlayStateAnimations_PlaySpecial(2, "cheer", HEY_SECS);
            }
        }
    }
    PlayTypeAnims(t->hitAnims);
}

/* Sustain: segura a pose de quem esta cantando. */
static void HoldNote(int side, const Note* note) {
    const NoteTypeInfo* t = NoteTypes_Get(note->type);
    if (t->noAnimation) return;
    if (t->gfNote || note->gfSection) {
        if (special[2].on && special[2].until >= 0.0) {
            const double until = PlayStateBeat_Time() + 0.1;
            if (until > special[2].until) special[2].until = until;
        }
        return;
    }
    (side ? &bf : &dad)->idleTimer = 0;
}

void PlayStateAnimations_OpponentHit(const Note* note) {
    SingNote(0, note);
    PlayStateExtraChars_NoteHit(0, note);
}

void PlayStateAnimations_OpponentHold(const Note* note) {
    HoldNote(0, note);
    PlayStateExtraChars_NoteHold(0, note);
}

void PlayStateAnimations_BotHit(const Note* note) {
    if (gameOptions.hitSoundBotplay)
        PlayBotHitSound();
    SingNote(1, note);
    PlayStateExtraChars_NoteHit(1, note);
}

void PlayStateAnimations_BotHold(const Note* note) {
    HoldNote(1, note);
    PlayStateExtraChars_NoteHold(1, note);
}

void PlayStateAnimations_PlayerHit(const Note* note) {
    if (gameOptions.hitSound)
        PlayHitSound();
    SingNote(1, note);
    PlayStateExtraChars_NoteHit(1, note);
}

void PlayStateAnimations_PlayerHold(const Note* note) {
    HoldNote(1, note);
    PlayStateExtraChars_NoteHold(1, note);
}

void PlayStateAnimations_PlayerMiss(int lane, const Note* note) {
    static double lastMissSound = -1.0;

    /* chart com spam pode errar milhares de notas no mesmo quadro: 1 som a cada 40 ms */
    const double now = GetTime();
    if (now - lastMissSound >= 0.04) {
        lastMissSound = now;
        PlaySound(missSFX[GetRandomValue(0, 2)]);
    }
    if (lane < 0 || lane > 3) return;

    const NoteTypeInfo* t = NoteTypes_Get(note != NULL ? note->type : NOTETYPE_NORMAL);
    if (note != NULL) PlayTypeAnims(t->missAnims);
    if (t->noMissAnimation) return;
    if (note != NULL && (t->gfNote || note->gfSection)) return;   /* miss da GF: ela nao tem animacao de erro */

    special[1].on = 0;
    bf.idleTimer = 0;
    /* Hurt Note acertada: "hurt" no lugar do miss, se o BF tiver */
    if (note != NULL && t->hurtAnim && PlayStateAnimations_PlaySpecial(1, "hurt", 0.0f)) return;
    TriggerSing(&bf.object, SingAnim(&bf, lane, t->animSuffix, 1), &bfSing);
}

/* ------------------------------------------------------------------ */
/* Frame e desenho                                                     */
/* ------------------------------------------------------------------ */

void PlayStateAnimations_Step(void) {
    for (int i = 0; i < 3; i++)
        UpdateSpecial(i);
    FlushSing(&dad.object, &dadSing);
    FlushSing(&bf.object, &bfSing);
    if (!gfHidden) FlushSing(&gf.object, &gfSing);
    if (!gfHidden)
        AnimatedObject_UpdateFrame(&gf.object);
    AnimatedObject_UpdateFrame(&dad.object);
    AnimatedObject_UpdateFrame(&bf.object);
    PlayStateExtraChars_Step();
}

/* Silhueta: cor do tint no lugar da textura, alpha da textura. */
static void DrawSilhouette(RayAnimatedObject* obj) {
    const Color keep = obj->color;
    obj->color = (Color){silColor.r, silColor.g, silColor.b, keep.a};
    Render_DrawAnimatedObject(obj);
    obj->color = keep;
}

void PlayStateAnimations_Draw(void) {
    /* Personagens extras (scripts da musica) entre os slots: atras, depois da GF, do oponente e do BF. */
    if (silOn && silShaderOk) {
        BeginShaderMode(silShader);
        PlayStateExtraChars_Draw(EXTRA_SLOT_BEHIND_CHARS, &silColor);
        if (!gfHidden) DrawSilhouette(&gf.object);
        PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_GF, &silColor);
        DrawSilhouette(&dad.object);
        PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_DAD, &silColor);
        DrawSilhouette(&bf.object);
        PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_BF, &silColor);
        EndShaderMode();
        return;
    }
    PlayStateExtraChars_Draw(EXTRA_SLOT_BEHIND_CHARS, NULL);
    if (!gfHidden)
        Render_DrawAnimatedObject(&gf.object);
    PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_GF, NULL);
    Render_DrawAnimatedObject(&dad.object);
    PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_DAD, NULL);
    Render_DrawAnimatedObject(&bf.object);
    PlayStateExtraChars_Draw(EXTRA_SLOT_AFTER_BF, NULL);
}
