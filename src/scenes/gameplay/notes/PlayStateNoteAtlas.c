/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateNoteAtlas.c - atlas das cores de lane (ver PlayStateNoteAtlas.h).
 *
 * Layout: 4 colunas lado a lado, cada uma com a skin inteira (w x h) recolorida na cor
 * da lane. Os frames de cada variante sao copias dos frames base com x deslocado.
 *
 * A recolorizacao segue os shaders de PlayStateNoteSpawn.c: skin colorida soma o offset de matiz,
 * saturacao e brilho da coluna (GameData_LaneShift); skin mascara (Psych 0.7+) troca os canais
 * R, G e B pela paleta da coluna. Alpha e preservado.
 */

#include "scenes/gameplay/notes/PlayStateNoteAtlas.h"
#include "logic/notes/Note.h"
#include "GameData.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ATLAS_LANES 4
#define ATLAS_MAX_SIDE 8192   /* limite conservador de textura (GL 3.3 garante 8192 em qualquer GPU) */

typedef struct {
    Frame* arena;
    RayAnimation* animations;
} LaneStorage;

static Texture2D atlasTexture;
static RayAnimationHandler laneSets[ATLAS_LANES];
static LaneStorage laneStorage[ATLAS_LANES];
static bool atlasReady;

static bool IsIdentity(Vector3 s) {
    return s.x == 0.0f && s.y == 0.0f && s.z == 0.0f;
}

static bool SameVec(Vector3 a, Vector3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

bool NoteRecolor_IsIdentity(const NoteRecolor* c) {
    return !c->palette && IsIdentity(c->shift);
}

bool NoteRecolor_Equal(const NoteRecolor* a, const NoteRecolor* b) {
    if (a->palette != b->palette) return false;
    if (!a->palette) return SameVec(a->shift, b->shift);
    return SameVec(a->rgb[0], b->rgb[0]) && SameVec(a->rgb[1], b->rgb[1]) && SameVec(a->rgb[2], b->rgb[2]);
}

static Vector3 ColorVec(Color c) {
    return (Vector3){c.r / 255.0f, c.g / 255.0f, c.b / 255.0f};
}

NoteRecolor NoteRecolor_Palette(int lane, const unsigned rgb[3], unsigned set) {
    Color pal[3];
    GameData_LanePalette(lane, pal);
    NoteRecolor c = {.palette = true};
    for (int i = 0; i < 3; i++) {
        if (rgb != NULL && (set >> i & 1u))
            pal[i] = (Color){(unsigned char)(rgb[i] >> 16), (unsigned char)(rgb[i] >> 8), (unsigned char)rgb[i], 255};
        c.rgb[i] = ColorVec(pal[i]);
    }
    return c;
}

NoteRecolor NoteRecolor_Lane(int lane) {
    switch (Note_ColorMode()) {
        case NOTE_COLOR_RGB: return NoteRecolor_Palette(lane, NULL, 0);
        case NOTE_COLOR_HSB: return (NoteRecolor){.shift = GameData_LaneShift(lane)};
        default:             return (NoteRecolor){0};
    }
}

/* HSV -> RGB (0..1), mesma formula do hsv2rgb do shader. h em 0..1. */
static void Hsv2Rgb(float h, float s, float v, float* r, float* g, float* b) {
    const float hh = (h - floorf(h)) * 6.0f;
    const int i = (int)hh % 6;
    const float f = hh - floorf(hh);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (i) {
        case 0:  *r = v; *g = t; *b = p; break;
        case 1:  *r = q; *g = v; *b = p; break;
        case 2:  *r = p; *g = v; *b = t; break;
        case 3:  *r = p; *g = q; *b = v; break;
        case 4:  *r = t; *g = p; *b = v; break;
        default: *r = v; *g = p; *b = q; break;
    }
}

static unsigned char ToByte(float x) {
    x = fminf(fmaxf(x, 0.0f), 1.0f);
    return (unsigned char)(x * 255.0f + 0.5f);
}

/* RGB (0..1) -> HSV com matiz em 0..1. */
static void Rgb2Hsv(float r, float g, float b, float* h, float* s, float* v) {
    const float max = fmaxf(r, fmaxf(g, b));
    const float d = max - fminf(r, fminf(g, b));
    *v = max;
    *s = max > 0.0f ? d / max : 0.0f;
    if (d <= 0.0f) {
        *h = 0.0f;
        return;
    }
    float hh;
    if (max == r)      hh = (g - b) / d;
    else if (max == g) hh = 2.0f + (b - r) / d;
    else               hh = 4.0f + (r - g) / d;
    hh /= 6.0f;
    *h = hh - floorf(hh);
}

static float Clamp01(float x) { return fminf(fmaxf(x, 0.0f), 1.0f); }

/* Aplica o offset HSB da coluna a `count` pixels RGBA8 (mesma conta do shader). */
static void ShiftRow(unsigned char* dst, const unsigned char* src, int count, const Vector3 shift) {
    for (int x = 0; x < count; x++, src += 4, dst += 4) {
        float h, s, v;
        Rgb2Hsv(src[0] / 255.0f, src[1] / 255.0f, src[2] / 255.0f, &h, &s, &v);
        h += shift.x;
        h -= floorf(h);
        float or_, og, ob;
        Hsv2Rgb(h, Clamp01(s + shift.y), Clamp01(v + shift.z), &or_, &og, &ob);
        dst[0] = ToByte(or_);
        dst[1] = ToByte(og);
        dst[2] = ToByte(ob);
        dst[3] = src[3];
    }
}

/* Paleta da coluna em `count` pixels RGBA8 (mesma conta do shader de paleta). Inteiro: 0..255. */
static void PaletteRow(unsigned char* dst, const unsigned char* src, int count, const NoteRecolor* c) {
    int m[3][3];   /* m[canal da textura][canal de saida] */
    for (int i = 0; i < 3; i++) {
        m[i][0] = (int)(c->rgb[i].x * 255.0f + 0.5f);
        m[i][1] = (int)(c->rgb[i].y * 255.0f + 0.5f);
        m[i][2] = (int)(c->rgb[i].z * 255.0f + 0.5f);
    }
    for (int x = 0; x < count; x++, src += 4, dst += 4) {
        for (int o = 0; o < 3; o++) {
            const int v = (src[0] * m[0][o] + src[1] * m[1][o] + src[2] * m[2][o] + 127) / 255;
            dst[o] = (unsigned char)(v > 255 ? 255 : v);
        }
        dst[3] = src[3];
    }
}

static void FreeLanes(void) {
    for (int lane = 0; lane < ATLAS_LANES; lane++) {
        free(laneStorage[lane].arena);
        free(laneStorage[lane].animations);
        laneStorage[lane] = (LaneStorage){0};
        laneSets[lane] = (RayAnimationHandler){0};
    }
}

void NoteAtlas_Free(void) {
    FreeLanes();
    if (atlasTexture.id != 0)
        UnloadTexture(atlasTexture);
    atlasTexture = (Texture2D){0};
    atlasReady = false;
}

/* Frames e animacoes da variante: copias com x deslocado pela coluna da lane. */
static bool BuildLaneSet(const RayAnimationHandler* base, int lane, int shiftX) {
    const int animCount = base->animationCount;
    size_t totalFrames = 0;
    for (int i = 0; i < animCount; i++) {
        if (base->animations[i].frameCount > 0)
            totalFrames += (size_t)base->animations[i].frameCount;
    }

    RayAnimation* anims = malloc(sizeof(RayAnimation) * (size_t)(animCount > 0 ? animCount : 1));
    Frame* arena = malloc(sizeof(Frame) * (totalFrames > 0 ? totalFrames : 1));
    if (anims == NULL || arena == NULL) {
        free(anims);
        free(arena);
        return false;
    }

    size_t offset = 0;
    for (int i = 0; i < animCount; i++) {
        const RayAnimation* src = &base->animations[i];
        anims[i] = *src;
        anims[i].frames = NULL;
        if (src->frames != NULL && src->frameCount > 0) {
            for (int f = 0; f < src->frameCount; f++) {
                Frame frame = src->frames[f];
                frame.x += shiftX;
                arena[offset + (size_t)f] = frame;
            }
            anims[i].frames = arena + offset;
            offset += (size_t)src->frameCount;
        }
    }

    laneStorage[lane].arena = arena;
    laneStorage[lane].animations = anims;
    laneSets[lane] = (RayAnimationHandler){
        .texture = atlasTexture,
        .animations = anims,
        .frameArena = NULL,
        .animationCount = animCount,
    };
    return true;
}

bool NoteAtlas_Build(const RayAnimationHandler* base, const NoteRecolor lanes[4]) {
    NoteAtlas_Free();

    if (base == NULL || base->texture.id == 0 || base->animations == NULL || base->animationCount <= 0)
        return false;

    /* Sem cor em nenhuma coluna: a skin original ja serve, nao ha atlas para gerar. */
    if (NoteRecolor_IsIdentity(&lanes[0]) && NoteRecolor_IsIdentity(&lanes[1]) &&
        NoteRecolor_IsIdentity(&lanes[2]) && NoteRecolor_IsIdentity(&lanes[3]))
        return false;

    const int w = base->texture.width;
    const int h = base->texture.height;
    if (w <= 0 || h <= 0 || w * ATLAS_LANES > ATLAS_MAX_SIDE || h > ATLAS_MAX_SIDE)
        return false;

    Image src = LoadImageFromTexture(base->texture);
    if (src.data == NULL)
        return false;
    ImageFormat(&src, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    Image atlas = GenImageColor(w * ATLAS_LANES, h, BLANK);
    if (atlas.data == NULL) {
        UnloadImage(src);
        return false;
    }
    ImageFormat(&atlas, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    const unsigned char* srcPx = (const unsigned char*)src.data;
    unsigned char* dstPx = (unsigned char*)atlas.data;
    const size_t srcRow = (size_t)w * 4;
    const size_t dstRow = (size_t)w * ATLAS_LANES * 4;

    for (int lane = 0; lane < ATLAS_LANES; lane++) {
        for (int y = 0; y < h; y++) {
            unsigned char* out = dstPx + (size_t)y * dstRow + (size_t)lane * srcRow;
            const unsigned char* in = srcPx + (size_t)y * srcRow;
            if (lanes[lane].palette)
                PaletteRow(out, in, w, &lanes[lane]);
            else if (IsIdentity(lanes[lane].shift))
                memcpy(out, in, srcRow);
            else
                ShiftRow(out, in, w, lanes[lane].shift);
        }
    }

    atlasTexture = LoadTextureFromImage(atlas);
    UnloadImage(atlas);
    UnloadImage(src);
    if (atlasTexture.id == 0)
        return false;

    SetTextureFilter(atlasTexture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(atlasTexture, TEXTURE_WRAP_CLAMP);

    for (int lane = 0; lane < ATLAS_LANES; lane++) {
        if (!BuildLaneSet(base, lane, lane * w)) {
            NoteAtlas_Free();
            return false;
        }
    }

    atlasReady = true;
    return true;
}

const RayAnimationHandler* NoteAtlas_Lane(int lane) {
    if (!atlasReady || lane < 0 || lane >= ATLAS_LANES)
        return NULL;
    return &laneSets[lane];
}
