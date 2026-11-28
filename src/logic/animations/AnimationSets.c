/*
 * Friday Night Funkin' C Engine
 * (c) 2026 nordjkpl
 *
 * AnimationSets.c - Despacho de animsets: escolhe Sparrow XML ou binario e libera os recursos.
 */

#include "logic/animations/AnimSetParseUtil.h"
#include "logic/animations/AnimSetSparrow.h"
#include "logic/animations/AnimSetBinary.h"
#include "core/Log.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Public animation-set loader                                                */
/* ------------------------------------------------------------------------- */

RayAnimationHandler AnimationSet_LoadAnimations(const char *animset, Texture2D image)
{
    RayAnimationHandler result = {0};

    if (!animset) {
        Log_Fatal("AnimationSet_LoadAnimations: null path");
        return result;
    }

    bool loaded = AnimParse_IsLikelyXML(animset)
        ? Atlas_LoadSparrowXML(animset, image, &result)
        : Binary_LoadAnimSet(animset, image, &result);

    if (!loaded) {
        Log_FatalF("could not load animation set: %s", animset);
        return (RayAnimationHandler){0};
    }

    return result;
}

int AnimationSet_FindAnimation(const RayAnimationHandler *restrict animations,
                               const char *animationName)
{
    if (!animations || !animations->animations || !animationName)
        return -1;

    /* Nome repetido: vale a ultima (na Psych, addAnim com o mesmo nome substitui). */
    for (int i = animations->animationCount - 1; i >= 0; --i) {
        if (strcmp(animations->animations[i].name, animationName) == 0)
            return i;
    }

    return -1;
}

/* Nome igual, depois o primeiro que comeca com prefix (o atlas guarda o nome sem os digitos
 * do frame e cortado em 31 letras). Prefixo com digitos no fim ('idle0') tenta de novo sem eles. */
int AnimationSet_FindPrefix(const RayAnimationHandler *restrict animations, const char *prefix)
{
    if (!animations || !animations->animations || !prefix) return -1;
    char trimmed[64];
    snprintf(trimmed, sizeof(trimmed), "%s", prefix);
    const size_t maxName = sizeof(animations->animations[0].name) - 1;
    for (int pass = 0; pass < 2; pass++) {
        const int exact = AnimationSet_FindAnimation(animations, trimmed);
        if (exact >= 0) return exact;
        const size_t length = strlen(trimmed);
        for (int i = 0; i < animations->animationCount; i++) {
            const char *name = animations->animations[i].name;
            if (strncmp(name, trimmed, length) == 0) return i;
            if (length >= maxName && strncmp(name, trimmed, maxName) == 0) return i;
        }
        size_t end = length;
        while (end > 0 && trimmed[end - 1] >= '0' && trimmed[end - 1] <= '9') end--;
        if (end == length || end == 0) break;
        trimmed[end] = 0;
    }
    return -1;
}

void AnimationSet_FreeAll(RayAnimationHandler *restrict animations)
{
    if (!animations) return;
    AnimationSet_FreeArrays(animations);
    if (animations->texture.id)
        UnloadTexture(animations->texture);
    animations->texture = (Texture2D){0};
}

