/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenu.c - menu de opcoes (cena): ciclo de vida, entrada e desenho da lista.
 * Os valores ficam em GameData; a logica esta em OptionsMenuValues.c, OptionsMenuScreens.c e OptionsMenuIcons.c.
 *
 * Desenho com cache: a lista, a barra de abas e a dica sao desenhadas em RenderTexture e so
 * refeitas quando algo muda (bakeDirty, opcao selecionada ou aba). Durante o scroll e a
 * animacao sobra um DrawTextureRec por bloco; a barra de selecao e o sublinhado pulsam ao vivo.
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

static float scrollOffset; // posicao suavizada da lista (em linhas)
float windowLogoX;  // calculado uma vez no Create
float otherLogoX;
float gameplayLogoX;
float visualLogoX;
float musicLogoX;
float renderLogoX;
bool bakeDirty = true;
static Camera2D cam;
static RayGraphicObject bg;

/* Texturas de cache: largura fixa da tela; a altura da lista acompanha o conteudo. */
#define LIST_TEX_W 1280
#define HINT_TEX_H 100
#define HINT_TOP (SCREEN_H - HINT_TEX_H)

static RenderTexture2D listTex;
static RenderTexture2D tabTex;
static RenderTexture2D hintTex;
static int bakedOption = -1;      // opcao selecionada na ultima montagem
static int bakedTab = -2;         // aba aberta na ultima montagem (-1 fora do modo horizontal)
static const char* bakedHint = NULL;

/* X do logo ao lado de um cabecalho: logo depois do fim do texto (medido uma vez no Create). */
static float LogoXAfterHeader(int header) {
    const Vector2 size = MeasureTextEx(mainFont, options[header].text, HEADER_FONT_SIZE, TEXT_SPACING);
    return HEADER_X - TEXT_SHADOW + size.x + LOGO_MARGIN;
}

static void OptionsMenu_Create([[maybe_unused]] RayScene* scene) {
    Render_DefaultRGT(&bg);
    bg.objType = RGT_IMAGE;
    bg.image = MenuBackground_Get();
    Render_DefaultCamera(&cam);

    windowLogoX = LogoXAfterHeader(OPTION_HEADER_WINDOW);
    otherLogoX = LogoXAfterHeader(OPTION_HEADER_OTHER);
    gameplayLogoX = LogoXAfterHeader(OPTION_HEADER_GAMEPLAY);
    visualLogoX = LogoXAfterHeader(OPTION_HEADER_VISUAL);
    musicLogoX = LogoXAfterHeader(OPTION_HEADER_MUSIC);
    renderLogoX = LogoXAfterHeader(OPTION_HEADER_RENDER);

    SearchBox_Init(&search, (Rectangle) {SEARCH_X, SEARCH_Y, SEARCH_W, SEARCH_H});
    SearchBox_SetCompact(&search, true);

    Options_LoadValues();

    bakeDirty = true;
    bakedOption = -1;
    bakedTab = -2;
    bakedHint = NULL;

    if (!Option_IsSelectable(currentOption))
        MoveSelection(1);
}

#define ROW_CLICK_W 1280.0f // largura clicavel da linha (a tela inteira)

// Faixa da linha selecionada (ver DrawSelectionBar).
#define SEL_X 110.0f
#define SEL_W 1080.0f
#define SEL_PAD 6.0f
#define SEL_ACCENT_W 5.0f

/* Reset pede confirmacao: o primeiro ENTER arma, o segundo executa. Mover a selecao desarma. */
static bool resetArmed;

/* Acao de ENTER/clique na opcao atual: liga/desliga, recolhe secao ou abre a tela da opcao. */
static void ActivateCurrent(void) {
    Option* cur = options + currentOption;

    if (currentOption == OPTION_GAMEPLAY_EXTRA) { GameplayExtra_Begin(); return; }
    if (currentOption == OPTION_WARNS) { WarnsScreen_Begin(); return; }

    if (cur->type == OPTION_VALUE_ACTION) {
        if (!resetArmed) { resetArmed = true; return; }
        resetArmed = false;
        Options_ResetToDefault();
    }
    else if (cur->type == OPTION_VALUE_BOOL) {
        cur->value = !cur->value;
        ApplyBoolValue();
    }
    else if (cur->type == OPTION_VALUE_HEADER) {
        if (!Option_HorizontalMode()) {   // no menu horizontal o titulo so abre a aba (ja aberta ao selecionar)
            cur->collapsed = !cur->collapsed;
            layoutDirty = true;
        }
    }
    else if (currentOption == OPTION_KEYBOARD_SCHEME && (int)cur->value == SCHEME_CUSTOM)
        Capture_Begin();
    else if (currentOption == OPTION_THREADS && (int)cur->value == 1)
        ThreadsScreen_Begin();
    else if (currentOption == OPTION_NOTE_COLORS)
        NoteColorScreen_Begin();
}

/* X esquerdo do icone de cada titulo (medido no Create; na barra de abas todos recebem o mesmo x). */
static float HeaderLogoX(int header) {
    switch (header) {
        case OPTION_HEADER_WINDOW:   return windowLogoX;
        case OPTION_HEADER_GAMEPLAY: return gameplayLogoX;
        case OPTION_HEADER_VISUAL:   return visualLogoX;
        case OPTION_HEADER_OTHER:    return otherLogoX;
        case OPTION_HEADER_MUSIC:    return musicLogoX;
        case OPTION_HEADER_RENDER:   return renderLogoX;
        default:                     return 0.0f;
    }
}

/* Icone de um titulo de secao (usado na lista e na barra de abas). Escalado em HEADER_LOGO_SCALE
 * a partir do canto superior esquerdo, para ficar na altura do texto. */
static void DrawHeaderLogo(int header, float rowY, Color fill, Color shadow) {
    const float ax = HeaderLogoX(header);
    const float ay = rowY + LOGO_TOP;

    rlPushMatrix();
    rlTranslatef(ax, ay, 0.0f);
    rlScalef(HEADER_LOGO_SCALE, HEADER_LOGO_SCALE, 1.0f);
    rlTranslatef(-ax, -ay, 0.0f);

    switch (header) {
        case OPTION_HEADER_WINDOW:   DrawWindowLogo(rowY, fill, shadow); break;
        case OPTION_HEADER_GAMEPLAY: DrawGameplayLogo(rowY, fill, shadow); break;
        case OPTION_HEADER_VISUAL:   DrawVisualLogo(rowY, fill, shadow); break;
        case OPTION_HEADER_OTHER:    DrawOtherLogo(rowY, fill, shadow); break;
        case OPTION_HEADER_MUSIC:    DrawMusicLogo(rowY, fill, shadow); break;
        case OPTION_HEADER_RENDER:   DrawRenderLogo(rowY, fill, shadow); break;
        default: break;
    }

    rlPopMatrix();
}

/* Icone do titulo (o mesmo da lista) em cima do nome, alinhado a esquerda do titulo da barra. */
static void DrawTabLogo(int header, float x, float rowY, Color fill, Color shadow) {
    const float saved[6] = {windowLogoX, otherLogoX, gameplayLogoX, visualLogoX, musicLogoX, renderLogoX};
    windowLogoX = otherLogoX = gameplayLogoX = visualLogoX = musicLogoX = renderLogoX = x;

    DrawHeaderLogo(header, rowY, fill, shadow);

    windowLogoX = saved[0]; otherLogoX = saved[1]; gameplayLogoX = saved[2]; visualLogoX = saved[3]; musicLogoX = saved[4]; renderLogoX = saved[5];
}

/* Largura do icone de cada aba (mesmas medidas de OptionsMenuIcons.c, ja escaladas), para a hitbox cobrir o icone todo. */
static float TabIconWidth(int header) {
    float raw = 0.0f;
    switch (header) {
        case OPTION_HEADER_WINDOW:   raw = 2.0f * LOGO_SQUARE + LOGO_GAP; break;
        case OPTION_HEADER_GAMEPLAY: raw = 3.0f * (2.0f * SYMBOL_HALF + SYMBOL_GAP) + 2.0f * SYMBOL_HALF; break;
        case OPTION_HEADER_VISUAL:   raw = FRAME_WIDTH; break;
        case OPTION_HEADER_OTHER:    raw = 2.0f * LOGO_CIRCLE_RADIUS; break;
        case OPTION_HEADER_RENDER:   raw = 2.0f * GEAR_OUTER_R; break;
        case OPTION_HEADER_MUSIC:    raw = 2.0f * NOTE_HEAD_RADIUS + NOTE_FLAG_W; break;
        default: break;
    }
    return raw * HEADER_LOGO_SCALE;
}

enum { TAB_HIT, TAB_TEXT, TAB_UNDERLINE };   // modos de TabBarRun

/* Barra de titulos do menu horizontal. TAB_HIT devolve a aba sob o ponto m (ou -1);
 * TAB_TEXT desenha textos e icones (vai para a textura); TAB_UNDERLINE desenha so o sublinhado pulsante. */
static int TabBarRun(int mode, Vector2 m) {
    static TextMeasure tabMeasure[OPTION_COUNT]; // a barra e desenhada todo frame; o titulo de cada aba e fixo
    int hit = -1;
    float x = TAB_X;
    bool first = true;

    for (int i = 0; i < OPTION_COUNT; i++) {
        if (options[i].type != OPTION_VALUE_HEADER) continue;

        if (!first) {   // separador "|" entre os titulos
            if (mode == TAB_TEXT) DrawTextEx(mainFont, "|", (Vector2) {x + TAB_GAP * 0.5f - 6.0f, TAB_BAR_Y}, TAB_FONT_SIZE, TEXT_SPACING, GRAY);
            x += TAB_GAP;
        }
        first = false;

        // "[Gameplay]" -> "Gameplay"
        const char* src = options[i].text;
        size_t len = strlen(src);
        if (src[0] == '[') { src++; len--; }
        if (len > 0 && src[len - 1] == ']') len--;
        char label[64];
        (void)snprintf(label, sizeof(label), "%.*s", (int)len, src);

        const Vector2 size = TextMeasure_Get(&tabMeasure[i], mainFont, label, TAB_FONT_SIZE, TEXT_SPACING);
        if (mode == TAB_HIT) {
            // Uma hitbox so: o retangulo que o icone + titulo ocupam (largura do maior dos dois).
            const float boxW = size.x > TabIconWidth(i) ? size.x : TabIconWidth(i);
            const float boxX = x - TEXT_SHADOW;
            const float boxY = TAB_BAR_Y - TAB_LOGO_LIFT;
            const float boxH = TAB_LOGO_LIFT + TAB_FONT_SIZE;
            if (m.x >= boxX && m.x < boxX + boxW && m.y >= boxY && m.y < boxY + boxH)
                hit = i;
        } else {
            const bool open = options[currentOption].header == i;   // aba aberta
            Color fill = YELLOW, shadow = BLACK;
            fill.a = open ? 255 : HEADER_DIM_ALPHA;
            shadow.a = open ? 255 : 100;
            if (mode == TAB_TEXT) {
                DrawOptionText(label, x, TAB_BAR_Y, TAB_FONT_SIZE, fill, shadow);
                DrawTabLogo(i, x, TAB_BAR_Y - TAB_LOGO_LIFT, fill, shadow);
            }
            if (open && mode == TAB_UNDERLINE) {   // sublinhado da aba aberta, com brilho que pulsa
                const float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 4.0f);
                const Rectangle line = {x - TEXT_SHADOW, TAB_BAR_Y + TAB_FONT_SIZE + 10.0f, size.x + TEXT_SHADOW * 2.0f, 4.0f};
                const Rectangle glow = {line.x - 4.0f, line.y - 4.0f, line.width + 8.0f, line.height + 8.0f};
                DrawRectangleRounded(glow, 0.5f, 6, (Color) {255, 230, 60, (unsigned char)(40.0f + 70.0f * pulse)});
                DrawRectangleRounded(line, 0.5f, 4, YELLOW);
            }
        }
        x += size.x;
    }
    return hit;
}

/* Indice da linha sob o ponto m (mesma conta de y que o Draw), ou -1. So roda no clique. */
static int RowAtPoint(Vector2 m) {
    float y = SCREEN_H / 2.0f - scrollOffset * ROW_HEIGHT;
    if (m.x < 0.0f || m.x >= ROW_CLICK_W) return -1;

    for (int i = 0; i < OPTION_COUNT; i++) {
        if (!Option_IsVisible(i)) continue;
        const float height = options[i].type == OPTION_VALUE_HEADER ? HEADER_HEIGHT : ROW_HEIGHT;
        if (m.y >= y && m.y < y + height) return i;
        y += height;
    }
    return -1;
}

/* Algo que pode mudar o desenho: tecla ou clique. Mudancas de valor passam por Option_RebuildText/Layout_Refresh. */
static bool InputThisFrame(void) {
    return IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT)
        || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_S) || IsKeyPressed(KEY_D)
        || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)
        || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || GetMouseWheelMove() != 0.0f;
}

static void Caches_Refresh(void);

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

/* Marca da engine (canto inferior direito): desliza e aparece com fade. */
static void DrawEngineMark(void) {
    const float target = engineMarkOn ? 1.0f : 0.0f;
    engineMarkT = Lerp(engineMarkT, target, fminf(1.0f, RayGame_DeltaTime() * 10.0f));
    if (engineMarkT < 0.01f) return;

    static TextMeasure markMeasure;
    const int size = 22;
    const Vector2 ts = TextMeasure_Get(&markMeasure, mainFont, ENGINE_VERSION_TEXT, (float)size, TEXT_SPACING);
    const float x = 1280.0f - 24.0f - ts.x + (1.0f - engineMarkT) * 40.0f;
    const float y = SCREEN_H - 40.0f;
    const unsigned char a = (unsigned char)(255.0f * engineMarkT);
    const Rectangle box = {x - 12.0f, y - 6.0f, ts.x + 24.0f, ts.y + 12.0f};

    DrawRectangleRounded(box, 0.5f, 8, (Color) {0, 0, 0, (unsigned char)(170.0f * engineMarkT)});
    DrawRectangleRoundedLinesEx(box, 0.5f, 8, 2.0f, (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, (unsigned char)(150.0f * engineMarkT)});
    DrawOptionText(ENGINE_VERSION_TEXT, x, y, size, (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, a}, (Color) {0, 0, 0, a});
}

static void OptionsMenu_UpdateInput(void) {
    if (InputThisFrame()) bakeDirty = true;

    if (capturing) {
        Capture_Update();
        return;
    }
    if (threadsScreen) {
        ThreadsScreen_Update();
        return;
    }
    if (noteColorScreen) {
        NoteColorScreen_Update();
        return;
    }
    if (gameplayExtraScreen) {
        GameplayExtra_Update();
        return;
    }
    if (warnsScreen) {
        WarnsScreen_Update();
        return;
    }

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

    if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)) {
        if (MusicAutoOn()) MenuMusic_RestoreSaved();   // Auto nao fica tocando fora da aba
        GameData_Flush();
        MenuState_SetScene();
        return;
    }

    // Auto: so avanca quando a faixa atual acaba (stream sem loop).
    if (MusicAutoOn() && MenuMusic_Count() > 0 && RayGame_MusicFinished()) {
        autoTrack = (autoTrack + 1) % MenuMusic_Count();
        MenuMusic_Play(autoTrack, 0);
        RefreshAutoLabel();
    }

    scrollOffset = Lerp(scrollOffset, (float)Option_VisualIndex(currentOption), RayGame_DeltaTime() * SCROLL_LERP_SPEED);
    if (currentOption != OPTION_RESET_CONFIG) resetArmed = false;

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

    // Clique esquerdo: seleciona a linha e faz o mesmo que ENTER nela.
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        const Vector2 mouse = RayGame_MouseWorld();
        if (Option_HorizontalMode()) {
            const int tab = TabBarRun(TAB_HIT, mouse);
            if (tab >= 0) { currentOption = tab; return; }
        }
        const int row = RowAtPoint(mouse);
        if (row >= 0 && Option_IsSelectable(row)) {
            currentOption = row;
            ActivateCurrent();
            return;
        }
    }

    Option* cur = options + currentOption;

    if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER)) {
        ActivateCurrent();
    }
    else if (cur->type == OPTION_VALUE_HEADER) {
        if (Option_HorizontalMode()) {   // titulo selecionado: Left/Right troca de aba
            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) Tab_Step(-1);
            else if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) Tab_Step(1);
        }
    }
    else if (cur->type != OPTION_VALUE_BOOL) {
        const float step = IsKeyDown(KEY_LEFT_ALT) ? cur->altStep : cur->step;

        if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) {
            cur->value -= step;
            ApplyNumValue();
        }
        else if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) {
            cur->value += step;
            ApplyNumValue();
        }
    }
}

/* Faixa da linha selecionada: retangulo arredondado translucido com barra de acento amarela. */
static void DrawSelectionBar(float rowY, float height) {
    const float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 3.0f);
    const Rectangle r = {SEL_X, rowY - SEL_PAD, SEL_W, height - 2.0f};
    // Halo amarelo que respira atras do painel.
    const Rectangle halo = {r.x - 3.0f, r.y - 3.0f, r.width + 6.0f, r.height + 6.0f};
    DrawRectangleRounded(halo, 0.4f, 8, (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, (unsigned char)(18.0f + 26.0f * pulse)});
    DrawRectangleRounded(r, 0.35f, 8, OPT_PANEL_SEL);
    DrawRectangleRounded((Rectangle) {SEL_X, rowY - SEL_PAD + 8.0f, SEL_ACCENT_W, height - 18.0f}, 1.0f, 4, OPT_ACCENT);
}

/* Altura de uma linha da lista (cabecalho ou opcao). */
static float RowHeight(int i) {
    return options[i].type == OPTION_VALUE_HEADER ? HEADER_HEIGHT : ROW_HEIGHT;
}

/* Ao gravar nas texturas o canal alfa vira "cobertura" e a cor fica premultiplicada; o blit usa
 * BLEND_ALPHA_PREMULTIPLY. Sem isso o alfa era aplicado duas vezes e as linhas apagadas sumiam. */
static void BakeBlendBegin(void) {
    rlSetBlendFactorsSeparate(0x0302, 0x0303, 1, 0x0303, 0x8006, 0x8006);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

/* Desenha uma linha (sem a faixa de selecao) em drawY. Usada para montar a textura da lista. */
static void DrawRow(int i, float drawY, bool selected) {
    Option* o = options + i;

    if (o->type == OPTION_VALUE_HEADER) {
        Color fill = OPT_ACCENT, shadow = BLACK;
        fill.a = selected ? 255 : HEADER_DIM_ALPHA;
        shadow.a = selected ? 255 : 100;

        if (!Option_HorizontalMode()) {
            // Painel do titulo: faixa escura que some para a direita + divisor com brilho.
            DrawRectangleGradientH((int)HEADER_X - 20, (int)drawY - 4, 1200, (int)HEADER_HEIGHT,
                                   (Color) {0, 0, 0, selected ? 150 : 90}, (Color) {0, 0, 0, 0});
            DrawRectangleGradientH((int)HEADER_X, (int)(drawY + HEADER_HEIGHT - 4.0f), 1180, 2,
                                   (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, 150}, (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, 0});
        }
        DrawOptionText(o->text, HEADER_X, drawY, HEADER_FONT_SIZE, fill, shadow);
        DrawChevron(drawY, o->collapsed, fill, shadow);

        DrawHeaderLogo(i, drawY, fill, shadow);
        return;
    }

    if (o->type == OPTION_VALUE_LABEL) {
        // Texto estatico: cinza, sem icones, nunca selecionado.
        // Fonte menor, centralizada na altura da linha (o layout continua o mesmo).
        const float labelY = drawY + (ROW_FONT_SIZE - LABEL_FONT_SIZE) * 0.5f;
        DrawOptionText(o->text, HEADER_X, labelY, LABEL_FONT_SIZE, (Color) {190, 190, 190, 255}, (Color) {0, 0, 0, 100});
        // Divisor curto, da largura do proprio titulo (nao da linha inteira, como o [Header]).
        static TextMeasure labelMeasure[OPTION_COUNT];   // um cache por linha: o rotulo e fixo
        const float labelW = TextMeasure_Get(&labelMeasure[i], mainFont, o->text, LABEL_FONT_SIZE, TEXT_SPACING).x;
        if (i == OPTION_NOTES_LABEL) DrawNotesLabelIcon(HEADER_X + labelW + 24.0f, labelY + LABEL_FONT_SIZE * 0.5f);
        DrawRectangleGradientH((int)HEADER_X, (int)(labelY + LABEL_FONT_SIZE + 3.0f), (int)labelW, 2,
                               (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, 170}, (Color) {OPT_ACCENT.r, OPT_ACCENT.g, OPT_ACCENT.b, 0});
        return;
    }

    Color fill = o->active ? WHITE : RED;
    Color shadow = BLACK;
    fill.a = selected ? 255 : 150;
    shadow.a = selected ? 255 : 100;

    // Framerate ate V-SYNC (secao Window): icone de TV e texto recuado.
    const bool inWindow = i >= OPTION_FPS && i <= OPTION_VSYNC;
    const float textX = inWindow ? ROW_X - WINDOW_ROW_SHIFT : ROW_X;
    DrawOptionText(o->cachedText, textX, drawY, ROW_FONT_SIZE, fill, shadow);
    // Icone de TV so em Framerate; V-SYNC tem o seu (monitor); Uncapped FPS e Show FPS ficam sem icone.
    if (i == OPTION_FPS) DrawTvIcon(drawY, fill, shadow);

    const bool isHealthDrain = i == OPTION_HEALTH_DRAIN_PLAY || i == OPTION_HEALTH_DRAIN_BOTPLAY;
    if (isHealthDrain) DrawHealthIcons(drawY, fill, shadow);

    const bool hasKeyArrows = i == OPTION_GHOST;
    if (hasKeyArrows) DrawKeyArrow(drawY, fill, shadow);

    DrawExtraIcon(i, drawY, fill, shadow);
}

/* Monta a textura da lista: so as linhas visiveis, empilhadas a partir do y = 0. */
static void BakeList(void) {
    float total = 0.0f;
    for (int i = 0; i < OPTION_COUNT; i++)
        if (Option_IsVisible(i)) total += RowHeight(i);

    const int h = total >= 1.0f ? (int)ceilf(total) : 1;
    if (listTex.id == 0 || listTex.texture.height != h) {
        if (listTex.id != 0) UnloadRenderTexture(listTex);
        listTex = LoadRenderTexture(LIST_TEX_W, h);
    }

    BeginTextureMode(listTex);
    ClearBackground(BLANK);
    BakeBlendBegin();
    float y = 0.0f;
    for (int i = 0; i < OPTION_COUNT; i++) {
        if (!Option_IsVisible(i)) continue;
        DrawRow(i, y, currentOption == i);
        y += RowHeight(i);
    }
    EndBlendMode();
    EndTextureMode();
}

/* Monta a barra de abas (textos e icones) na textura; o sublinhado e desenhado ao vivo. */
static void BakeTab(void) {
    if (tabTex.id == 0) tabTex = LoadRenderTexture(LIST_TEX_W, (int)TAB_BAND_H);

    BeginTextureMode(tabTex);
    ClearBackground(BLANK);
    BakeBlendBegin();
    TabBarRun(TAB_TEXT, (Vector2) {0.0f, 0.0f});
    EndBlendMode();
    EndTextureMode();
}

/* Dica do rodape: texto atual, ou NULL quando a opcao nao tem dica. Muda so com a selecao/valor. */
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
    if (currentOption == OPTION_NOTE_STYLE) return "Vanilla: FNF glow on the receptor while holding a sustain";
    if (currentOption == OPTION_GAMEPLAY_EXTRA) return "ENTER: co-op and play as";
    if (currentOption == OPTION_WARNS) return "ENTER: loading warnings (dev info)";
    if (currentOption == OPTION_CHART_INFO) return "top-right corner: notes and notes per second, now (max)";
    if (currentOption == OPTION_RESET_CONFIG)
        return resetArmed ? "ENTER again to confirm: resets every option" : "ENTER: reset all options to default";
    return NULL;
}

/* Monta a dica na textura (painel escuro com borda amarela, legivel em qualquer fundo).
 * Dica que comeca com "ENTER" mostra a tecla em keycap, como no rodape das sub-telas. */
static void BakeHint(const char* text) {
    static TextMeasure hintMeasure;   // so muda quando a selecao muda o texto
    const bool enterKey = strncmp(text, "ENTER", 5) == 0;
    const char* rest = text;
    if (enterKey) {
        rest += 5;
        while (*rest == ':' || *rest == ' ') rest++;
    }
    const float capW = enterKey ? OptUi_KeycapWidth("ENTER", 20.0f) + 12.0f : 0.0f;
    const Vector2 ts = TextMeasure_Get(&hintMeasure, mainFont, rest, 24, 2);
    const Vector2 pos = {ROW_X, SCREEN_H - 50.0f - HINT_TOP};   // posicao local na textura
    const Rectangle box = {pos.x - 18.0f, pos.y - 8.0f, capW + ts.x + 36.0f, ts.y + 16.0f};

    if (hintTex.id == 0) hintTex = LoadRenderTexture(LIST_TEX_W, HINT_TEX_H);

    BeginTextureMode(hintTex);
    ClearBackground(BLANK);
    BakeBlendBegin();
    DrawRectangleRounded(box, 0.5f, 8, OPT_PANEL);
    DrawRectangleRoundedLinesEx(box, 0.5f, 8, 2.0f, OPT_ACCENT_DIM);
    if (enterKey) OptUi_Keycap(pos.x, pos.y + ts.y * 0.5f - 1.0f, "ENTER", 20.0f, OPT_ACCENT_DIM, WHITE);
    DrawTextEx(mainFont, rest, (Vector2) {pos.x + capW + 2.0f, pos.y + 2.0f}, 24, 2, (Color) {0, 0, 0, 200});   // sombra
    DrawTextEx(mainFont, rest, (Vector2) {pos.x + capW, pos.y}, 24, 2, OPT_ACCENT_TEXT);
    EndBlendMode();
    EndTextureMode();
}

/* Antes de desenhar: refaz textos sujos e, se algo mudou, refaz as texturas da lista, abas e dica. */
static void Caches_Refresh(void) {
    for (int i = 0; i < OPTION_COUNT; i++) {
        if (!Option_IsVisible(i)) continue;
        if (options[i].type == OPTION_VALUE_HEADER || options[i].type == OPTION_VALUE_LABEL) continue;
        if (options[i].dirty) Option_RebuildText(options + i);
    }

    const int tab = Option_HorizontalMode() ? options[currentOption].header : -1;
    if (bakeDirty || currentOption != bakedOption || tab != bakedTab) {
        BakeList();
        if (tab >= 0) BakeTab();
        bakeDirty = false;
        bakedOption = currentOption;
        bakedTab = tab;
    }

    const char* hint = CurrentHint();
    if (hint && hint != bakedHint) BakeHint(hint);
    bakedHint = hint;
}

/* Lista, abas, dica, marca da engine e lupa: o menu em si (fica escondido com uma sub-tela aberta). */
static void DrawMenu(void) {
    // Arredondado: barra e lista usam o mesmo pixel, sem tremer durante o scroll.
    const float top = roundf(SCREEN_H / 2.0f - scrollOffset * ROW_HEIGHT);

    // Faixa da selecao (viva: pulsa), antes da lista como antes.
    {
        float y = top;
        for (int i = 0; i < OPTION_COUNT; i++) {
            if (!Option_IsVisible(i)) continue;
            if (i == currentOption) { DrawSelectionBar(y, RowHeight(i)); break; }
            y += RowHeight(i);
        }
    }

    // Lista inteira em uma textura: o scroll so muda o offset.
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTextureRec(listTex.texture, (Rectangle) {0.0f, 0.0f, LIST_TEX_W, -(float)listTex.texture.height},
                   (Vector2) {0.0f, top}, WHITE);
    EndBlendMode();

    if (Option_HorizontalMode()) {
        DrawRectangleGradientV(0, 0, 1280, (int)TAB_BAND_H, (Color) {0, 0, 0, 215}, (Color) {0, 0, 0, 90});   // faixa da barra (a lista passa por baixo)
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        DrawTextureRec(tabTex.texture, (Rectangle) {0.0f, 0.0f, LIST_TEX_W, -(float)tabTex.texture.height},
                       (Vector2) {0.0f, 0.0f}, WHITE);
        EndBlendMode();
        TabBarRun(TAB_UNDERLINE, (Vector2) {0.0f, 0.0f});
    }

    // Dica da opcao atual, no rodape.
    if (CurrentHint()) {
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        DrawTextureRec(hintTex.texture, (Rectangle) {0.0f, 0.0f, LIST_TEX_W, -(float)HINT_TEX_H},
                       (Vector2) {0.0f, HINT_TOP}, WHITE);
        EndBlendMode();
    }

    DrawEngineMark();
    SearchBox_Draw(&search, mainFont);
}

static void OptionsMenu_Draw([[maybe_unused]] RayScene* scene) {
    Render_SetCamera(&cam);
    Render_DrawGraphicObject(&bg);
    // Escurece o fundo de cima para baixo: o texto fica legivel sobre qualquer imagem de menu.
    DrawRectangleGradientV(0, 0, 1280, 720, (Color) {0, 0, 0, 70}, (Color) {0, 0, 0, 190});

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
    if (tabTex.id != 0) UnloadRenderTexture(tabTex);
    if (hintTex.id != 0) UnloadRenderTexture(hintTex);
    listTex = tabTex = hintTex = (RenderTexture2D) {0};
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
