/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* Chart Editor: gravacao do chart em streaming (no .json aberto; novo = <pasta>.json). */
#pragma once
#ifndef EDITOR_CHART_SAVE_H
#define EDITOR_CHART_SAVE_H

#include "scenes/modding/charteditor/model/EditorTypes.h"

char EdChart_Save(EdChart* c);           /* formatado (uma nota por linha); define c->file se for novo */
char EdChart_SaveCompressed(EdChart* c); /* minificado, campos padrao omitidos */
/* Grava os eventos: no chart (Psych "events") ou no events.json, se a pasta ja tiver um ou o chart for .song. */
char EdChart_SaveEvents(EdChart* c);
char EdChart_SaveBinary(const EdChart* c);     /* data.song binario na pasta da musica (formato legado) */

#endif
