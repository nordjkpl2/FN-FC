/*
 * MenuTheme.h - paleta e nome do jogo, compartilhados por todos os menus (tema "buraco negro":
 * vazio quase preto, acento magenta, ciano e violeta do disco de acrecao).
 */
#pragma once
#ifndef MENUTHEME_H
#define MENUTHEME_H

#include "raylib.h"

#define GAME_NAME "CENGINE"
#define GAME_TAGLINE "RHYTHM ENGINE"

#define THEME_VOID ((Color) {6, 5, 14, 255})            // fundo
#define THEME_PANEL ((Color) {12, 10, 26, 214})         // paineis de vidro escuro
#define THEME_PANEL_HI ((Color) {34, 24, 58, 240})      // painel selecionado
#define THEME_EDGE ((Color) {120, 100, 200, 120})       // borda dos paineis
#define THEME_ACCENT ((Color) {255, 64, 150, 255})      // magenta (mesmo do menu de opcoes)
#define THEME_ACCENT2 ((Color) {80, 200, 255, 255})     // ciano
#define THEME_VIOLET ((Color) {140, 90, 255, 255})
#define THEME_HOT ((Color) {255, 214, 232, 255})        // branco quente do anel de fotons
#define THEME_TEXT ((Color) {238, 236, 255, 255})
#define THEME_MUTED ((Color) {150, 144, 182, 255})
#define THEME_GOOD ((Color) {110, 230, 170, 255})
#define THEME_DANGER ((Color) {255, 96, 120, 255})
#define THEME_SHADOW ((Color) {0, 0, 0, 130})

// Dificuldades (easy, normal, hard).
#define THEME_DIFF_EASY ((Color) {110, 230, 170, 255})
#define THEME_DIFF_NORMAL ((Color) {80, 200, 255, 255})
#define THEME_DIFF_HARD ((Color) {255, 64, 150, 255})

#endif
