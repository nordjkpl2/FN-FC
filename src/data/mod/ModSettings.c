/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * ModSettings.c - opcoes de mod no formato da Psych (data/settings.json) e valores salvos.
 */
#include "data/mod/ModSettings.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SAVE_DIR  "assets/saves"
#define SAVE_PATH "assets/saves/modSettings.json"
#define JSON_FLAGS (YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS)

static yyjson_doc* savedDoc;
static char savedLoaded;

static yyjson_val* SavedRoot(void)
{
    if (!savedLoaded) {
        savedLoaded = 1;
        savedDoc = FileExists(SAVE_PATH) ? yyjson_read_file(SAVE_PATH, JSON_FLAGS, NULL, NULL) : NULL;
    }
    return yyjson_doc_get_root(savedDoc);
}

yyjson_val* ModSettings_Saved(const char* modName, const char* save)
{
    if (modName == NULL || save == NULL) return NULL;
    return yyjson_obj_get(yyjson_obj_get(SavedRoot(), modName), save);
}

static void Copy(char* dst, size_t cap, const char* src)
{
    snprintf(dst, cap, "%s", src != NULL ? src : "");
}

static double Num(yyjson_val* v, double def)
{
    return yyjson_is_num(v) ? yyjson_get_num(v) : def;
}

static int OptionIndex(const ModSetting* s, const char* str)
{
    for (int i = 0; str != NULL && i < s->optCount; i++)
        if (strcmp(s->options[i], str) == 0) return i;
    return -1;
}

/* Valor do json (padrao ou salvo) no tipo do item. */
static void SetFrom(ModSetting* s, yyjson_val* v)
{
    if (v == NULL) return;
    if (s->type == MODSET_BOOL) { if (yyjson_is_bool(v)) s->value = yyjson_get_bool(v); }
    else if (s->type == MODSET_STRING) { const int i = OptionIndex(s, yyjson_get_str(v)); if (i >= 0) s->value = i; }
    else if (s->type == MODSET_KEYBIND) { if (yyjson_is_obj(v)) Copy(s->options[0], sizeof(s->options[0]), yyjson_get_str(yyjson_obj_get(v, "keyboard"))); }
    else s->value = Num(v, s->value);
}

static ModSetType TypeOf(const char* t)
{
    if (!strcmp(t, "bool")) return MODSET_BOOL;
    if (!strcmp(t, "int")) return MODSET_INT;
    if (!strcmp(t, "float")) return MODSET_FLOAT;
    if (!strcmp(t, "percent")) return MODSET_PERCENT;
    if (!strcmp(t, "keybind")) return MODSET_KEYBIND;
    return MODSET_STRING;
}

int ModSettings_Load(const char* modRoot, const char* modName, ModSettingList* out)
{
    char path[320];
    out->count = 0;
    Copy(out->mod, sizeof(out->mod), modName);
    snprintf(path, sizeof(path), "%s/data/settings.json", modRoot);
    yyjson_doc* doc = FileExists(path) ? yyjson_read_file(path, JSON_FLAGS, NULL, NULL) : NULL;
    yyjson_val* arr = yyjson_doc_get_root(doc);
    size_t idx, max;
    yyjson_val* it;
    if (yyjson_is_arr(arr)) {
        yyjson_arr_foreach(arr, idx, max, it) {
            const char* save = yyjson_get_str(yyjson_obj_get(it, "save"));
            const char* type = yyjson_get_str(yyjson_obj_get(it, "type"));
            if (save == NULL || type == NULL || out->count >= MODSET_MAX) continue;
            ModSetting* s = &out->items[out->count++];
            memset(s, 0, sizeof(*s));
            const char* name = yyjson_get_str(yyjson_obj_get(it, "name"));
            Copy(s->save, sizeof(s->save), save);
            Copy(s->name, sizeof(s->name), name != NULL ? name : save);
            Copy(s->desc, sizeof(s->desc), yyjson_get_str(yyjson_obj_get(it, "description")));
            s->type = TypeOf(type);
            const char pct = s->type == MODSET_PERCENT;
            Copy(s->format, sizeof(s->format), yyjson_get_str(yyjson_obj_get(it, "format")));
            if (s->format[0] == 0) Copy(s->format, sizeof(s->format), pct ? "%v%" : "%v");
            s->min = Num(yyjson_obj_get(it, "minValue"), pct ? 0.0 : -1e9);
            s->max = Num(yyjson_obj_get(it, "maxValue"), pct ? 1.0 : 1e9);
            s->step = Num(yyjson_obj_get(it, "changeValue"), pct ? 0.01 : 1.0);
            s->decimals = (int)Num(yyjson_obj_get(it, "decimals"), pct ? 2.0 : 1.0);
            s->value = pct ? 1.0 : 0.0;
            yyjson_val* opts = yyjson_obj_get(it, "options");
            size_t oi, om;
            yyjson_val* o;
            yyjson_arr_foreach(opts, oi, om, o)
                if (s->optCount < MODSET_OPT_MAX && yyjson_is_str(o))
                    Copy(s->options[s->optCount++], sizeof(s->options[0]), yyjson_get_str(o));
            SetFrom(s, yyjson_obj_get(it, "value"));
            s->def = s->value;
            SetFrom(s, ModSettings_Saved(out->mod, s->save));
        }
    }
    yyjson_doc_free(doc);
    return out->count;
}

void ModSettings_Save(const ModSettingList* list)
{
    yyjson_mut_doc* doc = yyjson_doc_mut_copy(savedDoc, NULL);
    if (doc == NULL) doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val* root = yyjson_mut_doc_get_root(doc);
    if (!yyjson_mut_is_obj(root)) {
        root = yyjson_mut_obj(doc);
        yyjson_mut_doc_set_root(doc, root);
    }
    yyjson_mut_obj_remove_key(root, list->mod);
    yyjson_mut_val* obj = yyjson_mut_obj(doc);
    for (int i = 0; i < list->count; i++) {
        const ModSetting* s = &list->items[i];
        if (s->type == MODSET_KEYBIND) continue;
        yyjson_mut_val* v;
        if (s->type == MODSET_BOOL) v = yyjson_mut_bool(doc, s->value != 0.0);
        else if (s->type == MODSET_STRING) v = yyjson_mut_strcpy(doc, s->optCount > 0 ? s->options[(int)s->value] : "");
        else if (s->type == MODSET_INT) v = yyjson_mut_sint(doc, (int64_t)s->value);
        else v = yyjson_mut_real(doc, s->value);
        yyjson_mut_obj_add(obj, yyjson_mut_strcpy(doc, s->save), v);
    }
    yyjson_mut_obj_add(root, yyjson_mut_strcpy(doc, list->mod), obj);
    MakeDirectory(SAVE_DIR);
    yyjson_mut_write_file(SAVE_PATH, doc, YYJSON_WRITE_PRETTY, NULL, NULL);
    yyjson_mut_doc_free(doc);
    yyjson_doc_free(savedDoc);
    savedDoc = NULL;
    savedLoaded = 0;
}

void ModSettings_Format(const ModSetting* s, char* out, size_t cap)
{
    char v[64];
    switch (s->type) {
        case MODSET_BOOL:    Copy(v, sizeof(v), s->value != 0.0 ? "ON" : "OFF"); break;
        case MODSET_STRING:  Copy(v, sizeof(v), s->optCount > 0 ? s->options[(int)s->value] : ""); break;
        case MODSET_KEYBIND: Copy(v, sizeof(v), s->options[0]); break;
        case MODSET_INT:     snprintf(v, sizeof(v), "%d", (int)s->value); break;
        case MODSET_PERCENT: snprintf(v, sizeof(v), "%.*f", s->decimals > 2 ? s->decimals - 2 : 0, s->value * 100.0); break;
        default:             snprintf(v, sizeof(v), "%.*f", s->decimals < 0 ? 0 : s->decimals, s->value); break;
    }
    const char* f = (s->type == MODSET_BOOL || s->type == MODSET_KEYBIND) ? "%v" : s->format;
    const char* at = strstr(f, "%v");
    if (at == NULL) { Copy(out, cap, v); return; }
    snprintf(out, cap, "%.*s%s%s", (int)(at - f), f, v, at + 2);
}

void ModSettings_Step(ModSetting* s, int dir)
{
    switch (s->type) {
        case MODSET_BOOL: s->value = s->value == 0.0; return;
        case MODSET_KEYBIND: return;
        case MODSET_STRING:
            if (s->optCount > 0) s->value = (double)(((int)s->value + dir + s->optCount) % s->optCount);
            return;
        default: break;
    }
    double v = s->value + s->step * dir;
    const double p = pow(10.0, s->type == MODSET_INT ? 0 : (s->decimals < 0 ? 0 : s->decimals));
    v = round(v * p) / p;
    s->value = v < s->min ? s->min : (v > s->max ? s->max : v);
}
