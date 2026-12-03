/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenuInternal.h - tipos, constantes e funcoes compartilhadas pelos modulos do menu de opcoes
 * (OptionsMenu.c, OptionsMenuValues.c, OptionsMenuScreens.c, OptionsMenuIcons.c).
 */
#pragma once
#ifndef OPTIONSMENUINTERNAL_H
#define OPTIONSMENUINTERNAL_H

#include "raylib.h"
#include "threads/cpu/Jobs.h"
#include "ui/SearchBox.h"
#include <stdbool.h>
#include <stddef.h>

#define SCREEN_H 720.0f

// Lista (dentro do card): linhas de altura fixa, rolagem suave.
#define SCROLL_LERP_SPEED 12.0f
#define WHEEL_ROWS_PER_NOTCH 1 // linhas puladas a cada clique da roda do mouse
#define ROW_FONT_SIZE 41       // so para centralizar os icones das linhas (ROW_ICON_DY)
#define TEXT_SHADOW 2          // sombra curta do texto e dos icones
#define TEXT_SPACING 0.2f

// Layout (1 tela): card com a lista inteira a esquerda, coluna de icones das secoes a direita (abaixo da lupa), dica embaixo.
#define OPT_MARGIN_X 20.0f
#define OPT_CARD ((Rectangle) {20.0f, 14.0f, 1192.0f, 648.0f})
#define OPT_LIST_PAD 8.0f        // margem de cima/baixo da lista dentro do card
#define OPT_ROW_H 50.0f
#define OPT_LABEL_X 150.0f       // texto da linha (local ao card); a coluna antes dela e dos icones
#define OPT_VALUE_R 1160.0f      // borda direita do valor (local ao card)
#define OPT_SELECTOR_W 250.0f    // largura do seletor "< valor >"
#define OPT_HINT_Y 670.0f
#define OPT_HINT_H 38.0f
#define OPT_RAIL_CX 1244.0f      // coluna de icones das secoes (centro x = centro da lupa)
#define OPT_RAIL_Y 66.0f
#define OPT_RAIL_SIZE 40.0f
#define OPT_RAIL_GAP 8.0f

// Icone de TV ao lado das opcoes de Window (Framerate ate V-SYNC); o texto dessas linhas recua para caber.
#define TV_X 46.0f
#define TV_W 50.0f
#define TV_H 34.0f
#define TV_STROKE 5.0f

// Coracao com adaga cravada ao lado de "Health Drain" (esquerda da linha).
#define HEALTH_ICON_CX 58.0f
#define HEALTH_HEART_R 11.0f

// Uma seta a esquerda de Scheme, Scroll Style e Ghost Tapping.
#define KEY_ARROW_CX 58.0f
#define KEY_ARROW_HALF 11.0f

// Icones extras (todos na mesma coluna esquerda das linhas).
#define EXTRA_ICON_CX 58.0f
#define STRETCH_HALF 20.0f     // meia largura do icone de Stretch (cantos)
#define TEXT_ICON_HALF 14.0f   // meia altura da caixa com o "T"
#define BOP_ICON_R 7.0f        // raio de cada bolinha do Bopping
#define KEYMON_BOX 15.0f        // lado de cada tecla no icone do Keys Monitor
#define KEYMON_BOX_GAP 4.0f     // espaco entre as teclas
#define KEYBOARD_W 54.0f        // icone de teclado (Scheme)
#define KEYBOARD_H 36.0f
#define ICON_PANEL_W 132.0f     // painel preto atras das notas (Strumline Background)
#define ICON_PANEL_H 40.0f
#define ICON_PANEL_ALPHA 170    // mesma ideia da faixa preta do gameplay
#define HIDDEN_ICON_SCALE 0.16f // tamanho da nota no icone de Hidden Notes
#define HIDDEN_ICON_PERIOD 3.0f // segundos para cada nota subir e sumir
#define MOUSE_ICON_W 22.0f     // mouse do Beat Zoom (UI / Game)
#define MOUSE_ICON_H 34.0f
#define MOUSE_ICON_STROKE 4.0f
#define MONITOR_ICON_W 40.0f    // monitor do V-SYNC (mesma coluna do icone de TV)
#define MONITOR_ICON_H 26.0f
#define TREE_NODE_R 4.0f        // icone de arvore (Threads)
#define TREE_STROKE 3.0f
#define FACE_ICON_R 16.0f       // rosto triste (Losing Icon)
#define ROBOT_ICON_W 30.0f      // robo (Botplay)
#define ROBOT_ICON_H 22.0f
// Centro vertical dos icones de linha (um pouco abaixo do centro da caixa, para ficar na altura do texto).
#define ROW_ICON_DY 3.0f

// Aba Musica: Auto passa para a proxima faixa quando a atual termina (so com o menu aberto).
#define MUSIC_SLOTS 65 // 64 faixas + Auto

/* Lupa (so o icone; o campo abre ao clicar). */
#define SEARCH_X 940.0f
#define SEARCH_Y 14.0f
#define SEARCH_W 320.0f
#define SEARCH_H 40.0f

#define THREADS_MAX JOBS_MAX_THREADS

// Paleta unica do menu de opcoes (titulos, selecao, dicas).
#define OPT_ACCENT ((Color) {255, 64, 150, 255})         // rosa principal (mesmo do titulo)
#define OPT_ACCENT2 ((Color) {80, 200, 255, 255})        // ciano: valores
#define OPT_ACCENT_TEXT ((Color) {255, 190, 222, 255})   // texto de dica
#define OPT_ACCENT_DIM ((Color) {255, 64, 150, 150})     // borda suave
#define OPT_INK ((Color) {22, 10, 30, 255})              // texto escuro sobre o acento
#define OPT_PANEL ((Color) {10, 8, 20, 200})             // painel escuro atras de textos
#define OPT_PANEL_SEL ((Color) {255, 255, 255, 26})      // fundo da linha selecionada

typedef enum {
    OPTION_VALUE_INT,
    OPTION_VALUE_FLOAT,
    OPTION_VALUE_BOOL,
    OPTION_VALUE_LIST,
    OPTION_VALUE_HEADER,
    OPTION_VALUE_LABEL, // texto estatico: so mostra o text, nao seleciona nem tem valor
    OPTION_VALUE_ACTION // acao: ENTER executa (sem valor)
} OptionValueType;

typedef struct {
    char* text;
    OptionValueType type;

    const char** options; // nomes, quando type == LIST
    float value, min, max, step, altStep;
    char active; // inativa = vermelha e pulada na navegacao

    char cachedText[96]; // texto pronto: nao formata a cada frame
    bool dirty;

    int header;     // indice do cabecalho (aba) a que a opcao pertence
} Option;

typedef enum {
    OPTION_HEADER_WINDOW,
    OPTION_FPS,
    OPTION_UNCAPPED_FPS,
    OPTION_SHOW_FPS,
    OPTION_SHOW_MEMORY,
    OPTION_VSYNC,
    OPTION_THREADS,
    OPTION_HEADER_RENDER,
    OPTION_SHADERS,
    OPTION_STREAM_JSON,
    OPTION_HEADER_GAMEPLAY,
    OPTION_KEYBOARD_SCHEME,
    OPTION_SCROLL_STYLE,
    OPTION_GHOST,
    OPTION_HITSOUND,
    OPTION_HEALTH_DRAIN_PLAY,
    OPTION_HEADER_VISUAL,
    OPTION_ENGINE_MARK,
    OPTION_ENGINE_MARK_POSITION,
    OPTION_SCORE_LABEL,
    OPTION_SHOW_SCORE,
    OPTION_SCORE_POSITION,
    OPTION_SHOW_ACCURACY,
    OPTION_TIME_POSITION,
    OPTION_TIME_STYLE,
    OPTION_TIME_TEXT,
    OPTION_ICONS_LABEL,
    OPTION_BOPPING_ICONS,
    OPTION_LOSE_ICON,
    OPTION_ZOOM_LABEL,
    OPTION_ZOOMFACTOR_UI,
    OPTION_ZOOMFACTOR_GAME,
    OPTION_NOTES_LABEL,
    OPTION_NOTE_STYLE,
    OPTION_NOTE_SPLASH,
    OPTION_STRUM_BG,
    OPTION_STRUM_MOBILE,
    OPTION_HIDDEN_NOTES,
    OPTION_NOTE_COLORS,
    OPTION_HEADER_OTHER,
    OPTION_FILL_SCREEN,
    OPTION_BOTPLAY,
    OPTION_HITSOUND_BOTPLAY,
    OPTION_HEALTH_DRAIN_BOTPLAY,
    OPTION_GAMEPLAY_EXTRA,
    OPTION_CHART_INFO,
    OPTION_WARNS,
    OPTION_HEADER_MUSIC,
    OPTION_MENU_MUSIC,
    OPTION_RESET_CONFIG,
    OPTION_COUNT
} OptionOrder;

/* Estado compartilhado. Definido em OptionsMenuValues.c (opcoes) ou OptionsMenu.c (cena). */
extern Option options[OPTION_COUNT];
extern int currentOption;
extern int autoTrack;
extern int limitedThreads;
extern bool layoutDirty;
extern bool bakeDirty;     /* texturas cacheadas (lista, abas, dica) precisam ser refeitas */
extern SearchBox search;
extern bool capturing;
extern bool threadsScreen;
extern bool noteColorScreen;

/* OptionsMenuValues.c */
int AutoThreads(void);
void Options_LoadValues(void);
void Option_RebuildText(Option* o);
bool MusicAutoOn(void);
void RefreshAutoLabel(void);
void ApplyNumValue(void);
void ApplyBoolValue(void);
bool Option_IsVisible(int i);
bool Option_IsSelectable(int i);
int Option_VisualIndex(int index);
void MoveSelection(int dir);
bool Option_Filtering(void);      /* lupa com texto: a lista mostra so os resultados */
void Section_Step(int dir);       /* secao anterior/proxima (com volta), na 1a opcao dela */
void Section_Enter(int header);   /* foco na 1a opcao da secao */
void Options_ResetToDefault(void);

/* OptionsMenuScreens.c: visual comum das sub-telas (Gameplay Extra, Threads, Custom Keys, Warns, Note Colors).
 * Cabecalho no topo, card central com as linhas e rodape com as teclas em "keycaps". */
#define UI_CARD ((Rectangle) {100.0f, 124.0f, 1080.0f, 500.0f})
#define UI_LABEL_X 150.0f   /* texto das linhas dentro do card */
#define UI_VALUE_R 1150.0f  /* borda direita dos valores */
#define UI_ROW_H 56.0f      /* passo entre linhas (a faixa de selecao tem UI_ROW_H - 6) */
#define UI_FOOT_X 100.0f
#define UI_FOOT_CY 668.0f
#define UI_DIM ((Color) {200, 200, 200, 255})        /* texto nao selecionado */
#define UI_OK ((Color) {120, 225, 140, 255})         /* confirmado */
float OptUi_Backdrop(const char* title);             /* escurece + cabecalho; devolve o x do fim do titulo */
void OptUi_Card(Rectangle r);
void OptUi_Section(float y, const char* text, Color dot);
void OptUi_Row(float y, bool selected, bool dim, const char* label, Color labelColor);
void OptUi_Toggle(float right, float cy, bool on);
void OptUi_Arrow(float cx, float cy, int dir, Color color); /* "<" (dir -1) ou ">" (dir 1) */
float OptUi_KeycapWidth(const char* text, float size);
float OptUi_Keycap(float x, float cy, const char* text, float size, Color edge, Color ink);
void OptUi_Footer(float x, float cy, const char* const* pairs, int count); /* pares tecla, acao */
void OptUi_Message(const char* text);                /* aviso vermelho, a direita do rodape */
float OptUi_Pulse(void);                             /* 0..1, o mesmo brilho da selecao */

void Options_KeyName(int key, char* out, size_t size); /* nome curto da tecla (A, SPACE, LEFT...) */
void Capture_Begin(void);
void Capture_Update(void);
void Capture_Draw(void);
void ThreadsScreen_Begin(void);
void ThreadsScreen_Update(void);
void ThreadsScreen_Draw(void);
/* OptionsMenuWarns.c */
extern bool warnsScreen;   /* tela de avisos aberta */
void WarnsScreen_Begin(void);
void WarnsScreen_Update(void);
void WarnsScreen_Draw(void);
/* OptionsMenuNoteColors.c */
void NoteColorScreen_Begin(void);
void NoteColorScreen_Update(void);
void NoteColorScreen_Draw(void);
void NoteColorScreen_Destroy(void);
void NoteColors_DrawLanePreview(int lane, float cx, float cy, float scale);  /* nota + receptor reais da skin */
void NoteColors_ReleaseFx(void);
void NoteColors_DrawNoteIcon(int lane, float cx, float cy, float scale);   /* so a nota (com a cor da coluna) */
/* OptionsMenuGameplayExtra.c: tela Gameplay Extra (Co-Op e Play as) */
extern bool gameplayExtraScreen;
void GameplayExtra_Begin(void);
void GameplayExtra_Update(void);
void GameplayExtra_Draw(void);

/* OptionsMenuIcons.c */
void DrawOptionText(const char* text, float x, float y, int fontSize, Color fill, Color shadow);
void DrawCategoryIcon(int header, float cx, float cy, float s, Color color); /* icone da aba (s = meia largura) */
void DrawTvIcon(float rowY, Color fill, Color shadow);
void DrawHealthIcons(float rowY, Color fill, Color shadow);
void DrawKeyArrow(float rowY, Color fill, Color shadow);
void DrawExtraIcon(int i, float rowY, Color fill, Color shadow);
void DrawNotesLabelIcon(float x, float cy); /* icone de notas ao lado do rotulo "Notes" */

#endif
