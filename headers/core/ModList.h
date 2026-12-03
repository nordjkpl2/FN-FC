#pragma once
#ifndef MODLIST_H
#define MODLIST_H

#include <stdbool.h>
#include <stddef.h>

/* Lista dos mods em assets/mods (uma pasta = um mod; o layout direto vale 1 mod "(direto)").
 * Ordem e ativos ficam em assets/mods/modsList.txt (formato da Psych: "nome|1" por linha,
 * o 1o tem prioridade). Ativos tambem em gameDisabledMods (GameData), sincronizado na varredura.
 * A varredura e preguicosa (1a chamada) e so le pastas + pack.json (runsGlobally). */

#define MOD_LIST_MAX 256

void        ModList_Rescan(void);
int         ModList_Count(void);
const char* ModList_Root(int index);          /* ex.: "assets/mods/MeuMod" */
const char* ModList_Name(int index);          /* nome da pasta ("(direto)" no layout direto) */
bool        ModList_Enabled(int index);
bool        ModList_Global(int index);        /* pack.json "runsGlobally" */

/* Liga/desliga e reordena (0 = maior prioridade). Gravam modsList.txt na hora;
 * o save (gameDisabledMods) fica para o proximo GameData_Flush. */
void        ModList_SetEnabled(int index, bool enabled);
void        ModList_Move(int from, int to);

/* Nome do mod de uma raiz (assets/mods/X -> "X"; assets/mods -> "(direto)"). */
const char* ModList_NameOfRoot(const char* root);
/* Raiz de mod ativa? Raiz desconhecida conta como ativa. */
bool        ModList_RootEnabled(const char* root);

/* Raiz do 1o mod ATIVO que tem o personagem (animset, xml ou json). false = nenhum. */
bool        ModList_FindCharacterRoot(const char* name, char* out, size_t capacity);

/* <mod>/<relative> nos mods ativos com runsGlobally, em ordem; pula skipRoot (mod da musica). */
bool        ModList_FindGlobal(const char* skipRoot, const char* relative, char* out, size_t capacity);

#endif
