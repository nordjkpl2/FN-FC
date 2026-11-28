/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * ExtraCharScript.c - leitor do script de personagem extra do ItsCapp (ver o header).
 */

#include "logic/stage/ExtraCharScript.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VAR_MAX 96

typedef enum { VAR_NONE, VAR_STR, VAR_NUM, VAR_BOOL, VAR_PAIR } VarKind;

typedef struct {
    char name[40];    /* minusculo: o modelo antigo escreve idleoffsets, o novo idleOffsets */
    VarKind kind;
    char str[EXTRACHAR_NAME];
    double num;       /* VAR_NUM / VAR_BOOL */
    double pair[2];   /* {'x', 'y'}: strings numericas, '' = 0 */
} Var;

typedef struct {
    Var v[VAR_MAX];
    int count;
} VarTable;

/* Copia de text sem comentarios (-- linha, --[[ bloco ]]); strings e quebras de linha ficam. */
static char* StripComments(const char* text) {
    const size_t n = strlen(text);
    char* out = malloc(n + 1);
    if (out == NULL) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        const char c = text[i];
        if (c == '\'' || c == '"') {
            out[o++] = text[i++];
            while (i < n && text[i] != c && text[i] != '\n') {
                if (text[i] == '\\' && i + 1 < n) out[o++] = text[i++];
                out[o++] = text[i++];
            }
            if (i < n && text[i] == c) out[o++] = text[i++];
            continue;
        }
        if (c == '-' && i + 1 < n && text[i + 1] == '-') {
            const char* close = NULL;
            if (text[i + 2] == '[' && (text[i + 3] == '[' || text[i + 3] == '=')) close = strstr(text + i, "]]");
            const size_t end = close != NULL ? (size_t)(close - text) + 2 : i + strcspn(text + i, "\n");
            for (; i < end; i++)
                if (text[i] == '\n') out[o++] = '\n';
            continue;
        }
        out[o++] = text[i++];
    }
    out[o] = '\0';
    return out;
}

static const char* SkipSpace(const char* p) {
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return p;
}

/* Identificador Lua em out; devolve o fim (== p se nao ha). */
static const char* ReadIdent(const char* p, char* out, size_t cap) {
    size_t k = 0;
    if (!(isalpha((unsigned char)*p) || *p == '_')) return p;
    while (isalnum((unsigned char)*p) || *p == '_') {
        if (k + 1 < cap) out[k++] = *p;
        p++;
    }
    out[k] = '\0';
    return p;
}

/* 'texto' ou "texto"; devolve o fim (== p se nao ha). */
static const char* ReadString(const char* p, char* out, size_t cap) {
    const char q = *p;
    if (q != '\'' && q != '"') return p;
    const char* s = p + 1;
    size_t k = 0;
    while (*s != '\0' && *s != q && *s != '\n') {
        if (*s == '\\' && s[1] != '\0') s++;
        if (k + 1 < cap) out[k++] = *s;
        s++;
    }
    out[k] = '\0';
    return *s == q ? s + 1 : p;
}

static char IsWord(const char* p, const char* word) {
    const size_t n = strlen(word);
    return strncmp(p, word, n) == 0 && !(isalnum((unsigned char)p[n]) || p[n] == '_');
}

static void Lower(char* s) {
    for (; *s != '\0'; s++) *s = (char)tolower((unsigned char)*s);
}

static Var* FindVar(VarTable* t, const char* name) {
    char key[40];
    snprintf(key, sizeof(key), "%s", name);
    Lower(key);
    for (int i = 0; i < t->count; i++)
        if (strcmp(t->v[i].name, key) == 0) return &t->v[i];
    return NULL;
}

/* Elemento de {'0', '0'}: string numerica ou numero ('' e lixo = 0). */
static const char* ReadPairItem(const char* p, double* out) {
    char buf[32];
    *out = 0.0;
    const char* e = ReadString(p, buf, sizeof(buf));
    if (e != p) {
        *out = strtod(buf, NULL);
        return e;
    }
    char* end = NULL;
    *out = strtod(p, &end);
    return end != NULL && end != p ? end : p;
}

/* nome = valor no topo do arquivo (para antes do primeiro "function"). */
static void ReadVars(const char* text, VarTable* t) {
    for (const char* line = text; line != NULL && *line != '\0';) {
        const char* p = SkipSpace(line);
        const char* next = strchr(line, '\n');
        line = next != NULL ? next + 1 : NULL;

        if (IsWord(p, "local")) p = SkipSpace(p + 5);
        if (IsWord(p, "function")) break;
        char name[40];
        const char* e = ReadIdent(p, name, sizeof(name));
        if (e == p) continue;
        p = SkipSpace(e);
        if (*p != '=' || p[1] == '=') continue;
        p = SkipSpace(p + 1);

        Var v = {0};
        snprintf(v.name, sizeof(v.name), "%s", name);
        Lower(v.name);
        if ((e = ReadString(p, v.str, sizeof(v.str))) != p) {
            v.kind = VAR_STR;
        } else if (*p == '{') {
            p = SkipSpace(p + 1);
            p = SkipSpace(ReadPairItem(p, &v.pair[0]));
            if (*p == ',') (void)ReadPairItem(SkipSpace(p + 1), &v.pair[1]);
            v.kind = VAR_PAIR;
        } else if (IsWord(p, "true") || IsWord(p, "false")) {
            v.kind = VAR_BOOL;
            v.num = *p == 't';
        } else if (IsWord(p, "nil")) {
            v.kind = VAR_NONE;
        } else {
            char* end = NULL;
            v.num = strtod(p, &end);
            if (end == p) continue;   /* expressao: nao avaliada */
            v.kind = VAR_NUM;
        }

        Var* old = FindVar(t, v.name);
        if (old != NULL) *old = v;
        else if (t->count < VAR_MAX) t->v[t->count++] = v;
    }
}

static const char* VarStr(VarTable* t, const char* name) {
    const Var* v = FindVar(t, name);
    return v != NULL && v->kind == VAR_STR ? v->str : "";
}

static double VarNum(VarTable* t, const char* name, double def) {
    const Var* v = FindVar(t, name);
    return v != NULL && (v->kind == VAR_NUM || v->kind == VAR_BOOL) ? v->num : def;
}

/* Lua: so nil e false sao falsos. */
static char VarBool(VarTable* t, const char* name, char def) {
    const Var* v = FindVar(t, name);
    if (v == NULL) return def;
    return v->kind == VAR_BOOL ? (char)(v->num != 0.0) : (char)(v->kind != VAR_NONE);
}

/* makeAnimatedLuaSprite(name_of_character, ...) */
static char HasSpriteCall(const char* text) {
    for (const char* p = strstr(text, "makeAnimatedLuaSprite"); p != NULL; p = strstr(p + 1, "makeAnimatedLuaSprite")) {
        const char* q = SkipSpace(p + 21);
        if (*q != '(') continue;
        q = SkipSpace(q + 1);
        if (IsWord(q, "name_of_character")) return 1;
    }
    return 0;
}

/* addAnimationByPrefix(name_of_character, 'anim', prefixo, fps, loop) */
static void ReadAnims(const char* text, VarTable* t, ExtraCharScript* out) {
    static const char kCall[] = "addAnimationByPrefix";
    for (const char* p = strstr(text, kCall); p != NULL && out->animCount < EXTRACHAR_ANIMS;
         p = strstr(p + 1, kCall)) {
        const char* q = SkipSpace(p + sizeof(kCall) - 1);
        if (*q != '(') continue;
        q = SkipSpace(q + 1);
        if (!IsWord(q, "name_of_character")) continue;
        q = SkipSpace(q + 17);
        if (*q != ',') continue;
        q = SkipSpace(q + 1);

        ExtraCharAnim a = {.fps = 24.0f, .loop = 1};
        const char* e = ReadString(q, a.name, sizeof(a.name));
        if (e == q || a.name[0] == '\0') continue;
        q = SkipSpace(e);
        if (*q != ',') continue;
        q = SkipSpace(q + 1);
        if ((e = ReadString(q, a.prefix, sizeof(a.prefix))) == q) {
            char var[40];
            if ((e = ReadIdent(q, var, sizeof(var))) == q) continue;
            snprintf(a.prefix, sizeof(a.prefix), "%s", VarStr(t, var));
        }
        if (a.prefix[0] == '\0') continue;
        q = SkipSpace(e);
        if (*q == ',') {
            char* end = NULL;
            const double fps = strtod(SkipSpace(q + 1), &end);
            if (end != NULL && end != q + 1) {
                if (fps > 0.0) a.fps = (float)fps;
                q = SkipSpace(end);
                if (*q == ',') a.loop = !IsWord(SkipSpace(q + 1), "false");
            }
        }
        out->anims[out->animCount++] = a;
    }
}

char ExtraCharScript_Parse(const char* text, ExtraCharScript* out) {
    if (text == NULL || strstr(text, "name_of_character") == NULL) return 0;
    char* src = StripComments(text);
    if (src == NULL) return 0;
    char ok = HasSpriteCall(src);

    VarTable* t = ok ? calloc(1, sizeof(VarTable)) : NULL;
    if (t != NULL) {
        ReadVars(src, t);
        ok = VarStr(t, "name_of_character")[0] != '\0' && VarStr(t, "name_of_character_xml")[0] != '\0';
    } else {
        ok = 0;
    }
    if (ok && out != NULL) {
        memset(out, 0, sizeof(*out));
        snprintf(out->tag, sizeof(out->tag), "%s", VarStr(t, "name_of_character"));
        snprintf(out->image, sizeof(out->image), "%s", VarStr(t, "name_of_character_xml"));
        out->x = (float)VarNum(t, "x_position", 0.0);
        out->y = (float)VarNum(t, "y_position", 0.0);
        out->scaleX = (float)VarNum(t, "xScale", 1.0);
        out->scaleY = (float)VarNum(t, "yScale", 1.0);
        out->invisible = VarBool(t, "invisible", 0);
        out->legacy = FindVar(t, "name_of_notetype") != NULL;
        if (out->legacy) {
            /* antigo: playablecharacter so espelha; canta pelo tipo nos dois lados */
            out->flipX = VarBool(t, "playablecharacter", 0);
            out->front = VarBool(t, "foreground", 0);
            snprintf(out->noteTypes[0], sizeof(out->noteTypes[0]), "%s", VarStr(t, "name_of_notetype"));
            snprintf(out->noteTypes[1], sizeof(out->noteTypes[1]), "%s", VarStr(t, "name_of_notetype2"));
        } else {
            out->flipX = VarBool(t, "flipX", 0);
            out->playable = VarBool(t, "playableCharacter", 0);
            out->teamplay = VarBool(t, "teamplay", 0);
            out->useIdle = VarBool(t, "useIdle", 1);
            out->layer = (int)VarNum(t, "layer", 0.0);
            snprintf(out->noteTypes[0], sizeof(out->noteTypes[0]), "%s", VarStr(t, "charNote"));
            snprintf(out->noteTypes[1], sizeof(out->noteTypes[1]), "%s", VarStr(t, "charNote2"));
            snprintf(out->altTypes[0], sizeof(out->altTypes[0]), "%s", VarStr(t, "altCharNote"));
            snprintf(out->altTypes[1], sizeof(out->altTypes[1]), "%s", VarStr(t, "altCharNote2"));
        }
        static const char* const offVars[EXOFF_COUNT] = {
            "idleOffsets", "leftOffsets", "downOffsets", "upOffsets", "rightOffsets",
            "leftMissOffsets", "downMissOffsets", "upMissOffsets", "rightMissOffsets",
            "leftAltOffsets", "downAltOffsets", "upAltOffsets", "rightAltOffsets",
        };
        for (int i = 0; i < EXOFF_COUNT; i++) {
            const Var* v = FindVar(t, offVars[i]);
            if (v != NULL && v->kind == VAR_PAIR) {
                out->offsets[i][0] = (float)v->pair[0];
                out->offsets[i][1] = (float)v->pair[1];
            }
        }
        ReadAnims(src, t, out);
        ok = out->animCount > 0;
    }
    free(t);
    free(src);
    return ok;
}

int ExtraCharScript_OffsetRole(const char* name) {
    if (strcmp(name, "idle") == 0) return EXOFF_IDLE;
    static const char* const dirs[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};
    for (int d = 0; d < 4; d++) {
        const size_t n = strlen(dirs[d]);
        if (strncmp(name, dirs[d], n) != 0) continue;
        const char* rest = name + n;
        if (rest[0] == '\0') return EXOFF_SING + d;
        if (strcmp(rest, "miss") == 0) return EXOFF_MISS + d;
        if (strcmp(rest, "-alt") == 0) return EXOFF_ALT + d;
    }
    return -1;
}
