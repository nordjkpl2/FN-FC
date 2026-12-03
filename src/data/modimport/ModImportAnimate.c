/*
 * Friday Night Funkin' C Engine
 * (c) 2026 nordjkpl
 *
 * ModImportAnimate.c - Personagem em atlas do Adobe Animate (Animation.json + spritemap*.json/png,
 * formato do flxanimate). Cada frame das animacoes do JSON do personagem e desenhado na CPU
 * (cada simbolo com sua matriz e cor) e vira um png + .animset comuns: em jogo nada muda.
 *
 * Celulas simetricas em volta de um eixo unico do personagem: o espelhamento do engine (no lugar,
 * dentro do frame) fica estavel entre frames. Frames com a mesma lista de desenho sao reaproveitados.
 */

#include "std.h"
#include "data/modimport/ModImportAnimate.h"
#include "data/modimport/ModImportPath.h"
#include "rendering/cpu/PngDecode.h"
#include "yyjson.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>

#define AN_MAX_SHEETS  8
#define AN_MAX_DEPTH   16
#define AN_MAX_LAYERS  128
#define AN_MAX_CELL    4096        /* lado maximo de um frame assado */
#define AN_MAX_ATLAS   16384       /* lado maximo da textura final */
#define AN_MAX_ITEMS   (1 << 20)   /* sprites desenhados somando todos os frames unicos */
#define AN_GAP         2           /* borda transparente entre celulas (filtro bilinear) */
#define AN_MAX_FRAMES  (MI_MAX_CHAR_ANIMS * MI_MAX_ANIM_FRAMES)

typedef struct { float a, b, c, d, tx, ty; } AnAff;   /* x' = a*x + c*y + tx ; y' = b*x + d*y + ty */
typedef struct { float m[4], o[4]; } AnTint;          /* ColorTransform do Flash (rgba, 0..1) */

static const AnAff AN_AFF_ID = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
static const AnTint AN_TINT_ID = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };

typedef struct {
    const char *name;
    int sheet, x, y, w, h;   /* w/h sem girar */
    bool rotated;            /* guardado girado 90 graus horario: regiao h x w */
} AnSprite;

typedef struct {
    const char *name;
    yyjson_val *timeline;
    int length;
} AnSymbol;

typedef struct {
    int sprite;
    AnAff m;     /* pixel do sprite -> espaco do clip */
    AnTint t;
} AnItem;

typedef struct {
    uint64_t hash;
    int first, count;               /* itens no pool */
    float minX, minY, maxX, maxY;   /* caixa no espaco do clip; min > max = vazio */
    int x, y, w, h, fx, fy;         /* celula no atlas (fx/fy como frameX/Y do Sparrow) */
} AnFrame;

typedef struct {
    yyjson_doc *anim;
    yyjson_doc *maps[AN_MAX_SHEETS];
    Image sheets[AN_MAX_SHEETS];
    float scale[AN_MAX_SHEETS];     /* 1/resolution do spritemap */
    int sheetCount;
    AnSprite *sprites;
    int spriteCount, spriteCap;
    AnSymbol *symbols;
    int symbolCount;
    yyjson_val *mainTl;
    const char *mainName;
    int mainLength;
    AnItem *items;
    int itemCount, itemCap;
    AnFrame *frames;
    int frameCount;
    bool overflow;
} AnBaker;

typedef struct {
    yyjson_val *tl;
    int start, length;
} AnClip;

/* ------------------------------------------------------------------------- */
/* JSON (chaves curtas "optimized" ou longas, com caixa variando)            */
/* ------------------------------------------------------------------------- */

static bool An_EqualsCI(const char *a, const char *b)
{
    if (!a || !b) return false;
    for (; *a && *b; ++a, ++b)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return *a == *b;
}

static yyjson_val *An_Get(yyjson_val *obj, const char *shortKey, const char *longKey)
{
    if (!yyjson_is_obj(obj)) return NULL;
    yyjson_val *v = shortKey ? yyjson_obj_get(obj, shortKey) : NULL;
    if (v || !longKey) return v;
    if ((v = yyjson_obj_get(obj, longKey)) != NULL) return v;
    size_t i, max;
    yyjson_val *key, *val;
    yyjson_obj_foreach(obj, i, max, key, val)
        if (An_EqualsCI(yyjson_get_str(key), longKey)) return val;
    return NULL;
}

/* Numero ou texto com numero ("resolution": "0.5"). */
static double An_NumOf(yyjson_val *v, double fallback)
{
    if (yyjson_is_num(v)) return yyjson_get_num(v);
    if (yyjson_is_str(v)) return strtod(yyjson_get_str(v), NULL);
    return fallback;
}

static double An_Num(yyjson_val *obj, const char *s, const char *l, double fallback)
{
    return An_NumOf(An_Get(obj, s, l), fallback);
}

static const char *An_Str(yyjson_val *obj, const char *s, const char *l)
{
    yyjson_val *v = An_Get(obj, s, l);
    return yyjson_is_str(v) ? yyjson_get_str(v) : NULL;
}

static bool An_Is(const char *value, const char *shortName, const char *longName)
{
    return value && (!strcmp(value, shortName) || An_EqualsCI(value, longName));
}

/* ------------------------------------------------------------------------- */
/* Matriz e cor                                                              */
/* ------------------------------------------------------------------------- */

static AnAff An_Mul(AnAff p, AnAff c)   /* c primeiro, depois p */
{
    return (AnAff){ p.a * c.a + p.c * c.b, p.b * c.a + p.d * c.b,
                    p.a * c.c + p.c * c.d, p.b * c.c + p.d * c.d,
                    p.a * c.tx + p.c * c.ty + p.tx, p.b * c.tx + p.d * c.ty + p.ty };
}

static AnAff An_Matrix(yyjson_val *inst)
{
    yyjson_val *m = An_Get(inst, "M3D", "Matrix3D");
    if (yyjson_is_obj(m))
        return (AnAff){ (float)An_Num(m, NULL, "m00", 1.0), (float)An_Num(m, NULL, "m01", 0.0),
                        (float)An_Num(m, NULL, "m10", 0.0), (float)An_Num(m, NULL, "m11", 1.0),
                        (float)An_Num(m, NULL, "m30", 0.0), (float)An_Num(m, NULL, "m31", 0.0) };
    if (!yyjson_is_arr(m))
        m = An_Get(inst, "MX", "Matrix");   /* 2D: a b c d tx ty */

    float v[16];
    int n = 0;
    size_t i, max;
    yyjson_val *e;
    yyjson_arr_foreach(m, i, max, e)
        if (n < 16) v[n++] = (float)An_NumOf(e, 0.0);
    if (n >= 14) return (AnAff){ v[0], v[1], v[4], v[5], v[12], v[13] };
    if (n == 6) return (AnAff){ v[0], v[1], v[2], v[3], v[4], v[5] };
    return AN_AFF_ID;
}

static AnTint An_Color(yyjson_val *inst)
{
    AnTint t = AN_TINT_ID;
    yyjson_val *col = An_Get(inst, "C", "color");
    const char *mode = An_Str(col, "M", "mode");
    if (An_Is(mode, "CA", "Alpha")) {
        t.m[3] = (float)An_Num(col, "AM", "alphaMultiplier", 1.0);
    } else if (An_Is(mode, "T", "Tint")) {
        const float k = (float)An_Num(col, "TM", "tintMultiplier", 0.0);
        const char *hex = An_Str(col, "TC", "tintColor");
        const unsigned rgb = (hex && hex[0] == '#') ? (unsigned)strtoul(hex + 1, NULL, 16) : 0u;
        for (int i = 0; i < 3; ++i) {
            t.m[i] = 1.0f - k;
            t.o[i] = (float)((rgb >> (16 - 8 * i)) & 255u) / 255.0f * k;
        }
    } else if (An_Is(mode, "CBRT", "Brightness")) {
        const float br = (float)An_Num(col, "BRT", "brightness", 0.0);
        for (int i = 0; i < 3; ++i) {
            t.m[i] = 1.0f - fabsf(br);
            t.o[i] = br > 0.0f ? br : 0.0f;
        }
    } else if (An_Is(mode, "AD", "Advanced")) {
        static const char *const keys[8][2] = {
            { "RM", "redMultiplier" }, { "GM", "greenMultiplier" }, { "BM", "blueMultiplier" },
            { "AM", "alphaMultiplier" }, { "RO", "redOffset" }, { "GO", "greenOffset" },
            { "BO", "blueOffset" }, { "AO", "alphaOffset" } };
        for (int i = 0; i < 4; ++i) {
            t.m[i] = (float)An_Num(col, keys[i][0], keys[i][1], 1.0);
            t.o[i] = (float)An_Num(col, keys[i + 4][0], keys[i + 4][1], 0.0) / 255.0f;
        }
    }
    return t;
}

static AnTint An_TintMul(AnTint p, AnTint c)   /* c primeiro, depois p */
{
    AnTint r;
    for (int i = 0; i < 4; ++i) {
        r.m[i] = p.m[i] * c.m[i];
        r.o[i] = p.m[i] * c.o[i] + p.o[i];
    }
    return r;
}

/* ------------------------------------------------------------------------- */
/* Timeline                                                                  */
/* ------------------------------------------------------------------------- */

static int An_Length(yyjson_val *tl)
{
    int length = 1;
    size_t i, max, k, kmax;
    yyjson_val *layer, *kf;
    yyjson_arr_foreach(An_Get(tl, "L", "LAYERS"), i, max, layer) {
        yyjson_arr_foreach(An_Get(layer, "FR", "Frames"), k, kmax, kf) {
            const int end = (int)An_Num(kf, "I", "index", 0.0) + (int)An_Num(kf, "DU", "duration", 1.0);
            if (end > length) length = end;
        }
    }
    return length;
}

static yyjson_val *An_KeyFrame(yyjson_val *layer, int frame, int *start)
{
    size_t i, max;
    yyjson_val *kf;
    yyjson_arr_foreach(An_Get(layer, "FR", "Frames"), i, max, kf) {
        const int s = (int)An_Num(kf, "I", "index", 0.0);
        const int d = (int)An_Num(kf, "DU", "duration", 1.0);
        if (frame >= s && frame < s + (d > 0 ? d : 1)) {
            *start = s;
            return kf;
        }
    }
    return NULL;
}

/* Frame do simbolo filho: grafico segue a timeline do pai (loop/uma vez/frame fixo a partir de
 * firstFrame); movieclip toca sozinho desde o 0; botao fica no 0. */
static int An_SymbolFrame(yyjson_val *si, int local, int length)
{
    const char *type = An_Str(si, "ST", "symbolType");
    const char *loop = An_Str(si, "LP", "loop");
    int first = (int)An_Num(si, "FF", "firstFrame", 0.0);
    if (first < 0) first = 0;
    if (An_Is(type, "B", "button")) return 0;
    if (An_Is(type, "MC", "movieclip")) return local % length;
    if (An_Is(loop, "SF", "singleframe")) return first < length ? first : length - 1;
    const int f = first + local;
    if (An_Is(loop, "PO", "playonce")) return f < length ? f : length - 1;
    return f % length;
}

static int An_CmpSymbol(const void *a, const void *b)
{
    return strcmp(((const AnSymbol *)a)->name, ((const AnSymbol *)b)->name);
}

static int An_CmpSprite(const void *a, const void *b)
{
    return strcmp(((const AnSprite *)a)->name, ((const AnSprite *)b)->name);
}

static const AnSymbol *An_FindSymbol(const AnBaker *b, const char *name)
{
    if (!name) return NULL;
    const AnSymbol key = { .name = name };
    return bsearch(&key, b->symbols, (size_t)b->symbolCount, sizeof(key), An_CmpSymbol);
}

static const AnSprite *An_FindSprite(const AnBaker *b, const char *name)
{
    if (!name) return NULL;
    const AnSprite key = { .name = name };
    return bsearch(&key, b->sprites, (size_t)b->spriteCount, sizeof(key), An_CmpSprite);
}

static void An_Push(AnBaker *b, const AnSprite *sprite, AnAff m, AnTint t)
{
    if (!sprite) return;
    if (b->itemCount >= b->itemCap) {
        const int cap = b->itemCap ? b->itemCap * 2 : 4096;
        AnItem *grown = cap <= AN_MAX_ITEMS ? realloc(b->items, sizeof(*grown) * (size_t)cap) : NULL;
        if (!grown) {
            b->overflow = true;
            return;
        }
        b->items = grown;
        b->itemCap = cap;
    }
    const float s = b->scale[sprite->sheet];
    m.a *= s; m.b *= s; m.c *= s; m.d *= s;
    b->items[b->itemCount++] = (AnItem){ (int)(sprite - b->sprites), m, t };
}

static void An_Timeline(AnBaker *b, yyjson_val *tl, int frame, AnAff m, AnTint t, int depth)
{
    yyjson_val *layers[AN_MAX_LAYERS];
    int count = 0;
    size_t i, max;
    yyjson_val *layer;
    yyjson_arr_foreach(An_Get(tl, "L", "LAYERS"), i, max, layer)
        if (count < AN_MAX_LAYERS) layers[count++] = layer;

    while (count-- > 0 && !b->overflow) {   /* a 1a camada do JSON e a de cima */
        const char *type = An_Str(layers[count], "LT", "Layer_type");
        if (type && tolower((unsigned char)type[0]) == 'c' && tolower((unsigned char)type[1]) == 'l')
            continue;   /* mascara (Clipper): so recorta, nao aparece */

        int start = 0;
        yyjson_val *kf = An_KeyFrame(layers[count], frame, &start);
        size_t e, emax;
        yyjson_val *el;
        yyjson_arr_foreach(An_Get(kf, "E", "elements"), e, emax, el) {
            yyjson_val *asi = An_Get(el, "ASI", "ATLAS_SPRITE_instance");
            if (asi) {
                An_Push(b, An_FindSprite(b, An_Str(asi, "N", "name")), An_Mul(m, An_Matrix(asi)), t);
                continue;
            }
            yyjson_val *si = An_Get(el, "SI", "SYMBOL_Instance");
            const AnSymbol *sym = (si && depth < AN_MAX_DEPTH)
                ? An_FindSymbol(b, An_Str(si, "SN", "SYMBOL_name")) : NULL;
            if (sym)
                An_Timeline(b, sym->timeline, An_SymbolFrame(si, frame - start, sym->length),
                            An_Mul(m, An_Matrix(si)), An_TintMul(t, An_Color(si)), depth + 1);
        }
    }
}

/* Psych (addBySymbol): simbolo com o nome, depois o 1o que comeca com ele. Senao label da
 * timeline principal (V-Slice), senao a propria timeline principal pelo nome. */
static bool An_FindClip(const AnBaker *b, const char *name, AnClip *out)
{
    const AnSymbol *sym = An_FindSymbol(b, name);
    const size_t length = strlen(name);
    for (int i = 0; !sym && i < b->symbolCount; ++i)
        if (!strncmp(b->symbols[i].name, name, length)) sym = &b->symbols[i];
    if (sym) {
        *out = (AnClip){ sym->timeline, 0, sym->length };
        return true;
    }

    size_t i, max, k, kmax;
    yyjson_val *layer, *kf;
    yyjson_arr_foreach(An_Get(b->mainTl, "L", "LAYERS"), i, max, layer) {
        yyjson_arr_foreach(An_Get(layer, "FR", "Frames"), k, kmax, kf) {
            const char *label = An_Str(kf, "N", "name");
            if (label && !strcmp(label, name)) {
                const int duration = (int)An_Num(kf, "DU", "duration", 1.0);
                *out = (AnClip){ b->mainTl, (int)An_Num(kf, "I", "index", 0.0), duration > 0 ? duration : 1 };
                return true;
            }
        }
    }
    if (b->mainName && !strcmp(b->mainName, name)) {
        *out = (AnClip){ b->mainTl, 0, b->mainLength };
        return true;
    }
    return false;
}

/* ------------------------------------------------------------------------- */
/* Carregar                                                                  */
/* ------------------------------------------------------------------------- */

static void An_LoadSheet(AnBaker *b, const char *jsonPath, const char *pngPath)
{
    if (b->sheetCount >= AN_MAX_SHEETS || !FileExists(jsonPath)) return;
    yyjson_doc *doc = yyjson_read_file(jsonPath, YYJSON_READ_ALLOW_BOM, NULL, NULL);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *list = An_Get(An_Get(root, NULL, "ATLAS"), NULL, "SPRITES");
    Image img = (list && FileExists(pngPath)) ? PngDecode_Load(pngPath) : (Image){ 0 };
    const size_t n = yyjson_arr_size(list);
    if (!img.data || n == 0) {
        TraceLog(LOG_WARNING, "IMPORT: atlas Animate: spritemap invalido: %s", jsonPath);
        if (img.data) UnloadImage(img);
        yyjson_doc_free(doc);
        return;
    }
    if (img.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8)
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    const int sheet = b->sheetCount++;
    b->maps[sheet] = doc;
    b->sheets[sheet] = img;
    const double res = An_Num(An_Get(root, NULL, "meta"), NULL, "resolution", 1.0);
    b->scale[sheet] = res > 0.01 ? (float)(1.0 / res) : 1.0f;

    if (b->spriteCount + (int)n > b->spriteCap) {
        const int cap = b->spriteCount + (int)n;
        AnSprite *grown = realloc(b->sprites, sizeof(*grown) * (size_t)cap);
        if (!grown) return;
        b->sprites = grown;
        b->spriteCap = cap;
    }
    size_t i, max;
    yyjson_val *entry;
    yyjson_arr_foreach(list, i, max, entry) {
        yyjson_val *s = An_Get(entry, NULL, "SPRITE");
        if (!s) s = entry;
        yyjson_val *rot = An_Get(s, NULL, "rotated");
        const AnSprite sp = {
            An_Str(s, NULL, "name"), sheet,
            (int)An_Num(s, NULL, "x", -1.0), (int)An_Num(s, NULL, "y", -1.0),
            (int)An_Num(s, NULL, "w", 0.0), (int)An_Num(s, NULL, "h", 0.0),
            yyjson_is_bool(rot) && yyjson_get_bool(rot) };
        const int rw = sp.rotated ? sp.h : sp.w;
        const int rh = sp.rotated ? sp.w : sp.h;
        if (!sp.name || sp.w <= 0 || sp.h <= 0 || sp.x < 0 || sp.y < 0 ||
            sp.x + rw > img.width || sp.y + rh > img.height) continue;
        b->sprites[b->spriteCount++] = sp;
    }
}

static bool An_Load(AnBaker *b, const char *dir)
{
    char path[MI_PATH_MAX], png[MI_PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/Animation.json", dir) >= (int)sizeof(path)) return false;
    b->anim = yyjson_read_file(path, YYJSON_READ_ALLOW_BOM, NULL, NULL);
    yyjson_val *an = An_Get(yyjson_doc_get_root(b->anim), "AN", "ANIMATION");
    if (!an) return false;
    b->mainTl = An_Get(an, "TL", "TIMELINE");
    b->mainLength = An_Length(b->mainTl);
    b->mainName = An_Str(an, "SN", "SYMBOL_name");

    yyjson_val *list = An_Get(An_Get(yyjson_doc_get_root(b->anim), "SD", "SYMBOL_DICTIONARY"), "S", "Symbols");
    const size_t n = yyjson_arr_size(list);
    b->symbols = calloc(n ? n : 1u, sizeof(*b->symbols));
    if (!b->symbols) return false;
    size_t i, max;
    yyjson_val *sym;
    yyjson_arr_foreach(list, i, max, sym) {
        const char *name = An_Str(sym, "SN", "SYMBOL_name");
        yyjson_val *tl = An_Get(sym, "TL", "TIMELINE");
        if (name && tl) b->symbols[b->symbolCount++] = (AnSymbol){ name, tl, An_Length(tl) };
    }
    qsort(b->symbols, (size_t)b->symbolCount, sizeof(*b->symbols), An_CmpSymbol);

    /* spritemap.json ou spritemap1.json, spritemap2.json... (png com o mesmo nome) */
    for (int s = 0; s <= AN_MAX_SHEETS; ++s) {
        const int a = s == 0 ? snprintf(path, sizeof(path), "%s/spritemap.json", dir)
                             : snprintf(path, sizeof(path), "%s/spritemap%d.json", dir, s);
        const int p = s == 0 ? snprintf(png, sizeof(png), "%s/spritemap.png", dir)
                             : snprintf(png, sizeof(png), "%s/spritemap%d.png", dir, s);
        if (a > 0 && a < (int)sizeof(path) && p > 0 && p < (int)sizeof(png))
            An_LoadSheet(b, path, png);
    }
    qsort(b->sprites, (size_t)b->spriteCount, sizeof(*b->sprites), An_CmpSprite);
    return b->spriteCount > 0;
}

/* ------------------------------------------------------------------------- */
/* Frames unicos e desenho                                                   */
/* ------------------------------------------------------------------------- */

/* Lista em items[first..itemCount): igual a um frame ja visto = reaproveita (pausas do Animate). */
static int An_AddFrame(AnBaker *b, int first)
{
    const int count = b->itemCount - first;
    const AnItem *items = b->items + first;
    const size_t bytes = (size_t)count * sizeof(AnItem);
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < bytes; ++i)
        h = (h ^ ((const unsigned char *)items)[i]) * 1099511628211ull;

    for (int f = 0; f < b->frameCount; ++f) {
        const AnFrame *o = &b->frames[f];
        if (o->hash == h && o->count == count && !memcmp(b->items + o->first, items, bytes)) {
            b->itemCount = first;
            return f;
        }
    }
    if (b->frameCount >= AN_MAX_FRAMES) return -1;

    AnFrame *fr = &b->frames[b->frameCount];
    *fr = (AnFrame){ .hash = h, .first = first, .count = count,
                     .minX = INFINITY, .minY = INFINITY, .maxX = -INFINITY, .maxY = -INFINITY };
    for (int i = 0; i < count; ++i) {
        const AnSprite *s = &b->sprites[items[i].sprite];
        const AnAff m = items[i].m;
        for (int c = 0; c < 4; ++c) {
            const float u = (c & 1) ? (float)s->w : 0.0f;
            const float v = (c & 2) ? (float)s->h : 0.0f;
            const float x = m.a * u + m.c * v + m.tx;
            const float y = m.b * u + m.d * v + m.ty;
            fr->minX = fminf(fr->minX, x); fr->maxX = fmaxf(fr->maxX, x);
            fr->minY = fminf(fr->minY, y); fr->maxY = fmaxf(fr->maxY, y);
        }
    }
    return b->frameCount++;
}

static inline void An_Tap(const unsigned char *data, int stride, const AnSprite *s,
                          int tx, int ty, float w, float c[4])
{
    if (w <= 0.0f || tx < 0 || ty < 0 || tx >= s->w || ty >= s->h) return;
    const int px = s->rotated ? s->x + (s->h - 1 - ty) : s->x + tx;
    const int py = s->rotated ? s->y + tx : s->y + ty;
    const unsigned char *p = data + ((size_t)py * (size_t)stride + (size_t)px) * 4u;
    const float a = (float)p[3] * (w / 255.0f);
    const float k = a / 255.0f;
    c[0] += (float)p[0] * k;
    c[1] += (float)p[1] * k;
    c[2] += (float)p[2] * k;
    c[3] += a;
}

/* Canvas em rgba pre-multiplicado (float); pixel (0,0) do canvas = ponto (ox, oy) do clip. */
static void An_DrawItem(const AnBaker *b, const AnItem *it, float *canvas, int cw, int ch, int ox, int oy)
{
    const AnSprite *s = &b->sprites[it->sprite];
    const Image *img = &b->sheets[s->sheet];
    const AnAff m = it->m;
    const float det = m.a * m.d - m.b * m.c;
    if (fabsf(det) < 1e-8f) return;
    const float iux = m.d / det, iuy = -m.c / det, ivx = -m.b / det, ivy = m.a / det;

    float minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
    for (int c = 0; c < 4; ++c) {
        const float u = (c & 1) ? (float)s->w : 0.0f;
        const float v = (c & 2) ? (float)s->h : 0.0f;
        const float x = m.a * u + m.c * v + m.tx - (float)ox;
        const float y = m.b * u + m.d * v + m.ty - (float)oy;
        minX = fminf(minX, x); maxX = fmaxf(maxX, x);
        minY = fminf(minY, y); maxY = fmaxf(maxY, y);
    }
    const int x0 = (int)fmaxf(floorf(minX) - 1.0f, 0.0f), x1 = (int)fminf(ceilf(maxX) + 1.0f, (float)cw);
    const int y0 = (int)fmaxf(floorf(minY) - 1.0f, 0.0f), y1 = (int)fminf(ceilf(maxY) + 1.0f, (float)ch);

    const AnTint t = it->t;
    const bool tinted = memcmp(&t, &AN_TINT_ID, sizeof(t)) != 0;
    const unsigned char *data = img->data;

    for (int y = y0; y < y1; ++y) {
        const float wy = (float)(oy + y) + 0.5f - m.ty;
        const float wx = (float)(ox + x0) + 0.5f - m.tx;
        float u = iux * wx + iuy * wy;
        float v = ivx * wx + ivy * wy;
        float *dst = canvas + ((size_t)y * (size_t)cw + (size_t)x0) * 4u;
        for (int x = x0; x < x1; ++x, u += iux, v += ivx, dst += 4) {
            const float su = u - 0.5f, sv = v - 0.5f;
            if (su <= -1.0f || sv <= -1.0f || su >= (float)s->w || sv >= (float)s->h) continue;
            const float fu = floorf(su), fv = floorf(sv);
            const int tx = (int)fu, ty = (int)fv;
            const float ax = su - fu, ay = sv - fv;
            float c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            An_Tap(data, img->width, s, tx, ty, (1.0f - ax) * (1.0f - ay), c);
            An_Tap(data, img->width, s, tx + 1, ty, ax * (1.0f - ay), c);
            An_Tap(data, img->width, s, tx, ty + 1, (1.0f - ax) * ay, c);
            An_Tap(data, img->width, s, tx + 1, ty + 1, ax * ay, c);
            if (c[3] <= 0.0f) continue;
            if (tinted) {
                const float a = fminf(fmaxf(c[3] * t.m[3] + t.o[3], 0.0f), 1.0f);
                for (int k = 0; k < 3; ++k)
                    c[k] = fminf(fmaxf(c[k] / c[3] * t.m[k] + t.o[k], 0.0f), 1.0f) * a;
                c[3] = a;
            }
            const float keep = 1.0f - c[3];
            dst[0] = c[0] + dst[0] * keep;
            dst[1] = c[1] + dst[1] * keep;
            dst[2] = c[2] + dst[2] * keep;
            dst[3] = c[3] + dst[3] * keep;
        }
    }
}

/* Area somada das celulas simetricas em volta de x = axis (convexa em axis). */
static double An_AxisCost(const AnBaker *b, float axis)
{
    double cost = 0.0;
    for (int f = 0; f < b->frameCount; ++f) {
        const AnFrame *fr = &b->frames[f];
        if (fr->minX <= fr->maxX)
            cost += (double)(fr->maxY - fr->minY) * (double)fmaxf(axis - fr->minX, fr->maxX - axis);
    }
    return cost;
}

/* Celulas simetricas em volta de um eixo unico do personagem, o de menor area total. */
static void An_Layout(AnBaker *b)
{
    float lo = INFINITY, hi = -INFINITY;
    for (int f = 0; f < b->frameCount; ++f) {
        if (b->frames[f].minX > b->frames[f].maxX) continue;
        lo = fminf(lo, b->frames[f].minX);
        hi = fmaxf(hi, b->frames[f].maxX);
    }
    float axis = 0.0f;
    if (lo <= hi) {
        float l = floorf(lo), r = ceilf(hi);
        while (r - l > 2.0f) {   /* busca ternaria em inteiros */
            const float m1 = floorf(l + (r - l) / 3.0f), m2 = ceilf(r - (r - l) / 3.0f);
            if (An_AxisCost(b, m1) <= An_AxisCost(b, m2)) r = m2; else l = m1;
        }
        axis = l;
        for (float c = l + 1.0f; c <= r; c += 1.0f)
            if (An_AxisCost(b, c) < An_AxisCost(b, axis)) axis = c;
    }
    bool clipped = false;

    for (int f = 0; f < b->frameCount; ++f) {
        AnFrame *fr = &b->frames[f];
        float x0 = axis, y0 = 0.0f, w = 1.0f, h = 1.0f;
        if (fr->minX <= fr->maxX) {
            const float half = ceilf(fmaxf(axis - fr->minX, fr->maxX - axis)) + 1.0f;
            x0 = axis - half;
            w = half * 2.0f;
            y0 = floorf(fr->minY) - 1.0f;
            h = ceilf(fr->maxY) + 1.0f - y0;
        }
        if (w > AN_MAX_CELL) { x0 = axis - AN_MAX_CELL / 2; w = AN_MAX_CELL; clipped = true; }
        if (h > AN_MAX_CELL) { h = AN_MAX_CELL; clipped = true; }
        fr->w = (int)w;
        fr->h = (int)h;
        fr->fx = -(int)x0;
        fr->fy = -(int)y0;
    }
    if (clipped)
        TraceLog(LOG_WARNING, "IMPORT: atlas Animate: frame maior que %d px foi cortado", AN_MAX_CELL);
}

typedef struct { int h, index; } AnOrder;

static int An_CmpOrder(const void *a, const void *b)
{
    const AnOrder *l = a, *r = b;
    return l->h != r->h ? r->h - l->h : l->index - r->index;
}

/* Prateleiras, mais altos primeiro. */
static bool An_Pack(AnBaker *b, int *outW, int *outH)
{
    AnOrder *order = malloc(sizeof(*order) * (size_t)b->frameCount);
    if (!order) return false;
    double area = 0.0;
    int widest = 0;
    for (int f = 0; f < b->frameCount; ++f) {
        order[f] = (AnOrder){ b->frames[f].h, f };
        area += (double)(b->frames[f].w + AN_GAP) * (double)(b->frames[f].h + AN_GAP);
        if (b->frames[f].w + AN_GAP > widest) widest = b->frames[f].w + AN_GAP;
    }
    qsort(order, (size_t)b->frameCount, sizeof(*order), An_CmpOrder);

    int width = (int)ceil(sqrt(area) * 1.1);
    if (width < widest) width = widest;
    if (width > AN_MAX_ATLAS) width = AN_MAX_ATLAS;
    width = (width + 3) & ~3;

    int x = 0, y = 0, shelf = 0;
    for (int i = 0; i < b->frameCount; ++i) {
        AnFrame *fr = &b->frames[order[i].index];
        if (x + fr->w > width) {
            y += shelf;
            x = 0;
            shelf = 0;
        }
        fr->x = x;
        fr->y = y;
        x += fr->w + AN_GAP;
        if (fr->h + AN_GAP > shelf) shelf = fr->h + AN_GAP;
    }
    free(order);
    *outW = width;
    *outH = y + shelf;
    if (*outH > AN_MAX_ATLAS) {
        TraceLog(LOG_WARNING, "IMPORT: atlas Animate: %dx%d passa do limite de textura", width, *outH);
        return false;
    }
    return true;
}

static bool An_Render(const AnBaker *b, Image *atlas)
{
    size_t cellMax = 1;
    for (int f = 0; f < b->frameCount; ++f) {
        const size_t area = (size_t)b->frames[f].w * (size_t)b->frames[f].h;
        if (area > cellMax) cellMax = area;
    }
    float *canvas = malloc(cellMax * 4u * sizeof(float));
    if (!canvas) return false;

    unsigned char *out = atlas->data;
    for (int f = 0; f < b->frameCount; ++f) {
        if (atomic_load(&mi_cancel)) {
            free(canvas);
            return false;
        }
        const AnFrame *fr = &b->frames[f];
        memset(canvas, 0, (size_t)fr->w * (size_t)fr->h * 4u * sizeof(float));
        for (int i = 0; i < fr->count; ++i)
            An_DrawItem(b, &b->items[fr->first + i], canvas, fr->w, fr->h, -fr->fx, -fr->fy);

        for (int y = 0; y < fr->h; ++y) {
            const float *src = canvas + (size_t)y * (size_t)fr->w * 4u;
            unsigned char *dst = out + ((size_t)(fr->y + y) * (size_t)atlas->width + (size_t)fr->x) * 4u;
            for (int x = 0; x < fr->w; ++x, src += 4, dst += 4) {
                const float a = fminf(src[3], 1.0f);
                if (a <= 0.0f) continue;   /* atlas ja zerado */
                for (int k = 0; k < 3; ++k)
                    dst[k] = (unsigned char)(fminf(src[k] / a, 1.0f) * 255.0f + 0.5f);
                dst[3] = (unsigned char)(a * 255.0f + 0.5f);
            }
        }
    }
    free(canvas);
    return true;
}

/* Mesmo formato binario do MI_WriteAnimset. Nome = "name" do JSON; se outra animacao usa o mesmo
 * "name" (indices diferentes, comum no Animate), grava pelo papel ("anim"): ver Char_DefAnimName. */
static const char *An_AnimName(const MI_CharInfo *info, int a)
{
    for (int o = 0; o < info->animCount; ++o)
        if (o != a && !strcmp(info->anims[o].prefix, info->anims[a].prefix))
            return info->anims[a].role;
    return info->anims[a].prefix;
}

static bool An_WriteAnimset(const char *path, const MI_CharInfo *info, const AnBaker *b,
                            const int *refs, const int *counts, int kept)
{
    char temp[MI_PATH_MAX];
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return false;
    FILE *file = fopen(temp, "wb");
    if (!file) return false;

    bool ok = fwrite(&(int32_t){ kept }, sizeof(int32_t), 1, file) == 1;
    for (int a = 0; ok && a < info->animCount; ++a) {
        if (counts[a] <= 0) continue;
        const char *name = An_AnimName(info, a);
        const int32_t nameLength = (int32_t)strlen(name);
        const int32_t dataCount = counts[a] * 6;
        ok = fwrite(&nameLength, sizeof(nameLength), 1, file) == 1 &&
             fwrite(name, 1, (size_t)nameLength, file) == (size_t)nameLength &&
             fwrite(&dataCount, sizeof(dataCount), 1, file) == 1;
        for (int k = 0; ok && k < counts[a]; ++k) {
            const AnFrame *fr = &b->frames[refs[a * MI_MAX_ANIM_FRAMES + k]];
            const int32_t packed[6] = { fr->x, fr->y, fr->w, fr->h, fr->fx, fr->fy };
            ok = fwrite(packed, sizeof(packed), 1, file) == 1;
        }
    }
    ok = (fclose(file) == 0) && ok;
    if (ok) {
        (void)remove(path);
        ok = rename(temp, path) == 0;
    }
    if (!ok) (void)remove(temp);
    return ok;
}

/* ------------------------------------------------------------------------- */
/* API                                                                       */
/* ------------------------------------------------------------------------- */

int MI_FindAnimateAtlas(const char *imageRoot, const char *imagePath, char out[MI_PATH_MAX])
{
    char probe[MI_PATH_MAX];
    for (int pass = 0; pass < 2; ++pass) {
        const int n = pass == 0 ? snprintf(out, MI_PATH_MAX, "%s/%s", imageRoot, imagePath)
                                : snprintf(out, MI_PATH_MAX, "%s/characters/%s", imageRoot, MI_BaseName(imagePath));
        if (n > 0 && n < MI_PATH_MAX &&
            snprintf(probe, sizeof(probe), "%s/Animation.json", out) < (int)sizeof(probe) &&
            FileExists(probe))
            return 1;
    }
    return 0;
}

int MI_BakeAnimateAtlas(const MI_CharInfo *info, const char *atlasDir,
                        const char *pngPath, const char *animsetPath)
{
    if (!info || info->animCount <= 0 || !atlasDir || !pngPath || !animsetPath) return 0;

    AnBaker b = { 0 };
    int counts[MI_MAX_CHAR_ANIMS] = { 0 };
    int *refs = malloc(sizeof(*refs) * (size_t)AN_MAX_FRAMES);
    Image atlas = { 0 };
    int kept = 0, ok = 0;
    b.frames = malloc(sizeof(*b.frames) * (size_t)AN_MAX_FRAMES);
    if (!refs || !b.frames || !An_Load(&b, atlasDir)) {
        TraceLog(LOG_WARNING, "IMPORT: atlas Animate invalido: %s", atlasDir);
        goto cleanup;
    }

    for (int a = 0; a < info->animCount; ++a) {
        const MI_CharAnim *anim = &info->anims[a];
        AnClip clip;
        if (!An_FindClip(&b, anim->prefix, &clip)) {
            TraceLog(LOG_WARNING, "IMPORT: atlas Animate: simbolo/label '%s' nao existe", anim->prefix);
            continue;
        }
        const int total = anim->indexCount > 0 ? anim->indexCount : clip.length;
        for (int k = 0; k < total && counts[a] < MI_MAX_ANIM_FRAMES; ++k) {
            const int f = anim->indexCount > 0 ? anim->indices[k] : k;
            if (f < 0 || f >= clip.length) continue;
            const int first = b.itemCount;
            An_Timeline(&b, clip.tl, clip.start + f, AN_AFF_ID, AN_TINT_ID, 0);
            const int id = b.overflow ? -1 : An_AddFrame(&b, first);
            if (id < 0) {
                TraceLog(LOG_WARNING, "IMPORT: atlas Animate grande demais: %s", atlasDir);
                goto cleanup;
            }
            refs[a * MI_MAX_ANIM_FRAMES + counts[a]++] = id;
        }
        if (counts[a] > 0) ++kept;
    }
    if (kept == 0 || atomic_load(&mi_cancel)) goto cleanup;

    An_Layout(&b);
    int width, height;
    if (!An_Pack(&b, &width, &height)) goto cleanup;
    atlas = (Image){ calloc((size_t)width * (size_t)height, 4u), width, height, 1,
                     PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    if (!atlas.data || !An_Render(&b, &atlas) || !MI_EnsureParent(pngPath) ||
        !ExportImage(atlas, pngPath) || !An_WriteAnimset(animsetPath, info, &b, refs, counts, kept))
        goto cleanup;
    TraceLog(LOG_INFO, "IMPORT: atlas Animate %s -> %dx%d, %d frames", atlasDir, width, height, b.frameCount);
    ok = 1;

cleanup:
    free(atlas.data);
    free(refs);
    free(b.frames);
    free(b.items);
    free(b.sprites);
    free(b.symbols);
    for (int s = 0; s < b.sheetCount; ++s) {
        UnloadImage(b.sheets[s]);
        yyjson_doc_free(b.maps[s]);
    }
    yyjson_doc_free(b.anim);
    return ok;
}
