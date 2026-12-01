/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateLuaIo.c - save de script (initSaveData/getDataFromSave...), arquivos (checkFileExists,
 * getTextFromFile, saveFile, deleteFile, directoryFileList) e gamepad (gamepadPressed...).
 *
 * Save = assets/saves/<pasta>/<nome>.json (FlxSave da Psych); grava no flushSaveData e ao sair da musica.
 * Arquivos: so caminhos relativos sem "..": escrever/apagar fica dentro do mod (ou do jogo com absolute).
 * Nada disto roda por frame: tudo e chamado pelo script.
 */
#include "scenes/gameplay/script/PlayStateLuaInternal.h"

#include <stdio.h>
#include <string.h>

#include "raylib.h"
#include "yyjson.h"
#include "core/Log.h"

#define LUA_SAVES_MAX 8
#define LUA_SAVE_DEPTH 8

typedef struct {
    char name[64];
    char path[300];
    yyjson_mut_doc* doc;
    char dirty;
} LuaSave;

static LuaSave saves[LUA_SAVES_MAX];
static int saveCount;

static const char* Str(lua_State* L, int i) {
    const char* s = lua_tostring(L, i);
    return s ? s : "";
}

static char Bool(lua_State* L, int i, char def) {
    if (lua_isnoneornil(L, i)) return def;
    if (lua_type(L, i) == LUA_TSTRING) return strcmp(lua_tostring(L, i), "false") != 0;
    return (char)lua_toboolean(L, i);
}

/* Nome de arquivo/pasta sem caminho: letras, numeros, _ - . espaco. */
static char SafeName(const char* s) {
    if (s[0] == 0 || strstr(s, "..") != NULL) return 0;
    for (; *s; s++)
        if (*s == '/' || *s == '\\' || *s == ':') return 0;
    return 1;
}

/* Relativo, sem "..", sem drive nem barra inicial. */
static char SafeRel(const char* s) {
    if (s[0] == 0 || s[0] == '/' || s[0] == '\\' || strchr(s, ':') != NULL) return 0;
    return strstr(s, "..") == NULL;
}

/* ------------------------------------------------------------------ */
/* Save                                                                */
/* ------------------------------------------------------------------ */

static LuaSave* SaveFind(const char* name) {
    for (int i = 0; i < saveCount; i++)
        if (!strcmp(saves[i].name, name)) return &saves[i];
    return NULL;
}

static void SaveFlush(LuaSave* s) {
    if (s->doc == NULL) return;
    char dir[300];
    snprintf(dir, sizeof(dir), "%s", GetDirectoryPath(s->path));
    if (!DirectoryExists(dir)) (void)MakeDirectory(dir);
    if (!yyjson_mut_write_file(s->path, s->doc, YYJSON_WRITE_PRETTY, NULL, NULL))
        Log_WarnF("Lua save: nao gravou %s", s->path);
    s->dirty = 0;
}

/* Lua -> JSON (numero, bool, texto, tabela como array 1..n ou objeto). */
static yyjson_mut_val* ToJson(yyjson_mut_doc* d, lua_State* L, int idx, int depth) {
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN: return yyjson_mut_bool(d, lua_toboolean(L, idx));
    case LUA_TNUMBER:
        return lua_isinteger(L, idx) ? yyjson_mut_sint(d, lua_tointeger(L, idx)) : yyjson_mut_real(d, lua_tonumber(L, idx));
    case LUA_TSTRING: return yyjson_mut_strcpy(d, lua_tostring(L, idx));
    case LUA_TTABLE: {
        if (depth >= LUA_SAVE_DEPTH) return yyjson_mut_null(d);
        const lua_Unsigned n = lua_rawlen(L, idx);
        if (n > 0) {
            yyjson_mut_val* arr = yyjson_mut_arr(d);
            for (lua_Unsigned i = 1; i <= n; i++) {
                lua_rawgeti(L, idx, (lua_Integer)i);
                yyjson_mut_arr_append(arr, ToJson(d, L, -1, depth + 1));
                lua_pop(L, 1);
            }
            return arr;
        }
        yyjson_mut_val* obj = yyjson_mut_obj(d);
        lua_pushnil(L);
        while (lua_next(L, idx) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING || lua_type(L, -2) == LUA_TNUMBER) {
                lua_pushvalue(L, -2);   /* tostring sem mexer na chave do lua_next */
                yyjson_mut_obj_add(obj, yyjson_mut_strcpy(d, lua_tostring(L, -1)), ToJson(d, L, -2, depth + 1));
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        return obj;
    }
    default: return yyjson_mut_null(d);
    }
}

static void PushJson(lua_State* L, yyjson_mut_val* v, int depth) {
    if (v == NULL || yyjson_mut_is_null(v) || depth > LUA_SAVE_DEPTH) { lua_pushnil(L); return; }
    if (yyjson_mut_is_bool(v)) { lua_pushboolean(L, yyjson_mut_get_bool(v)); return; }
    if (yyjson_mut_is_int(v)) { lua_pushinteger(L, (lua_Integer)yyjson_mut_get_sint(v)); return; }
    if (yyjson_mut_is_num(v)) { lua_pushnumber(L, yyjson_mut_get_num(v)); return; }
    if (yyjson_mut_is_str(v)) { lua_pushstring(L, yyjson_mut_get_str(v)); return; }
    lua_newtable(L);
    if (yyjson_mut_is_arr(v)) {
        size_t i, max;
        yyjson_mut_val* e;
        yyjson_mut_arr_foreach(v, i, max, e) {
            PushJson(L, e, depth + 1);
            lua_rawseti(L, -2, (lua_Integer)i + 1);
        }
    } else if (yyjson_mut_is_obj(v)) {
        size_t i, max;
        yyjson_mut_val *k, *e;
        yyjson_mut_obj_foreach(v, i, max, k, e) {
            PushJson(L, e, depth + 1);
            lua_setfield(L, -2, yyjson_mut_get_str(k));
        }
    }
}

/* initSaveData(nome, pasta = 'psychenginemods') */
static int L_initSaveData(lua_State* L) {
    const char* name = Str(L, 1);
    const char* folder = lua_isnoneornil(L, 2) ? "psychenginemods" : Str(L, 2);
    if (SaveFind(name) != NULL || saveCount >= LUA_SAVES_MAX) return 0;
    if (!SafeName(name) || !SafeName(folder)) {
        Log_WarnF("Lua initSaveData: nome invalido: %s/%s", folder, name);
        return 0;
    }
    LuaSave* s = &saves[saveCount];
    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", name);
    snprintf(s->path, sizeof(s->path), "assets/saves/%s/%s.json", folder, name);
    yyjson_doc* in = FileExists(s->path) ? yyjson_read_file(s->path, 0, NULL, NULL) : NULL;
    if (in != NULL && yyjson_is_obj(yyjson_doc_get_root(in))) s->doc = yyjson_doc_mut_copy(in, NULL);
    yyjson_doc_free(in);
    if (s->doc == NULL) {
        s->doc = yyjson_mut_doc_new(NULL);
        if (s->doc == NULL) return 0;
        yyjson_mut_doc_set_root(s->doc, yyjson_mut_obj(s->doc));
    }
    saveCount++;
    return 0;
}

static int L_flushSaveData(lua_State* L) {
    LuaSave* s = SaveFind(Str(L, 1));
    if (s != NULL) SaveFlush(s);
    return 0;
}

/* getDataFromSave(nome, campo, padrao) */
static int L_getDataFromSave(lua_State* L) {
    LuaSave* s = SaveFind(Str(L, 1));
    yyjson_mut_val* v = s ? yyjson_mut_obj_get(yyjson_mut_doc_get_root(s->doc), Str(L, 2)) : NULL;
    if (v == NULL) {
        lua_settop(L, 3);   /* padrao (nil se nao veio) */
        return 1;
    }
    PushJson(L, v, 0);
    return 1;
}

static int L_setDataFromSave(lua_State* L) {
    LuaSave* s = SaveFind(Str(L, 1));
    if (s == NULL) return 0;
    yyjson_mut_val* root = yyjson_mut_doc_get_root(s->doc);
    const char* field = Str(L, 2);
    yyjson_mut_obj_remove_key(root, field);
    if (!lua_isnoneornil(L, 3))
        yyjson_mut_obj_add(root, yyjson_mut_strcpy(s->doc, field), ToJson(s->doc, L, 3, 0));
    s->dirty = 1;
    return 0;
}

/* eraseSaveData(nome): esvazia e apaga o arquivo. */
static int L_eraseSaveData(lua_State* L) {
    LuaSave* s = SaveFind(Str(L, 1));
    if (s == NULL) return 0;
    yyjson_mut_doc_set_root(s->doc, yyjson_mut_obj(s->doc));
    s->dirty = 0;
    if (FileExists(s->path)) (void)remove(s->path);
    return 0;
}

void LuaIo_Clear(void) {
    for (int i = 0; i < saveCount; i++) {
        if (saves[i].dirty) SaveFlush(&saves[i]);   /* FlxSave: o que o script mudou nao se perde ao sair */
        yyjson_mut_doc_free(saves[i].doc);
    }
    saveCount = 0;
}

/* ------------------------------------------------------------------ */
/* Arquivos                                                            */
/* ------------------------------------------------------------------ */

/* Mod da musica, depois assets/ (ignoreMods: so assets/). */
static char FindFile(const char* rel, char ignoreMods, char* out, size_t cap) {
    if (!SafeRel(rel)) return 0;
    if (!ignoreMods) return LuaCore_Find(rel, out, cap);
    snprintf(out, cap, "assets/%s", rel);
    return FileExists(out);
}

/* checkFileExists(arquivo, absolute) */
static int L_checkFileExists(lua_State* L) {
    const char* f = Str(L, 1);
    char path[512];
    char ok = 0;
    if (Bool(L, 2, 0)) ok = SafeRel(f) && (FileExists(f) || DirectoryExists(f));
    else ok = FindFile(f, 0, path, sizeof(path));
    lua_pushboolean(L, ok);
    return 1;
}

/* getTextFromFile(caminho, ignoreModFolders): texto ou nil */
static int L_getTextFromFile(lua_State* L) {
    char path[512];
    if (!FindFile(Str(L, 1), Bool(L, 2, 0), path, sizeof(path))) {
        lua_pushnil(L);
        return 1;
    }
    char* text = LoadFileText(path);
    if (text == NULL) lua_pushnil(L);
    else lua_pushstring(L, text);
    UnloadFileText(text);
    return 1;
}

/* saveFile(caminho, texto, absolute): sem absolute = pasta do mod (Paths.mods). */
static int L_saveFile(lua_State* L) {
    const char* rel = Str(L, 1);
    char path[512];
    char ok = 0;
    if (SafeRel(rel)) {
        if (Bool(L, 3, 0) || luaRootDir[0] == 0) snprintf(path, sizeof(path), "%s", rel);
        else snprintf(path, sizeof(path), "%s/%s", luaRootDir, rel);
        ok = SaveFileText(path, (char*)Str(L, 2));
    }
    if (!ok) Log_WarnF("Lua saveFile: nao gravou %s", rel);
    lua_pushboolean(L, ok);
    return 1;
}

/* deleteFile(caminho, ignoreModFolders) */
static int L_deleteFile(lua_State* L) {
    char path[512];
    const char ok = FindFile(Str(L, 1), Bool(L, 2, 0), path, sizeof(path)) && remove(path) == 0;
    lua_pushboolean(L, ok);
    return 1;
}

/* directoryFileList(pasta): nomes (arquivos e pastas). Pasta do jogo, senao do mod. */
static int L_directoryFileList(lua_State* L) {
    const char* rel = Str(L, 1);
    lua_newtable(L);
    if (!SafeRel(rel)) return 1;
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", rel);
    if (!DirectoryExists(dir) && luaRootDir[0] != 0) snprintf(dir, sizeof(dir), "%s/%s", luaRootDir, rel);
    if (!DirectoryExists(dir)) return 1;
    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count; i++) {
        lua_pushstring(L, GetFileName(list.paths[i]));
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    UnloadDirectoryFiles(list);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Gamepad (FlxGamepadInputID; layout Xbox)                            */
/* ------------------------------------------------------------------ */

static int PadButton(const char* name) {
    static const struct { const char* n; int b; } map[] = {
        {"A", GAMEPAD_BUTTON_RIGHT_FACE_DOWN}, {"B", GAMEPAD_BUTTON_RIGHT_FACE_RIGHT},
        {"X", GAMEPAD_BUTTON_RIGHT_FACE_LEFT}, {"Y", GAMEPAD_BUTTON_RIGHT_FACE_UP},
        {"LEFT_SHOULDER", GAMEPAD_BUTTON_LEFT_TRIGGER_1}, {"RIGHT_SHOULDER", GAMEPAD_BUTTON_RIGHT_TRIGGER_1},
        {"LEFT_TRIGGER", GAMEPAD_BUTTON_LEFT_TRIGGER_2}, {"RIGHT_TRIGGER", GAMEPAD_BUTTON_RIGHT_TRIGGER_2},
        {"LEFT_TRIGGER_BUTTON", GAMEPAD_BUTTON_LEFT_TRIGGER_2}, {"RIGHT_TRIGGER_BUTTON", GAMEPAD_BUTTON_RIGHT_TRIGGER_2},
        {"BACK", GAMEPAD_BUTTON_MIDDLE_LEFT}, {"GUIDE", GAMEPAD_BUTTON_MIDDLE}, {"START", GAMEPAD_BUTTON_MIDDLE_RIGHT},
        {"LEFT_STICK_CLICK", GAMEPAD_BUTTON_LEFT_THUMB}, {"RIGHT_STICK_CLICK", GAMEPAD_BUTTON_RIGHT_THUMB},
        {"DPAD_UP", GAMEPAD_BUTTON_LEFT_FACE_UP}, {"DPAD_DOWN", GAMEPAD_BUTTON_LEFT_FACE_DOWN},
        {"DPAD_LEFT", GAMEPAD_BUTTON_LEFT_FACE_LEFT}, {"DPAD_RIGHT", GAMEPAD_BUTTON_LEFT_FACE_RIGHT},
    };
    char up[32];
    size_t n = 0;
    for (; name[n] && n < sizeof(up) - 1; n++) up[n] = (char)((name[n] >= 'a' && name[n] <= 'z') ? name[n] - 32 : name[n]);
    up[n] = 0;
    if (!strcmp(up, "ANY")) return -1;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (!strcmp(map[i].n, up)) return map[i].b;
    return 0;
}

/* mode: 0 justPressed, 1 pressed, 2 justReleased. button -1 = ANY. */
static char PadState(int pad, int button, int mode) {
    if (button == 0 || !IsGamepadAvailable(pad)) return 0;
    const int lo = button < 0 ? GAMEPAD_BUTTON_LEFT_FACE_UP : button;
    const int hi = button < 0 ? GAMEPAD_BUTTON_RIGHT_THUMB : button;
    for (int b = lo; b <= hi; b++) {
        if (mode == 0 ? IsGamepadButtonPressed(pad, b) : mode == 1 ? IsGamepadButtonDown(pad, b)
                                                       : IsGamepadButtonReleased(pad, b))
            return 1;
    }
    return 0;
}

static int PadOne(lua_State* L, int mode) {
    lua_pushboolean(L, PadState((int)lua_tointeger(L, 1), PadButton(Str(L, 2)), mode));
    return 1;
}

static int PadAny(lua_State* L, int mode) {
    const int b = PadButton(Str(L, 1));
    char on = 0;
    for (int p = 0; p < 4 && !on; p++) on = PadState(p, b, mode);
    lua_pushboolean(L, on);
    return 1;
}

static int L_gamepadJustPressed(lua_State* L) { return PadOne(L, 0); }
static int L_gamepadPressed(lua_State* L) { return PadOne(L, 1); }
static int L_gamepadReleased(lua_State* L) { return PadOne(L, 2); }
static int L_anyGamepadJustPressed(lua_State* L) { return PadAny(L, 0); }
static int L_anyGamepadPressed(lua_State* L) { return PadAny(L, 1); }
static int L_anyGamepadReleased(lua_State* L) { return PadAny(L, 2); }

/* gamepadAnalogX/Y(id, leftStick = true): -1..1 */
static int PadAxis(lua_State* L, char y) {
    const int pad = (int)lua_tointeger(L, 1);
    const char left = Bool(L, 2, 1);
    const int axis = left ? (y ? GAMEPAD_AXIS_LEFT_Y : GAMEPAD_AXIS_LEFT_X) : (y ? GAMEPAD_AXIS_RIGHT_Y : GAMEPAD_AXIS_RIGHT_X);
    lua_pushnumber(L, IsGamepadAvailable(pad) ? GetGamepadAxisMovement(pad, axis) : 0.0);
    return 1;
}

static int L_gamepadAnalogX(lua_State* L) { return PadAxis(L, 0); }
static int L_gamepadAnalogY(lua_State* L) { return PadAxis(L, 1); }

/* ------------------------------------------------------------------ */

static const luaL_Reg io[] = {
    {"initSaveData", L_initSaveData}, {"flushSaveData", L_flushSaveData},
    {"getDataFromSave", L_getDataFromSave}, {"setDataFromSave", L_setDataFromSave},
    {"eraseSaveData", L_eraseSaveData},
    {"checkFileExists", L_checkFileExists}, {"getTextFromFile", L_getTextFromFile},
    {"saveFile", L_saveFile}, {"deleteFile", L_deleteFile}, {"directoryFileList", L_directoryFileList},
    {"gamepadJustPressed", L_gamepadJustPressed}, {"gamepadPressed", L_gamepadPressed},
    {"gamepadReleased", L_gamepadReleased}, {"anyGamepadJustPressed", L_anyGamepadJustPressed},
    {"anyGamepadPressed", L_anyGamepadPressed}, {"anyGamepadReleased", L_anyGamepadReleased},
    {"gamepadAnalogX", L_gamepadAnalogX}, {"gamepadAnalogY", L_gamepadAnalogY},
    {NULL, NULL}
};

void LuaIo_Register(lua_State* L) {
    lua_pushglobaltable(L);
    luaL_setfuncs(L, io, 0);
    lua_pop(L, 1);
}
