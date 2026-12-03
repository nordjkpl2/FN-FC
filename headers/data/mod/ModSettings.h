/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * ModSettings.h - opcoes de mod da Psych: <mod>/data/settings.json (padroes) e
 * valores do jogador em assets/saves/modSettings.json ({"mod": {"save": valor}}).
 */
#pragma once
#ifndef MODSETTINGS_H
#define MODSETTINGS_H

#include <stddef.h>
#include "GameData.h"
#include "yyjson.h"

#define MODSET_MAX     48
#define MODSET_OPT_MAX 12

typedef enum { MODSET_BOOL, MODSET_INT, MODSET_FLOAT, MODSET_PERCENT, MODSET_STRING, MODSET_KEYBIND } ModSetType;

typedef struct {
    char name[64], save[64], desc[160], format[24];
    ModSetType type;
    double value, def, min, max, step;   /* bool/numeros; string: indice em options */
    int decimals, optCount;
    char options[MODSET_OPT_MAX][40];    /* string; keybind: [0] teclado (so leitura) */
} ModSetting;

typedef struct {
    char mod[MOD_NAME_MAX];
    int count;
    ModSetting items[MODSET_MAX];
} ModSettingList;

/* Le os padroes de <modRoot>/data/settings.json e aplica o que o jogador salvou. Devolve count. */
int  ModSettings_Load(const char* modRoot, const char* modName, ModSettingList* out);
void ModSettings_Save(const ModSettingList* list);
void ModSettings_Format(const ModSetting* s, char* out, size_t cap);
/* Passo do valor (dir -1/+1), com limites; string gira nas opcoes. */
void ModSettings_Step(ModSetting* s, int dir);

/* Valor salvo pelo jogador (NULL = usar o padrao). Arquivo em cache ate o proximo Save. */
yyjson_val* ModSettings_Saved(const char* modName, const char* save);

#endif
