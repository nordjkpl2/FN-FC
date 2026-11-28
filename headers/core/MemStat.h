/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* MemStat - memoria do processo: RAM em uso agora (working set / RSS) e o pico. */
#pragma once
#ifndef CORE_MEMSTAT_H
#define CORE_MEMSTAT_H

#include <stdbool.h>
#include <stddef.h>

/* Bytes na RAM agora e o maior valor ja visto. false se o sistema nao informa.
   Barato (1 chamada ao sistema), mas quem desenha deve chamar poucas vezes por segundo. */
bool MemStat_Read(size_t *current, size_t *peak);

#endif
