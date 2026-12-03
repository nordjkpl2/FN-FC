/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * ModsMenu.h - menu de Mods (estilo Psych) dentro do hub de modding: ligar/desligar,
 * ordem de prioridade, runsGlobally e opcoes do mod (data/settings.json -> getModSetting).
 */
#pragma once
#ifndef MODSMENU_H
#define MODSMENU_H

void ModsMenu_Enter(void);
char ModsMenu_Update(void); /* 1 = sair (ESC) */
void ModsMenu_Draw(void);
void ModsMenu_Leave(void);  /* grava save/opcoes alterados e solta o icone */

#endif
