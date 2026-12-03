/*
 * Friday Night Funkin' C Engine
 * (c) 2026 nordjkpl
 *
 * CharacterAnims.c - Ligacao entre defs de personagem e RayAnimationHandler (papeis, builtins, slots).
 */

#include "characters/Character.h"
#include "characters/CharacterInternal.h"
#include "logic/animations/CharacterAnims.h"
#include "characters/CharacterJson.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Animacoes                                                                 */
/* ------------------------------------------------------------------------- */

int Char_FindAnimationAny(const RayAnimationHandler *set,
                                 const char *const *names, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        int index = AnimationSet_FindAnimation(set, names[i]);
        if (index >= 0)
            return index;
    }
    return -1;
}


/* Ajusta fps/loop/offset de uma animacao pelo nome. -1 se nao existe. */
static int Char_ConfigureAnimation(RayAnimationHandler *set, const char *name,
                                   float fps, bool looped,
                                   float offsetX, float offsetY)
{
    int index = name ? AnimationSet_FindAnimation(set, name) : -1;
    if (index < 0)
        return -1;

    RayAnimation *animation = &set->animations[index];
    if (fps <= 0.0f)
        fps = 24.0f;

    animation->fps = fps;
    animation->frameTime = 1.0f / fps;
    animation->looped = looped;
    animation->animationOffset = (Vector2){ offsetX, offsetY };
    return index;
}

/* Nome da animacao do def no set: o "name" do JSON; o import grava pelo papel quando varias
   animacoes dividem o mesmo "name" com indices diferentes (atlas do Animate). */
static const char *Char_DefAnimName(const RayAnimationHandler *set, const CharAnimDef *def)
{
    return AnimationSet_FindAnimation(set, def->sprite) >= 0 ? def->sprite : def->role;
}

void Char_InitAnimationSlots(Character *character)
{
    character->namedCount = 0;
    character->animations.idle = -1;
    for (int i = 0; i < 4; ++i) {
        character->animations.notes[i] = -1;
        character->missAnimations.notes[i] = -1;
    }
}

/* Camera padrao quando o personagem nao define uma. */
Vector2 Char_DefaultCamera(CharRole role)
{
    return role == CHAR_DAD ? (Vector2){ 400.0f, 300.0f }
                            : (Vector2){ 50.0f, 50.0f };
}

/* Nomes comuns de animacao (Codename / Psych) para cada pose. */
void Char_ApplyXMLAnimationSlots(Character *character,
                                        const RayAnimationHandler *set)
{
    static const char *const idleNames[] = { "idle", "dance", "danceIdle" };
    static const char *const singNames[4][3] = {
        { "singLEFT", "singLeft", "left" },
        { "singDOWN", "singDown", "down" },
        { "singUP", "singUp", "up" },
        { "singRIGHT", "singRight", "right" }
    };
    static const char *const missNames[4][4] = {
        { "singLEFTmiss", "singLeftMiss", "missLEFT", "singLEFT_miss" },
        { "singDOWNmiss", "singDownMiss", "missDOWN", "singDOWN_miss" },
        { "singUPmiss", "singUpMiss", "missUP", "singUP_miss" },
        { "singRIGHTmiss", "singRightMiss", "missRIGHT", "singRIGHT_miss" }
    };

    character->animations.idle = CHAR_FIND_ANY(set, idleNames);
    for (int i = 0; i < 4; ++i) {
        character->animations.notes[i] = CHAR_FIND_ANY(set, singNames[i]);
        character->missAnimations.notes[i] = CHAR_FIND_ANY(set, missNames[i]);
    }

    if (character->animations.idle < 0 && set->animationCount > 0)
        character->animations.idle = 0;
}

/* Liga o papel (ex.: "idle") a animacao do atlas; -1 se o JSON nao define. */
int Char_BindRole(RayAnimationHandler *set, const CharJson *json, const char *role)
{
    for (int i = 0; i < json->defCount; ++i) {
        const CharAnimDef *def = &json->defs[i];
        if (!strcmp(def->role, role)) {
            return Char_ConfigureAnimation(set, Char_DefAnimName(set, def), (float)def->fps,
                                           def->looped, def->offsetX, def->offsetY);
        }
    }
    return -1;
}

/* Guarda papel -> indice de todos os papeis do JSON. Sprite ainda nao configurado (hey, cheer...)
   ganha fps/loop/offset do JSON; os ja ligados (bound: idle, sing) ficam como estao. */
int Char_BindNamedRoles(RayAnimationHandler *set, const CharJson *json, CharNamedAnim *out, int max,
                        const int *bound, int boundCount)
{
    int n = 0;
    for (int i = 0; i < json->defCount && n < max; ++i) {
        const CharAnimDef *def = &json->defs[i];
        const char *animName = Char_DefAnimName(set, def);
        const int index = AnimationSet_FindAnimation(set, animName);
        if (index < 0)
            continue;
        char known = 0;
        for (int k = 0; k < boundCount && !known; ++k)
            known = (bound[k] == index);
        for (int k = 0; k < n && !known; ++k)
            known = (out[k].index == index);
        if (!known)
            (void)Char_ConfigureAnimation(set, animName, (float)def->fps, def->looped, def->offsetX, def->offsetY);
        Char_CopyString(out[n].role, sizeof(out[n].role), def->role);
        out[n].index = index;
        ++n;
    }
    return n;
}

bool Char_LoadLegacyCustom(const CharCtx *ctx, Character *character,
                                  const char *name, CharRole role)
{
    char setPath[CHAR_PATH_MAX];
    char jsonPath[CHAR_PATH_MAX];
    char pngPath[CHAR_PATH_MAX];

    CharJson json;
    Char_JsonInit(&json);
    if (Char_Find(ctx, jsonPath, "characters/%s.json", name))
        Char_ReadJson(jsonPath, &json);

    const bool animate = Char_IsAnimateImage(ctx, json.imageBase);
    const char *textureName = (json.imageBase[0] && !animate) ? json.imageBase : name;
    if (!Char_FindPair(ctx, setPath, pngPath, name, textureName) &&
        (!strcmp(textureName, name) || !Char_FindPair(ctx, setPath, pngPath, name, name))) {
        return false;
    }

    Texture2D texture = Render_LoadTexture(pngPath);
    if (!texture.id)
        return false;

    RayAnimationHandler set = AnimationSet_LoadAnimations(setPath, texture);
    if (json.defCount == 0)
        Char_AddDefaultDefs(&json);

    static const char *const singRoles[4] = { "singLEFT", "singDOWN", "singUP", "singRIGHT" };

    Char_InitAnimationSlots(character);
    character->animations.idle = Char_BindRole(&set, &json, "idle");
    for (int i = 0; i < 4; ++i) {
        character->animations.notes[i] = Char_BindRole(&set, &json, singRoles[i]);
        character->missAnimations.notes[i] = character->animations.notes[i];
    }
    const int bound[5] = { character->animations.idle, character->animations.notes[0], character->animations.notes[1],
                           character->animations.notes[2], character->animations.notes[3] };
    character->namedCount = Char_BindNamedRoles(&set, &json, character->named, CHAR_NAMED_MAX, bound, 5);
    if (character->animations.idle < 0 && set.animationCount > 0)
        character->animations.idle = 0;

    character->object.animationSet = set;
    /* Psych: o jogador inverte o flip_x do JSON (bf.json traz flip_x true e aparece sem espelhar). */
    const bool mirrored = (role == CHAR_BF) ? !json.flipX : json.flipX;
    character->object.scaleX = mirrored ? -json.scale : json.scale;
    character->object.scaleY = json.scale;
    character->object.color = WHITE;
    if (animate) {
        /* Psych: personagem Animate nao tem hitbox (width/height 0: ponto medio = x,y e a escala
           parte de x,y). Caixa quase zero em vez de 0, que significa "desconhecida". */
        character->psychBox = (Vector2){ 1e-4f, 1e-4f };
        character->psychShift = (Vector2){ 0.0f, 0.0f };
    } else {
        Char_PsychBox(pngPath, json.scale, &character->psychBox, &character->psychShift);
    }
    character->object.position = (Vector2){ json.position.x + character->psychShift.x,
                                            json.position.y + character->psychShift.y };
    character->singDuration = json.singDuration;
    character->hasHealthColor = json.hasHealthColor;
    character->healthColor = json.healthColor;
    character->hitFx = json.hitFx;
    /* camera_position cru: PlayStateStage soma o ponto medio e as constantes da Psych. */
    character->cameraOffset = json.camera;
    character->psychCamera = true;

    AnimatedObject_SetAnimation(&character->object, character->animations.idle);
    Char_LoadIcon(ctx, character, name, json.healthIcon, role);
    return true;
}

const BuiltinDef BUILTIN_BF = {
    "bf",
    { "BF idle dance", -5.0f, 0.0f },
    { { "BF NOTE LEFT", 5.0f, -6.0f },   { "BF NOTE DOWN", -20.0f, -51.0f },
      { "BF NOTE UP", -46.0f, 27.0f },   { "BF NOTE RIGHT", -48.0f, -7.0f } },
    { { "BF NOTE LEFT MISS", 7.0f, 19.0f },  { "BF NOTE DOWN MISS", -15.0f, -19.0f },
      { "BF NOTE UP MISS", -46.0f, 27.0f },  { "BF NOTE RIGHT MISS", -48.0f, 19.0f } }
};

const BuiltinDef BUILTIN_DAD = {
    "dad",
    { "Dad idle dance", 0.0f, 0.0f },
    { { "Dad Sing Note LEFT", -9.0f, 10.0f }, { "Dad Sing Note DOWN", 0.0f, -30.0f },
      { "Dad Sing Note UP", -6.0f, 50.0f },   { "Dad Sing Note RIGHT", 0.0f, 27.0f } },
    { { NULL, 0.0f, 0.0f }, { NULL, 0.0f, 0.0f }, { NULL, 0.0f, 0.0f }, { NULL, 0.0f, 0.0f } }
};

static int Char_BindBuiltin(RayAnimationHandler *set, BuiltinAnim anim)
{
    return Char_ConfigureAnimation(set, anim.anim, 24.0f, false, anim.offsetX, anim.offsetY);
}

bool Char_LoadBuiltin(const CharCtx *ctx, Character *character, CharRole role)
{
    const BuiltinDef *def = (role == CHAR_DAD) ? &BUILTIN_DAD : &BUILTIN_BF;
    char setPath[CHAR_PATH_MAX];
    char pngPath[CHAR_PATH_MAX];

    if (!Char_FindPair(ctx, setPath, pngPath, def->name, def->name))
        return false;

    Texture2D texture = Render_LoadTexture(pngPath);
    if (!texture.id)
        return false;

    RayAnimationHandler set = AnimationSet_LoadAnimations(setPath, texture);

    Char_InitAnimationSlots(character);
    character->animations.idle = Char_BindBuiltin(&set, def->idle);
    for (int i = 0; i < 4; ++i) {
        character->animations.notes[i] = Char_BindBuiltin(&set, def->sing[i]);
        character->missAnimations.notes[i] = Char_BindBuiltin(&set, def->miss[i]);
    }
    if (character->animations.idle < 0 && set.animationCount > 0)
        character->animations.idle = 0;

    character->cameraOffset = Char_DefaultCamera(role);
    character->object.animationSet = set;
    character->object.scaleX = 1.0f;
    character->object.scaleY = 1.0f;
    character->object.color = WHITE;

    AnimatedObject_SetAnimation(&character->object, character->animations.idle);
    Char_LoadIcon(ctx, character, def->name, NULL, role);
    return true;
}

