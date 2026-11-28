/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateExtraChars.c - personagens extras dos scripts da musica (modelo do ItsCapp), sem VM Lua.
 *
 * Sprite x script: a Psych chama o sprite pela tag. Dois scripts com a mesma tag (Disregard:
 * Bambi Singing + Multi_Characters) = um sprite (o ultimo makeAnimatedLuaSprite recria), mas cada
 * script continua com seus tipos de nota, offsets e doIdle.
 */

#include "scenes/gameplay/characters/PlayStateExtraChars.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "raylib.h"
#include "core/Log.h"
#include "core/ModPath.h"
#include "logic/notes/NoteTypes.h"
#include "logic/stage/ExtraCharScript.h"


#define EXTRA_MAX 8
#define MEMBERS_MAX 256

typedef struct {
    char tag[EXTRACHAR_NAME];
    RayAnimatedObject obj;
    char animName[EXTRACHAR_ANIMS][24];   /* animacoes do script que criou o sprite */
    int animIndex[EXTRACHAR_ANIMS];       /* -> indice no atlas */
    int animCount;
    char loaded;
    char still;                           /* nenhuma animacao do script existe: primeiro frame parado */
    float startAlpha;
    int slot;                             /* EXTRA_SLOT_* */
    int creator;                          /* script que criou (Reset toca o idle dele) */
} ExtraSprite;

typedef struct {
    ExtraCharScript cfg;
    int sprite;
    char doIdle;
} ExtraCtl;

static ExtraSprite sprites[EXTRA_MAX];
static int spriteCount;
static ExtraCtl ctls[EXTRA_MAX];
static int ctlCount;
static int drawOrder[EXTRA_MAX];   /* sprites na ordem do PlayState.members */
static int drawCount;

static const char* const singNames[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};

/* ------------------------------------------------------------------ */
/* Ordem de desenho: simula o PlayState.members da Psych quando os scripts da musica rodam.
 * [stage atras][custom_events atras][gf][dad][bf][debug][stage frente]. addLuaSprite(atras)
 * entra antes do primeiro personagem; addLuaSprite(frente) no fim; setObjectOrder(tag, n) no indice n. */

enum { M_BACK = -1, M_LUABACK = -2, M_GF = -3, M_DAD = -4, M_BF = -5, M_OTHER = -6, M_FRONT = -7 };

typedef struct {
    short item[MEMBERS_MAX];
    int count;
} Members;

static void MembersPush(Members* m, short v, int times) {
    for (int i = 0; i < times && m->count < MEMBERS_MAX - EXTRA_MAX; i++) m->item[m->count++] = v;
}

static void MembersInsert(Members* m, int at, short v) {
    if (m->count >= MEMBERS_MAX) return;
    if (at < 0) at = 0;
    if (at > m->count) at = m->count;
    memmove(m->item + at + 1, m->item + at, sizeof(short) * (size_t)(m->count - at));
    m->item[at] = v;
    m->count++;
}

static void MembersRemove(Members* m, short v) {
    for (int i = 0; i < m->count; i++) {
        if (m->item[i] != v) continue;
        memmove(m->item + i, m->item + i + 1, sizeof(short) * (size_t)(m->count - i - 1));
        m->count--;
        return;
    }
}

static void MembersPlace(Members* m, short sprite, const ExtraCharScript* cfg) {
    if (!cfg->legacy) {
        MembersInsert(m, cfg->layer, sprite);
        return;
    }
    if (cfg->front) {
        MembersInsert(m, m->count, sprite);
        return;
    }
    int at = 0;   /* JS Engine: indice do grupo de personagem mais baixo */
    while (at < m->count && m->item[at] != M_GF && m->item[at] != M_DAD && m->item[at] != M_BF) at++;
    MembersInsert(m, at, sprite);
}

/* Slot de desenho de cada sprite. Entre dois sprites do stage de tras fica depois do stage (aproximado). */
static void ComputeSlots(const Members* m, int stageBack) {
    int back = 0, front = 0;
    char gf = 0, dad = 0, bf = 0;
    drawCount = 0;
    for (int i = 0; i < m->count; i++) {
        const short v = m->item[i];
        if (v == M_BACK) back++;
        else if (v == M_GF) gf = 1;
        else if (v == M_DAD) dad = 1;
        else if (v == M_BF) bf = 1;
        else if (v == M_FRONT) front++;
        if (v < 0) continue;

        ExtraSprite* sp = &sprites[v];
        if (stageBack > 0 && back == 0) sp->slot = EXTRA_SLOT_BEHIND_STAGE;
        else if (!gf) sp->slot = EXTRA_SLOT_BEHIND_CHARS;
        else if (!dad) sp->slot = EXTRA_SLOT_AFTER_GF;
        else if (!bf) sp->slot = EXTRA_SLOT_AFTER_DAD;
        else if (front == 0) sp->slot = EXTRA_SLOT_AFTER_BF;
        else sp->slot = EXTRA_SLOT_FRONT;
        drawOrder[drawCount++] = v;
    }
}

/* ------------------------------------------------------------------ */
/* Carregar                                                            */
/* ------------------------------------------------------------------ */

/* <mod>/images/characters/<nome>.<ext>, depois assets/images/characters. */
static char FindCharFile(const char* root, const char* name, const char* ext, char out[512]) {
    if (root[0] != '\0') {
        snprintf(out, 512, "%s/images/characters/%s.%s", root, name, ext);
        if (FileExists(out)) return 1;
    }
    snprintf(out, 512, "assets/images/characters/%s.%s", name, ext);
    return FileExists(out);
}

static void FreeSprite(ExtraSprite* sp) {
    if (sp->loaded) AnimationSet_FreeAll(&sp->obj.animationSet);
    sp->loaded = 0;
    sp->still = 0;
    sp->animCount = 0;
}

/* Animacao do atlas com o primeiro SubTexture do .xml (o atlas reordena os frames por nome). */
static int FirstXmlAnim(const char* xml, const RayAnimationHandler* set) {
    char* text = LoadFileText(xml);
    if (text == NULL) return -1;
    char name[EXTRACHAR_NAME] = "";
    const char* p = strstr(text, "<SubTexture");
    p = p != NULL ? strstr(p, "name=\"") : NULL;
    if (p != NULL) {
        p += 6;
        size_t n = strcspn(p, "\"");
        if (n >= sizeof(name)) n = sizeof(name) - 1;
        memcpy(name, p, n);
        name[n] = '\0';
    }
    UnloadFileText(text);
    return name[0] != '\0' ? AnimationSet_FindPrefix(set, name) : -1;
}

static int FindSprite(const char* tag) {
    for (int i = 0; i < spriteCount; i++)
        if (strcmp(sprites[i].tag, tag) == 0) return i;
    return -1;
}

/* makeAnimatedLuaSprite + addAnimationByPrefix + scaleObject + flipX + alpha. */
static void LoadSprite(ExtraSprite* sp, const ExtraCharScript* cfg, const char* root) {
    snprintf(sp->tag, sizeof(sp->tag), "%s", cfg->tag);
    sp->startAlpha = cfg->invisible ? 0.0f : 1.0f;
    char png[512], xml[512];
    if (!FindCharFile(root, cfg->image, "png", png) || !FindCharFile(root, cfg->image, "xml", xml)) {
        Log_WarnF("Personagem extra '%s': imagem nao encontrada: characters/%s", cfg->tag, cfg->image);
        return;
    }
    const Texture2D tex = Render_LoadTexture(png);
    if (tex.id == 0) return;

    RayAnimatedObject* o = &sp->obj;
    Render_DefaultAnimated(o);
    o->animationSet = AnimationSet_LoadAnimations(xml, tex);
    sp->loaded = 1;
    for (int i = 0; i < cfg->animCount; i++) {
        const ExtraCharAnim* a = &cfg->anims[i];
        const int idx = AnimationSet_FindPrefix(&o->animationSet, a->prefix);
        if (idx < 0) continue;   /* Flixel: addByPrefix sem frames nao cria a animacao */
        AnimationSet_SetAnimationData(&o->animationSet, idx, (int)lroundf(a->fps), a->loop);
        snprintf(sp->animName[sp->animCount], sizeof(sp->animName[0]), "%s", a->name);
        sp->animIndex[sp->animCount++] = idx;
    }
    if (sp->animCount == 0) {
        /* Flixel: sem animacao o sprite fica parado no primeiro frame do .xml */
        const int first = FirstXmlAnim(xml, &o->animationSet);
        if (first < 0) {
            FreeSprite(sp);
            return;
        }
        Log_WarnF("Personagem extra '%s': nenhum prefixo do script em characters/%s.xml (parado, como na Psych)",
                  cfg->tag, cfg->image);
        sp->animName[0][0] = '\0';
        sp->animIndex[0] = first;
        sp->animCount = 1;
        sp->still = 1;
    }

    /* scaleObject cresce do centro do frame e o offset do script substitui o do updateHitbox */
    AnimatedObject_SetAnimation(o, sp->animIndex[0]);
    const Vector2 base = AnimatedObject_Sizes(o);
    o->scaleX = cfg->flipX ? -cfg->scaleX : cfg->scaleX;
    o->scaleY = cfg->scaleY;
    o->position = (Vector2){cfg->x + base.x * (1.0f - cfg->scaleX) * 0.5f,
                            cfg->y + base.y * (1.0f - cfg->scaleY) * 0.5f};
}

static int CmpPathNoCase(const void* a, const void* b) {
    const char* x = *(const char* const*)a;
    const char* y = *(const char* const*)b;
    for (;; x++, y++) {
        const int cx = (*x >= 'A' && *x <= 'Z') ? *x + 32 : *x;
        const int cy = (*y >= 'A' && *y <= 'Z') ? *y + 32 : *y;
        if (cx != cy || cx == 0) return cx - cy;
    }
}

void PlayStateExtraChars_Load(const char* songDir, int stageBack, int stageFront, int luaBack) {
    PlayStateExtraChars_Unload();
    if (songDir == NULL || !DirectoryExists(songDir)) return;
    FilePathList files = LoadDirectoryFilesEx(songDir, ".lua", false);
    if (files.count == 0) {
        UnloadDirectoryFiles(files);
        return;
    }
    /* Psych: FileSystem.readDirectory (ordem alfabetica no Windows) */
    qsort(files.paths, files.count, sizeof(char*), CmpPathNoCase);

    char root[256] = "";
    (void)ModPath_Root(songDir, root, sizeof(root));
    Members m = {.count = 0};
    MembersPush(&m, M_BACK, stageBack);
    MembersPush(&m, M_LUABACK, luaBack);
    MembersPush(&m, M_GF, 1);
    MembersPush(&m, M_DAD, 1);
    MembersPush(&m, M_BF, 1);
    MembersPush(&m, M_OTHER, 1);
    MembersPush(&m, M_FRONT, stageFront);

    for (unsigned f = 0; f < files.count && ctlCount < EXTRA_MAX; f++) {
        char* text = LoadFileText(files.paths[f]);
        if (text == NULL) continue;
        ExtraCtl* c = &ctls[ctlCount];
        const char ok = ExtraCharScript_Parse(text, &c->cfg);
        UnloadFileText(text);
        if (!ok) continue;

        int s = FindSprite(c->cfg.tag);
        if (s >= 0) {   /* mesma tag: o sprite novo substitui o antigo (resetSpriteTag) */
            FreeSprite(&sprites[s]);
            MembersRemove(&m, (short)s);
        } else {
            s = spriteCount++;
        }
        LoadSprite(&sprites[s], &c->cfg, root);
        sprites[s].creator = ctlCount;
        MembersPlace(&m, (short)s, &c->cfg);
        c->sprite = s;
        ctlCount++;
    }
    UnloadDirectoryFiles(files);
    ComputeSlots(&m, stageBack);
    PlayStateExtraChars_Reset();
}

void PlayStateExtraChars_Unload(void) {
    for (int i = 0; i < spriteCount; i++) FreeSprite(&sprites[i]);
    spriteCount = 0;
    ctlCount = 0;
    drawCount = 0;
}

/* ------------------------------------------------------------------ */
/* Animacao                                                            */
/* ------------------------------------------------------------------ */

/* objectPlayAnimation + setProperty(tag .. '.offset'). Sem a animacao nada muda (Flixel). */
static void Play(const ExtraCtl* c, const char* name, char forced) {
    ExtraSprite* sp = &sprites[c->sprite];
    if (!sp->loaded) return;
    int idx = -1;
    for (int i = 0; i < sp->animCount && idx < 0; i++)
        if (strcmp(sp->animName[i], name) == 0) idx = sp->animIndex[i];
    if (idx < 0) return;

    RayAnimatedObject* o = &sp->obj;
    const int role = ExtraCharScript_OffsetRole(name);
    if (role >= 0)
        AnimationSet_SetAnimationOffset(&o->animationSet, idx,
                                        (Vector2){c->cfg.offsets[role][0], c->cfg.offsets[role][1]});
    /* Flixel play(force = false): a mesma animacao rodando (ou em loop) nao reinicia */
    if (!forced && o->currentAnim.isValid && o->currentAnim.animationIndex == idx &&
        (o->animationSet.animations[idx].looped || !AnimatedObject_FinishedAnimation(o)))
        return;
    AnimatedObject_SetAnimation(o, idx);
}

static void IdleDance(const ExtraCtl* c, int beat) {
    if (c->cfg.legacy || c->cfg.useIdle) {
        if (beat % 2 == 0) Play(c, "idle", 0);
    } else {
        Play(c, beat % 2 == 0 ? "danceLeft" : "danceRight", 0);
    }
}

void PlayStateExtraChars_Reset(void) {
    for (int i = 0; i < spriteCount; i++) {
        ExtraSprite* sp = &sprites[i];
        sp->obj.color.a = (unsigned char)(sp->startAlpha * 255.0f);
        if (sp->loaded) {
            AnimatedObject_SetAnimation(&sp->obj, sp->animIndex[0]);
            Play(&ctls[sp->creator], "idle", 1);
        }
    }
    for (int i = 0; i < ctlCount; i++) ctls[i].doIdle = 1;
}

static char TypeIn(const char* type, const char list[2][48]) {
    return (list[0][0] != '\0' && strcmp(type, list[0]) == 0) || (list[1][0] != '\0' && strcmp(type, list[1]) == 0);
}

/* 0 = nao canta, 1 = canto normal, 2 = alt. Antigo: pelo tipo nos dois lados. Novo: so no lado dele. */
static int SingKind(const ExtraCtl* c, int side, const char* type) {
    if (c->cfg.legacy) return TypeIn(type, c->cfg.noteTypes);
    if ((side == 1) != (c->cfg.playable != 0)) return 0;
    if (TypeIn(type, c->cfg.noteTypes)) return 1;
    if (TypeIn(type, c->cfg.altTypes)) return 2;
    return c->cfg.teamplay ? 1 : 0;
}

void PlayStateExtraChars_NoteHit(int side, const Note* note) {
    if (ctlCount == 0 || note->id < 0 || note->id > 3) return;
    const char* type = NoteTypes_Name(note->type);
    for (int i = 0; i < ctlCount; i++) {
        ExtraCtl* c = &ctls[i];
        const int kind = SingKind(c, side, type);
        if (kind == 0) continue;
        char name[24];
        snprintf(name, sizeof(name), "%s%s", singNames[note->id], kind == 2 ? "-alt" : "");
        c->doIdle = 0;
        Play(c, name, !c->cfg.legacy);
    }
}

void PlayStateExtraChars_NoteHold(int side, const Note* note) {
    if (ctlCount == 0) return;
    const char* type = NoteTypes_Name(note->type);
    for (int i = 0; i < ctlCount; i++)
        if (SingKind(&ctls[i], side, type) != 0) ctls[i].doIdle = 0;
}

void PlayStateExtraChars_Beat(int beat) {
    for (int i = 0; i < ctlCount; i++) {
        ExtraCtl* c = &ctls[i];
        if (c->doIdle) IdleDance(c, beat);
        c->doIdle = 1;
    }
}

void PlayStateExtraChars_Countdown(int counter) {
    for (int i = 0; i < ctlCount; i++) {
        const ExtraCtl* c = &ctls[i];
        if (!c->cfg.legacy || c->doIdle) IdleDance(c, counter);
    }
}

void PlayStateExtraChars_SetAlpha(const char* tag, float alpha) {
    const int s = FindSprite(tag);
    if (s < 0) return;
    alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
    sprites[s].obj.color.a = (unsigned char)(alpha * 255.0f);
}

char PlayStateExtraChars_Has(const char* tag) {
    return FindSprite(tag) >= 0;
}

/* ------------------------------------------------------------------ */
/* Frame e desenho                                                     */
/* ------------------------------------------------------------------ */

void PlayStateExtraChars_Step(void) {
    for (int i = 0; i < spriteCount; i++)
        if (sprites[i].loaded && !sprites[i].still) AnimatedObject_UpdateFrame(&sprites[i].obj);
}

void PlayStateExtraChars_Draw(int slot, const Color* silhouette) {
    for (int i = 0; i < drawCount; i++) {
        ExtraSprite* sp = &sprites[drawOrder[i]];
        if (sp->slot != slot || !sp->loaded) continue;
        if (silhouette == NULL) {
            Render_DrawAnimatedObject(&sp->obj);
            continue;
        }
        const Color keep = sp->obj.color;
        sp->obj.color = (Color){silhouette->r, silhouette->g, silhouette->b, keep.a};
        Render_DrawAnimatedObject(&sp->obj);
        sp->obj.color = keep;
    }
}
