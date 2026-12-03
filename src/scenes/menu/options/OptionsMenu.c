/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenu.c - menu de opcoes (cena): ciclo de vida, entrada e desenho.
 * Layout (1 tela): card largo com a lista inteira (os cabecalhos viram divisores), coluna de icones
 * das secoes a direita abaixo da lupa, dica no rodape. Os valores ficam em GameData; a logica esta em OptionsMenuValues.c,
 * OptionsMenuScreens.c e OptionsMenuIcons.c.
 *
 * Desenho com cache: as linhas do card vao para uma RenderTexture, refeita so quando algo muda
 * (bakeDirty ou opcao selecionada). O scroll so muda o recorte; selecao e chips sao ao vivo.
 */
#include "scenes/api/FontLoader.h"
#include "scenes/menu/MenuBackground.h"
#include "scenes/menu/MenuState.h"
#include "scenes/menu/options/OptionsMenu.h"
#include "scenes/menu/options/OptionsMenuInternal.h"
#include "Game.h"
#include "GameData.h"
#include "raymath.h"
#include "rlgl.h"
#include "ui/SearchBox.h"
#include "scenes/menu/MenuMusic.h"
#include "rendering/TextMeasure.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static float scrollOffset; // primeira linha visivel do card (suavizada, em linhas)
bool bakeDirty = true;
static Camera2D cam;
static RayGraphicObject bg;

static RenderTexture2D listTex;
static int listRows;              // linhas na textura
static int bakedOption = -1;      // opcao selecionada na ultima montagem

// Secoes: coluna de icones a direita, abaixo da lupa (so icones; o nome aparece no hover).
#define MAX_SECTIONS 16
static int chipHeader[MAX_SECTIONS];
static int chipCount;
static float chipGlowY;   // quadrado do icone ativo (desliza entre icones)

/* Reset pede confirmacao: o primeiro ENTER arma, o segundo executa. Mover a selecao desarma. */
static bool resetArmed;

#define VIEW_TOP (OPT_CARD.y + OPT_LIST_PAD)
#define VIEW_H (OPT_CARD.height - 2.0f * OPT_LIST_PAD)
#define VIEW_ROWS (VIEW_H / OPT_ROW_H)
#define ARROW_HIT 44.0f   // largura clicavel de cada seta do seletor

static void OptionsMenu_Create([[maybe_unused]] RayScene* scene) {
    Render_DefaultRGT(&bg);
    bg.objType = RGT_IMAGE;
    bg.image = MenuBackground_Get();
    Render_DefaultCamera(&cam);

    SearchBox_Init(&search, (Rectangle) {SEARCH_X, SEARCH_Y, SEARCH_W, SEARCH_H});
    SearchBox_SetCompact(&search, true);

    Options_LoadValues();

    bakeDirty = true;
    bakedOption = -1;
    scrollOffset = 0.0f;
    resetArmed = false;

    chipCount = 0;
    for (int i = 0; i < OPTION_COUNT && chipCount < MAX_SECTIONS; i++)
        if (options[i].type == OPTION_VALUE_HEADER) chipHeader[chipCount++] = i;

    if (!Option_IsSelectable(currentOption))
        MoveSelection(1);
    chipGlowY = -1.0f;   // primeiro frame: quadrado ja no lugar
}

/* Uma opcao de lista com um so valor (ex.: Note Colors "Edit") funciona como botao. */
static bool IsButton(const Option* o) {
    return o->type == OPTION_VALUE_ACTION || (o->type == OPTION_VALUE_LIST && o->max <= o->min);
}

/* Acao de ENTER/clique na opcao atual: liga/desliga ou abre a tela da opcao. */
static void ActivateCurrent(void) {
    Option* cur = options + currentOption;

    if (currentOption == OPTION_GAMEPLAY_EXTRA) { GameplayExtra_Begin(); return; }
    if (currentOption == OPTION_WARNS) { WarnsScreen_Begin(); return; }

    if (cur->type == OPTION_VALUE_ACTION) {
        if (!resetArmed) { resetArmed = true; bakeDirty = true; return; }
        resetArmed = false;
        Options_ResetToDefault();
    }
    else if (cur->type == OPTION_VALUE_BOOL) {
        cur->value = !cur->value;
        ApplyBoolValue();
    }
    else if (currentOption == OPTION_KEYBOARD_SCHEME && (int)cur->value == SCHEME_CUSTOM)
        Capture_Begin();
    else if (currentOption == OPTION_THREADS && (int)cur->value == 1)
        ThreadsScreen_Begin();
    else if (currentOption == OPTION_NOTE_COLORS)
        NoteColorScreen_Begin();
}

/* Muda o valor da opcao atual (setas ou clique nas setas do seletor). Booleana: liga/desliga. */
static void StepCurrent(int dir) {
    Option* cur = options + currentOption;
    if (cur->type == OPTION_VALUE_BOOL) {
        cur->value = !cur->value;
        ApplyBoolValue();
        return;
    }
    if (cur->type == OPTION_VALUE_HEADER || IsButton(cur)) return;
    const float step = IsKeyDown(KEY_LEFT_ALT) ? cur->altStep : cur->step;
    cur->value += (float)dir * step;
    ApplyNumValue();
}

/* ------------------------------------------------------------------ */
/* Geometria                                                           */
/* ------------------------------------------------------------------ */

static float ChipY(int n) {
    return OPT_RAIL_Y + (float)n * (OPT_RAIL_SIZE + OPT_RAIL_GAP);
}

static Rectangle ChipRect(int n) {
    return (Rectangle) {OPT_RAIL_CX - OPT_RAIL_SIZE * 0.5f, ChipY(n), OPT_RAIL_SIZE, OPT_RAIL_SIZE};
}

/* Y da primeira linha da lista na tela (arredondado: selecao e lista usam o mesmo pixel). */
static float ListTop(void) {
    return roundf(VIEW_TOP - scrollOffset * OPT_ROW_H);
}

/* Primeira linha visivel desejada: a selecao fica perto do meio e a lista nao passa do fim. */
static float ScrollTarget(void) {
    const float maxTop = fmaxf(0.0f, (float)listRows - VIEW_ROWS);
    return Clamp((float)Option_VisualIndex(currentOption) - VIEW_ROWS * 0.5f + 0.5f, 0.0f, maxTop);
}

/* Secao (cabecalho) do chip sob o ponto m, ou -1. */
static int ChipAtPoint(Vector2 m) {
    for (int n = 0; n < chipCount; n++)
        if (CheckCollisionPointRec(m, ChipRect(n))) return chipHeader[n];
    return -1;
}

/* Opcao do card sob o ponto m, ou -1. */
static int RowAtPoint(Vector2 m) {
    if (m.x < OPT_CARD.x || m.x >= OPT_CARD.x + OPT_CARD.width) return -1;
    if (m.y < VIEW_TOP || m.y >= VIEW_TOP + VIEW_H) return -1;
    const int row = (int)floorf((m.y - ListTop()) / OPT_ROW_H);
    for (int i = 0; i < OPTION_COUNT; i++)
        if (Option_IsVisible(i) && Option_VisualIndex(i) == row) return i;
    return -1;
}

/* ------------------------------------------------------------------ */
/* Entrada                                                             */
/* ------------------------------------------------------------------ */

/* Algo que pode mudar o desenho: tecla ou clique. Mudancas de valor passam por Option_RebuildText/Layout_Refresh. */
static bool InputThisFrame(void) {
    return IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT)
        || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_S) || IsKeyPressed(KEY_D)
        || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)
        || IsKeyPressed(KEY_TAB) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || GetMouseWheelMove() != 0.0f;
}

/* Codigo secreto: baixo, direita, baixo, direita, cima, esquerda mostra/esconde o nome e a versao
 * da engine no canto. Fica ligado ate fechar o jogo (static do arquivo, sobrevive a troca de cena). */
static const int secretCode[] = {KEY_DOWN, KEY_RIGHT, KEY_DOWN, KEY_RIGHT, KEY_UP, KEY_LEFT};
#define SECRET_LEN ((int)(sizeof(secretCode) / sizeof(secretCode[0])))
static int secretStep;
static bool engineMarkOn;
static float engineMarkT;   // 0..1: fade/slide de entrada

static void SecretCode_Update(void) {
    static const int arrows[4] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};
    int key = -1;
    for (int k = 0; k < 4; k++)
        if (IsKeyPressed(arrows[k])) key = arrows[k];
    if (key < 0) return;

    if (key == secretCode[secretStep]) secretStep++;
    else secretStep = key == secretCode[0] ? 1 : 0;

    if (secretStep == SECRET_LEN) {
        secretStep = 0;
        engineMarkOn = !engineMarkOn;
    }
}

static void LeaveMenu(void) {
    if (MusicAutoOn()) MenuMusic_RestoreSaved();   // Auto nao fica tocando fora da aba
    GameData_Flush();
    MenuState_SetScene();
}

/* Clique: chip pula para a secao; no card seleciona a linha, e as setas do seletor mudam o valor. */
static void HandleClick(Vector2 m) {
    if (!Option_Filtering()) {
        const int header = ChipAtPoint(m);
        if (header >= 0) { Section_Enter(header); return; }
    }

    const int row = RowAtPoint(m);
    if (row < 0 || !Option_IsSelectable(row)) return;
    currentOption = row;

    const Option* o = options + row;
    const float localX = m.x - OPT_CARD.x;
    const bool selector = o->type == OPTION_VALUE_INT || o->type == OPTION_VALUE_FLOAT || (o->type == OPTION_VALUE_LIST && !IsButton(o));
    if (selector && localX >= OPT_VALUE_R - OPT_SELECTOR_W && localX < OPT_VALUE_R - OPT_SELECTOR_W + ARROW_HIT) StepCurrent(-1);
    else if (selector && localX >= OPT_VALUE_R - ARROW_HIT && localX < OPT_VALUE_R) StepCurrent(1);
    else ActivateCurrent();
}

static void OptionsMenu_UpdateInput(void) {
    if (InputThisFrame()) bakeDirty = true;

    if (capturing) { Capture_Update(); return; }
    if (threadsScreen) { ThreadsScreen_Update(); return; }
    if (noteColorScreen) { NoteColorScreen_Update(); return; }
    if (gameplayExtraScreen) { GameplayExtra_Update(); return; }
    if (warnsScreen) { WarnsScreen_Update(); return; }

    // Lupa: le o clique nela e, com o campo aberto, o teclado (Esc/Backspace nao saem da cena).
    const bool typing = SearchBox_Focused(&search);
    if (SearchBox_Update(&search)) {
        layoutDirty = true;               // filtro mudou: refaz o layout
        if (!Option_IsSelectable(currentOption))
            MoveSelection(1);             // garante uma linha selecionavel
    }
    if (typing || SearchBox_Focused(&search))
        return;

    SecretCode_Update();

    // Auto: so avanca quando a faixa atual acaba (stream sem loop).
    if (MusicAutoOn() && MenuMusic_Count() > 0 && RayGame_MusicFinished()) {
        autoTrack = (autoTrack + 1) % MenuMusic_Count();
        MenuMusic_Play(autoTrack, 0);
        RefreshAutoLabel();
    }

    scrollOffset = Lerp(scrollOffset, ScrollTarget(), fminf(1.0f, RayGame_DeltaTime() * SCROLL_LERP_SPEED));
    if (currentOption != OPTION_RESET_CONFIG && resetArmed) { resetArmed = false; bakeDirty = true; }

    if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)) {
        LeaveMenu();
        return;
    }

    // TAB / Shift+TAB: proxima/anterior secao.
    if (IsKeyPressed(KEY_TAB) && !Option_Filtering()) {
        Section_Step(IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? -1 : 1);
        return;
    }

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) MoveSelection(1);
    else if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) MoveSelection(-1);

    // Roda do mouse: acumula o movimento (touchpad manda fracoes) e pula varias linhas por clique.
    {
        static float wheelAcc;
        wheelAcc += GetMouseWheelMove();
        while (wheelAcc >= 1.0f) {
            wheelAcc -= 1.0f;
            for (int k = 0; k < WHEEL_ROWS_PER_NOTCH; k++) MoveSelection(-1);
        }
        while (wheelAcc <= -1.0f) {
            wheelAcc += 1.0f;
            for (int k = 0; k < WHEEL_ROWS_PER_NOTCH; k++) MoveSelection(1);
        }
    }

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        HandleClick(RayGame_MouseWorld());
        return;
    }

    if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) ActivateCurrent();
    else if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) StepCurrent(-1);
    else if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) StepCurrent(1);
}

/* ------------------------------------------------------------------ */
/* Linhas do card (vao para a textura; coordenadas locais ao card)     */
/* ------------------------------------------------------------------ */

static Color WithAlpha(Color c, float a) {
    c.a = (unsigned char)((float)c.a * a);
    return c;
}

/* Interruptor ON/OFF alinhado pela direita em right. */
static void DrawSwitch(float right, float cy, bool on, float a) {
    const Rectangle track = {right - 62.0f, cy - 15.0f, 62.0f, 30.0f};
    DrawRectangleRounded(track, 1.0f, 12, WithAlpha(on ? OPT_ACCENT : (Color) {58, 54, 74, 255}, a));
    DrawCircleV((Vector2) {on ? track.x + track.width - 15.0f : track.x + 15.0f, cy}, 11.0f,
                WithAlpha(on ? WHITE : (Color) {180, 180, 192, 255}, a));
    const char* text = on ? "ON" : "OFF";
    const Vector2 ts = MeasureTextEx(mainFont, text, 22, 1.0f);
    DrawTextEx(mainFont, text, (Vector2) {track.x - 14.0f - ts.x, cy - ts.y * 0.5f}, 22, 1.0f,
               WithAlpha(on ? WHITE : (Color) {150, 150, 165, 255}, a));
}

/* Seletor "< valor >": caixa, setas (somem no limite), valor centrado e, embaixo, barra (numeros)
 * ou pontinhos (listas curtas) mostrando onde o valor esta. */
static void DrawSelector(const Option* o, float right, float cy, bool selected, float a) {
    const Rectangle box = {right - OPT_SELECTOR_W, cy - 20.0f, OPT_SELECTOR_W, 40.0f};
    DrawRectangleRounded(box, 0.5f, 8, WithAlpha((Color) {255, 255, 255, selected ? 20 : 10}, a));
    if (selected) DrawRectangleRoundedLinesEx(box, 0.5f, 8, 1.5f, WithAlpha(OPT_ACCENT_DIM, a));

    const Color arrow = WithAlpha(selected ? OPT_ACCENT : (Color) {255, 255, 255, 80}, a);
    if (o->value > o->min) OptUi_Arrow(box.x + 20.0f, cy - 2.0f, -1, arrow);
    if (o->value < o->max) OptUi_Arrow(right - 20.0f, cy - 2.0f, 1, arrow);

    // Texto longo (nome de faixa) encolhe para caber entre as setas.
    const float avail = OPT_SELECTOR_W - 76.0f;
    float size = 24.0f;
    Vector2 ts = MeasureTextEx(mainFont, o->cachedText, size, 1.0f);
    if (ts.x > avail) {
        size = fmaxf(14.0f, size * avail / ts.x);
        ts = MeasureTextEx(mainFont, o->cachedText, size, 1.0f);
    }
    DrawTextEx(mainFont, o->cachedText, (Vector2) {box.x + (box.width - ts.x) * 0.5f, cy - 3.0f - ts.y * 0.5f}, size, 1.0f,
               WithAlpha(selected ? WHITE : (Color) {215, 215, 228, 255}, a));

    const float span = o->max - o->min;
    if (span <= 0.0f) return;
    const float by = cy + 13.0f;
    if (o->type == OPTION_VALUE_LIST && span <= 11.0f) {
        const int count = (int)span + 1;
        const float x0 = box.x + box.width * 0.5f - (float)(count - 1) * 5.0f;
        for (int k = 0; k < count; k++)
            DrawCircleV((Vector2) {x0 + (float)k * 10.0f, by}, 2.5f,
                        WithAlpha(k == (int)(o->value - o->min) ? OPT_ACCENT2 : (Color) {255, 255, 255, 50}, a));
    } else {
        const float x0 = box.x + 40.0f, w = box.width - 80.0f;
        DrawRectangleRec((Rectangle) {x0, by - 1.0f, w, 3.0f}, WithAlpha((Color) {255, 255, 255, 40}, a));
        DrawRectangleRec((Rectangle) {x0, by - 1.0f, w * Clamp((o->value - o->min) / span, 0.0f, 1.0f), 3.0f}, WithAlpha(OPT_ACCENT2, a));
    }
}

/* Botao: texto opcional + seta ">" a direita. O Reset armado vira um aviso vermelho. */
static void DrawButtonValue(int i, float right, float cy, bool selected, float a) {
    const Option* o = options + i;
    const char* text = o->type == OPTION_VALUE_LIST ? o->cachedText : "";
    Color color = WithAlpha(selected ? WHITE : (Color) {200, 200, 215, 255}, a);
    if (i == OPTION_RESET_CONFIG && resetArmed) {
        text = "PRESS AGAIN";
        color = (Color) {255, 110, 100, 255};
    }
    OptUi_Arrow(right - 8.0f, cy, 1, WithAlpha(selected ? OPT_ACCENT : (Color) {255, 255, 255, 90}, a));
    if (text[0] == 0) return;
    const Vector2 ts = MeasureTextEx(mainFont, text, 22, 1.0f);
    DrawTextEx(mainFont, text, (Vector2) {right - 30.0f - ts.x, cy - ts.y * 0.5f}, 22, 1.0f, color);
}

/* Divisor. Cabecalho de secao: icone num quadrado com o acento, nome grande e linha que some.
 * Rotulo (Score, Zoom...): texto menor e espacado, recuado ate a coluna do texto das linhas. */
static void DrawDivider(int i, float y) {
    const Option* o = options + i;
    const float cy = y + OPT_ROW_H * 0.5f + 3.0f;

    if (o->type == OPTION_VALUE_HEADER) {
        const Rectangle badge = {24.0f, cy - 18.0f, 36.0f, 36.0f};
        DrawRectangleRounded(badge, 0.4f, 8, OPT_ACCENT);
        DrawCategoryIcon(i, badge.x + 18.0f, cy, 11.0f, OPT_INK);
        const float x = badge.x + badge.width + 16.0f;
        const Vector2 ts = MeasureTextEx(mainFont, o->text, 30, 3.0f);
        DrawTextEx(mainFont, o->text, (Vector2) {x + 2.0f, cy - ts.y * 0.5f + 2.0f}, 30, 3.0f, (Color) {0, 0, 0, 140});
        DrawTextEx(mainFont, o->text, (Vector2) {x, cy - ts.y * 0.5f}, 30, 3.0f, WHITE);
        const float lx = x + ts.x + 18.0f;
        DrawRectangleGradientH((int)lx, (int)cy, (int)(OPT_VALUE_R - lx), 2, Fade(OPT_ACCENT, 0.7f), Fade(OPT_ACCENT, 0.0f));
        return;
    }

    float x = OPT_LABEL_X - 40.0f;
    DrawRectangleRounded((Rectangle) {x, cy - 1.5f, 22.0f, 3.0f}, 1.0f, 4, OPT_ACCENT_DIM);
    x += 34.0f;
    const Vector2 ts = MeasureTextEx(mainFont, o->text, 20, 3.0f);
    DrawTextEx(mainFont, o->text, (Vector2) {x, cy - ts.y * 0.5f}, 20, 3.0f, OPT_ACCENT_TEXT);
    x += ts.x + 14.0f;
    if (i == OPTION_NOTES_LABEL) {
        DrawNotesLabelIcon(x + 6.0f, cy);
        x += 70.0f;
    }
    DrawRectangleGradientH((int)x, (int)cy, (int)(OPT_VALUE_R - x), 1, (Color) {255, 255, 255, 40}, (Color) {255, 255, 255, 0});
}

/* Uma linha da lista (sem a faixa de selecao) em y. */
static void DrawRow(int i, float y, bool selected) {
    const Option* o = options + i;

    if (o->type == OPTION_VALUE_HEADER || o->type == OPTION_VALUE_LABEL) {
        DrawDivider(i, y);
        return;
    }

    const float a = o->active ? 1.0f : 0.35f;
    const float cy = y + OPT_ROW_H * 0.5f;
    Color fill = selected ? WHITE : (Color) {205, 205, 218, 255};
    if (i == OPTION_RESET_CONFIG) fill = selected ? (Color) {255, 140, 130, 255} : (Color) {220, 120, 115, 255};
    fill = WithAlpha(fill, a);
    const Color shadow = WithAlpha((Color) {0, 0, 0, 140}, a);

    // Icones das linhas: centrados na altura da linha (eles contam com ROW_FONT_SIZE).
    const float iconY = cy - (ROW_FONT_SIZE * 0.5f + ROW_ICON_DY);
    if (i == OPTION_FPS) DrawTvIcon(iconY, fill, shadow);
    if (i == OPTION_HEALTH_DRAIN_PLAY || i == OPTION_HEALTH_DRAIN_BOTPLAY) DrawHealthIcons(iconY, fill, shadow);
    if (i == OPTION_GHOST) DrawKeyArrow(iconY, fill, shadow);
    DrawExtraIcon(i, iconY, fill, shadow);

    DrawOptionText(o->text, OPT_LABEL_X, cy - 15.0f, 30, fill, shadow);

    if (o->type == OPTION_VALUE_BOOL) DrawSwitch(OPT_VALUE_R, cy, o->value != 0.0f, a);
    else if (IsButton(o)) DrawButtonValue(i, OPT_VALUE_R, cy, selected, a);
    else DrawSelector(o, OPT_VALUE_R, cy, selected, a);
}

/* Ao gravar nas texturas o canal alfa vira "cobertura" e a cor fica premultiplicada; o blit usa
 * BLEND_ALPHA_PREMULTIPLY. Sem isso o alfa era aplicado duas vezes e as linhas apagadas sumiam. */
static void BakeBlendBegin(void) {
    rlSetBlendFactorsSeparate(0x0302, 0x0303, 1, 0x0303, 0x8006, 0x8006);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

/* Monta a textura da lista: so as linhas visiveis, empilhadas a partir do y = 0. */
static void BakeList(void) {
    listRows = 0;
    for (int i = 0; i < OPTION_COUNT; i++)
        if (Option_IsVisible(i)) listRows++;

    const int h = listRows > 0 ? (int)(listRows * OPT_ROW_H) : 1;
    if (listTex.id == 0 || listTex.texture.height != h) {
        if (listTex.id != 0) UnloadRenderTexture(listTex);
        listTex = LoadRenderTexture((int)OPT_CARD.width, h);
    }

    BeginTextureMode(listTex);
    ClearBackground(BLANK);
    BakeBlendBegin();
    for (int i = 0; i < OPTION_COUNT; i++) {
        if (!Option_IsVisible(i)) continue;
        DrawRow(i, (float)Option_VisualIndex(i) * OPT_ROW_H, currentOption == i);
    }
    EndBlendMode();
    EndTextureMode();
}

/* Antes de desenhar: refaz textos sujos e, se algo mudou, refaz a textura da lista. */
static void Caches_Refresh(void) {
    for (int i = 0; i < OPTION_COUNT; i++) {
        if (options[i].type == OPTION_VALUE_HEADER || options[i].type == OPTION_VALUE_LABEL) continue;
        if (options[i].dirty) Option_RebuildText(options + i);
    }

    if (bakeDirty || currentOption != bakedOption) {
        BakeList();
        bakeDirty = false;
        bakedOption = currentOption;
    }
}

/* ------------------------------------------------------------------ */
/* Desenho ao vivo                                                     */
/* ------------------------------------------------------------------ */

/* Coluna de icones das secoes. O quadrado com o acento desliza ate a secao da opcao atual e pulsa;
 * com a lupa todos ficam apagados. Mouse em cima: o nome da secao aparece a esquerda. */
static void DrawChips(void) {
    const bool filtering = Option_Filtering();
    const int open = options[currentOption].header;

    int active = -1;
    for (int n = 0; n < chipCount; n++)
        if (!filtering && chipHeader[n] == open) active = n;

    for (int n = 0; n < chipCount; n++) {
        const Rectangle r = ChipRect(n);
        DrawRectangleRounded(r, 0.35f, 8, OPT_PANEL);
        DrawRectangleRoundedLinesEx(r, 0.35f, 8, 1.5f, (Color) {255, 255, 255, 24});
    }

    // Quadrado ativo: segue o icone com lerp (anima a troca de secao).
    if (active >= 0) {
        const float t = fminf(1.0f, RayGame_DeltaTime() * 14.0f);
        if (chipGlowY < 0.0f) chipGlowY = ChipY(active);
        chipGlowY = Lerp(chipGlowY, ChipY(active), t);
        const Rectangle r = {OPT_RAIL_CX - OPT_RAIL_SIZE * 0.5f, chipGlowY, OPT_RAIL_SIZE, OPT_RAIL_SIZE};
        DrawRectangleRounded((Rectangle) {r.x - 3.0f, r.y - 3.0f, r.width + 6.0f, r.height + 6.0f}, 0.4f, 8,
                             Fade(OPT_ACCENT, (30.0f + 40.0f * OptUi_Pulse()) / 255.0f));
        DrawRectangleRounded(r, 0.35f, 8, OPT_ACCENT);
    }

    const Vector2 mouse = RayGame_MouseWorld();
    int hover = -1;
    for (int n = 0; n < chipCount; n++) {
        const Rectangle r = ChipRect(n);
        const bool on = n == active && fabsf(chipGlowY - ChipY(n)) < OPT_RAIL_SIZE * 0.5f;
        const Color icon = on ? OPT_INK : filtering ? (Color) {150, 150, 165, 120} : OPT_ACCENT;
        DrawCategoryIcon(chipHeader[n], OPT_RAIL_CX, r.y + r.height * 0.5f, 11.0f, icon);
        if (!filtering && CheckCollisionPointRec(mouse, r)) hover = n;
    }

    if (hover >= 0) {
        const char* name = options[chipHeader[hover]].text;
        const Vector2 ts = MeasureTextEx(mainFont, name, 22, 1.0f);
        const Rectangle r = ChipRect(hover);
        const Rectangle tip = {r.x - 12.0f - ts.x - 24.0f, r.y + 4.0f, ts.x + 24.0f, r.height - 8.0f};
        DrawRectangleRounded(tip, 0.5f, 8, (Color) {10, 8, 20, 235});
        DrawRectangleRoundedLinesEx(tip, 0.5f, 8, 1.5f, OPT_ACCENT_DIM);
        DrawTextEx(mainFont, name, (Vector2) {tip.x + 12.0f, tip.y + (tip.height - ts.y) * 0.5f}, 22, 1.0f, WHITE);
    }
}

/* Recorte [y, y + h) (local) da textura da lista, desenhado em (x, screenY). A RenderTexture e
 * de cabeca para baixo: a origem do recorte conta a partir de baixo. */
static void BlitListSlice(float y, float h, float screenY) {
    const float texH = (float)listTex.texture.height;
    const Rectangle src = {0.0f, texH - y - h, OPT_CARD.width, -h};
    DrawTextureRec(listTex.texture, src, (Vector2) {OPT_CARD.x, screenY}, WHITE);
}

static void DrawCardList(void) {
    OptUi_Card(OPT_CARD);

    const float top = ListTop();
    const float viewBottom = VIEW_TOP + VIEW_H;

    // Faixa da selecao (viva: pulsa), so se estiver dentro do card.
    if (Option_IsSelectable(currentOption)) {
        const float y = top + (float)Option_VisualIndex(currentOption) * OPT_ROW_H;
        if (y >= VIEW_TOP - 1.0f && y + OPT_ROW_H <= viewBottom + 1.0f) {
            const Rectangle r = {OPT_CARD.x + 12.0f, y + 3.0f, OPT_CARD.width - 24.0f, OPT_ROW_H - 6.0f};
            DrawRectangleRounded((Rectangle) {r.x - 3.0f, r.y - 3.0f, r.width + 6.0f, r.height + 6.0f}, 0.45f, 8,
                                 Fade(OPT_ACCENT, (18.0f + 26.0f * OptUi_Pulse()) / 255.0f));
            DrawRectangleRounded(r, 0.4f, 8, OPT_PANEL_SEL);
            DrawRectangleRounded((Rectangle) {r.x, r.y + 9.0f, 5.0f, r.height - 18.0f}, 1.0f, 4, OPT_ACCENT);
        }
    }

    // So o pedaco da lista que cabe no card.
    const float texH = (float)listTex.texture.height;
    const float y0 = fmaxf(0.0f, VIEW_TOP - top);
    const float y1 = fminf(texH, viewBottom - top);
    if (listRows > 0 && y1 > y0) {
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        BlitListSlice(y0, y1 - y0, top + y0);
        EndBlendMode();
    }

    // Barra de rolagem quando a lista nao cabe.
    if ((float)listRows > VIEW_ROWS) {
        const float trackX = OPT_CARD.x + OPT_CARD.width - 8.0f;
        const float thumbH = VIEW_H * VIEW_ROWS / (float)listRows;
        const float thumbY = VIEW_TOP + (VIEW_H - thumbH) * scrollOffset / ((float)listRows - VIEW_ROWS);
        DrawRectangleRounded((Rectangle) {trackX, VIEW_TOP, 3.0f, VIEW_H}, 1.0f, 4, (Color) {255, 255, 255, 20});
        DrawRectangleRounded((Rectangle) {trackX, thumbY, 3.0f, thumbH}, 1.0f, 4, Fade(OPT_ACCENT, 0.8f));
    }

    if (listRows == 0) {
        const char* text = "No settings found";
        const Vector2 ts = MeasureTextEx(mainFont, text, 26, 1.0f);
        DrawTextEx(mainFont, text, (Vector2) {OPT_CARD.x + (OPT_CARD.width - ts.x) * 0.5f, OPT_CARD.y + 60.0f}, 26, 1.0f, GRAY);
    }
}

/* Dica da opcao atual, ou NULL quando nao tem. */
static const char* CurrentHint(void) {
    if (currentOption == OPTION_KEYBOARD_SCHEME && (int)options[OPTION_KEYBOARD_SCHEME].value == SCHEME_CUSTOM)
        return "ENTER: edit custom keys";
    if (currentOption == OPTION_NOTE_COLORS) return "ENTER: edit note colors";
    if (currentOption == OPTION_THREADS && (int)options[OPTION_THREADS].value == 1) return "ENTER: set thread count";
    if (currentOption == OPTION_VSYNC) return "same fps as your monitor hz";
    if (currentOption == OPTION_UNCAPPED_FPS) return "no limiter use limiter less use of video card";
    if (currentOption == OPTION_SHOW_MEMORY) return "process RAM: now / peak";
    if (currentOption == OPTION_SHADERS) return "TV, glitch and other screen effects from charts";
    if (currentOption == OPTION_STREAM_JSON) return "less RAM, more CPU: only useful for very large note charts";
    if (currentOption == OPTION_HITSOUND) return "a sound when hit a note";
    if (currentOption == OPTION_SHOW_ACCURACY) return "hit on time raises the %, early or late lowers it";
    if (currentOption == OPTION_SCORE_POSITION) return "Left: like Cengine on the left  |  Top: like Psych on top";
    if (currentOption == OPTION_STRUM_BG) return "background in notereceptor";
    if (currentOption == OPTION_NOTE_STYLE) return "Vanilla: glow on the receptor while holding a sustain";
    if (currentOption == OPTION_GAMEPLAY_EXTRA) return "ENTER: co-op and play as";
    if (currentOption == OPTION_WARNS) return "ENTER: loading warnings (dev info)";
    if (currentOption == OPTION_CHART_INFO) return "top-right corner: notes and notes per second, now (max)";
    if (currentOption == OPTION_RESET_CONFIG)
        return resetArmed ? "ENTER again to confirm: resets every option" : "ENTER: reset all options to default";
    return NULL;
}

/* Painel de dica (com a tecla ENTER em keycap quando a dica comeca com ela). */
static void DrawFooter(void) {
    const Rectangle panel = {OPT_MARGIN_X, OPT_HINT_Y, OPT_CARD.width, OPT_HINT_H};
    DrawRectangleRounded(panel, 0.4f, 8, OPT_PANEL);
    DrawRectangleRoundedLinesEx(panel, 0.4f, 8, 1.5f, (Color) {255, 255, 255, 22});
    DrawRectangleRounded((Rectangle) {panel.x + 10.0f, panel.y + 9.0f, 4.0f, panel.height - 18.0f}, 1.0f, 4, OPT_ACCENT);

    const float cy = panel.y + panel.height * 0.5f;
    float x = panel.x + 28.0f;
    const char* hint = CurrentHint();
    if (hint == NULL) {
        // Sem dica: "Secao > Opcao", apagado.
        char path[160];
        snprintf(path, sizeof(path), "%s  >  %s", options[options[currentOption].header].text, options[currentOption].text);
        DrawTextEx(mainFont, path, (Vector2) {x, cy - 12.0f}, 24, 2, (Color) {255, 255, 255, 90});
    } else {
        if (strncmp(hint, "ENTER", 5) == 0) {
            x += OptUi_Keycap(x, cy, "ENTER", 18.0f, OPT_ACCENT_DIM, WHITE) + 12.0f;
            hint += 5;
            while (*hint == ':' || *hint == ' ') hint++;
        }
        DrawTextEx(mainFont, hint, (Vector2) {x, cy - 12.0f}, 24, 2, OPT_ACCENT_TEXT);
    }
}

/* Marca da engine (canto direito do painel de dica): desliza e aparece com fade. */
static void DrawEngineMark(void) {
    const float target = engineMarkOn ? 1.0f : 0.0f;
    engineMarkT = Lerp(engineMarkT, target, fminf(1.0f, RayGame_DeltaTime() * 10.0f));
    if (engineMarkT < 0.01f) return;

    static TextMeasure markMeasure;
    const int size = 20;
    const Vector2 ts = TextMeasure_Get(&markMeasure, mainFont, ENGINE_VERSION_TEXT, (float)size, TEXT_SPACING);
    const float x = OPT_MARGIN_X + OPT_CARD.width - 16.0f - ts.x + (1.0f - engineMarkT) * 40.0f;
    const float y = OPT_HINT_Y + (OPT_HINT_H - ts.y) * 0.5f;
    const unsigned char a = (unsigned char)(255.0f * engineMarkT);
    DrawTextEx(mainFont, ENGINE_VERSION_TEXT, (Vector2) {x, y}, (float)size, TEXT_SPACING, (Color) {OPT_ACCENT_TEXT.r, OPT_ACCENT_TEXT.g, OPT_ACCENT_TEXT.b, a});
}

static void DrawMenu(void) {
    DrawChips();
    DrawCardList();
    DrawFooter();
    DrawEngineMark();
    SearchBox_Draw(&search, mainFont);
}

static void OptionsMenu_Draw([[maybe_unused]] RayScene* scene) {
    Render_SetCamera(&cam);
    Render_DrawGraphicObject(&bg);
    // Escurece o fundo: o texto fica legivel sobre qualquer imagem.
    DrawRectangleGradientV(0, 0, 1280, 720, (Color) {8, 4, 18, 175}, (Color) {8, 4, 18, 225});

    // Sub-tela aberta cobre o menu: so ela e desenhada sobre o fundo.
    if (capturing)
        Capture_Draw();
    else if (threadsScreen)
        ThreadsScreen_Draw();
    else if (noteColorScreen)
        NoteColorScreen_Draw();
    else if (gameplayExtraScreen)
        GameplayExtra_Draw();
    else if (warnsScreen)
        WarnsScreen_Draw();
    else
        DrawMenu();

    Render_StopCamera();
}

static void OptionsMenu_Destroy([[maybe_unused]] RayScene* scene) {
    NoteColorScreen_Destroy();
    if (listTex.id != 0) UnloadRenderTexture(listTex);
    listTex = (RenderTexture2D) {0};
    bg.image = (Texture2D) {0}; // compartilhada: nao descarrega aqui
}

/* Texturas so sao montadas aqui, fora do Draw: o frame e renderizado dentro do stretchTarget do jogo,
 * e um BeginTextureMode no meio dele desliga o framebuffer (a tela pisca). Mesma regra de PlayStateText.c. */
static void OptionsMenu_Update([[maybe_unused]] RayScene* scene) {
    OptionsMenu_UpdateInput();
    Caches_Refresh();
}

static RayScene scene;
Scene_MakeSceneCode(scene, OptionsMenu_SetScene, OptionsMenu_Create, OptionsMenu_Update, OptionsMenu_Draw, OptionsMenu_Destroy)
