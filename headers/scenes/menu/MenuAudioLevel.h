/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * MenuAudioLevel.h - pico do audio mixado (lido na thread de audio) para efeitos que reagem a musica.
 */
#pragma once
#ifndef MENUAUDIOLEVEL_H
#define MENUAUDIOLEVEL_H

void MenuAudioLevel_Begin(void);  /* zera e liga o processador do mix */
float MenuAudioLevel_Take(void);  /* maior pico desde a ultima leitura (0..1+), e zera */
void MenuAudioLevel_End(void);

#endif
