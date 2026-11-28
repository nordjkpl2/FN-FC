/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateChartInfo.h - Chart Debug Info (Options > Other): no canto superior direito, notas e NPS
 * (notas por segundo) do BF e do oponente, "atual (max)". Conta pelo tempo do chart, nao pelos acertos.
 */
#pragma once
#ifndef PLAYSTATE_CHART_INFO_H
#define PLAYSTATE_CHART_INFO_H

#include "data/song/Song.h"

/* Copia os tempos das notas e calcula total e NPS maximo de cada lado. So com gameOptions.chartInfo.
   Chamar antes de PlayStateNoteSpawn_Load (que assume o stream e libera as notas da secao). */
void PlayStateChartInfo_Load(const Song* song);
void PlayStateChartInfo_Unload(void);

/* No Update (rasteriza em textura quando o texto muda). Tempo voltando (restart/seek) reconta. */
void PlayStateChartInfo_Refresh(float songTime);
/* Blit no canto superior direito, sem camera. */
void PlayStateChartInfo_Draw(void);

#endif /* PLAYSTATE_CHART_INFO_H */
