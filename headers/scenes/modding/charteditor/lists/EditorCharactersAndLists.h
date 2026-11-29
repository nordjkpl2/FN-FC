/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* Chart Editor: listas de personagens, stages e noteskins (varredura de pastas) e as caixas ligadas a elas. */
#pragma once
#ifndef EDITOR_CHARACTERS_AND_LISTS_H
#define EDITOR_CHARACTERS_AND_LISTS_H

#include "std.h"
#include "Render.h"
#include "data/song/Song.h"
#include "scenes/modding/charteditor/io/EditorDataAndIO.h"
#include "scenes/modding/charteditor/grid/EditorTimeline.h"
#include "scenes/modding/charteditor/audio/EditorAudio.h"
#include "scenes/modding/charteditor/ui/EditorWidgets.h"
#include "scenes/modding/charteditor/grid/EditorGrid.h"

// lista de cantores (artes que existem): pro seletor Boyfriend/Opponent
#define NAME_LIST_MAX 1024  /* mods grandes tem centenas de personagens */

extern SongEntry* pickerSongs;
extern int pickerCount;
void EdModRoot(const char* songDir, char out[256]);
char CharacterAssetForSong_Exists(const char* name, const char* songDir);
char GirlfriendAsset_Exists(const char* name, const char* songDir);
char StageFileForSong_Exists(const char* name, const char* songDir);
char StageAsset_Exists(const char* name);
void StageList_Invalidate(void); /* chamar quando pickerSongs mudar */
#define SKIN_LIST_MAX 128
extern TxtBox skinBox;
/* Listas sob demanda: abrir a musica so as marca como velhas; o scan roda na 1a vez que o dropdown abre. */
void Lists_Invalidate(void);
int Lists_Get(int dropId, char (**names)[SONG_NAME_MAX]);   /* garante a lista e devolve a quantidade */
void Editor_ApplyNoteSkin(const char* name, const char* songDir);
extern TxtBox p1Box;
extern TxtBox p2Box;
extern TxtBox gfBox;
extern TxtBox stageBox;

#endif
