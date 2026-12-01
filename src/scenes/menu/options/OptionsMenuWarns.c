/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenuWarns.c - tela "Warns" (aberta pela opcao em [Other]): lista os avisos de carregamento
 * (stage/personagem/audio nao encontrado, falta de memoria no cache...). Antes eles apareciam antes
 * da gameplay; agora ficam aqui, para o jogador nao ser incomodado.
 * ESC/BACKSPACE/ENTER voltam; UP/DOWN rolam quando ha mais avisos que cabem na tela.
 */
#include "scenes/api/FontLoader.h"
#include "scenes/menu/options/OptionsMenuInternal.h"
#include "core/Log.h"
#include "rendering/TextMeasure.h"
#include <stdio.h>

bool warnsScreen;               // tela aberta
static int warnsScroll;         // primeiro aviso visivel
static int warnsVisibleRows;    // linhas que cabem (calculado no Draw)

#define WARNS_ROW_Y 148.0f
#define WARNS_ROW_H 30.0f
#define WARNS_BOTTOM_Y 598.0f

static int WarnsMaxScroll(void) {
    const int total = Log_WarnCount() < LOG_WARN_MAX ? Log_WarnCount() : LOG_WARN_MAX;
    const int max = total - warnsVisibleRows;
    return max > 0 ? max : 0;
}

void WarnsScreen_Begin(void) {
    warnsScreen = true;
    warnsScroll = 0;
    while (GetKeyPressed() != 0) {}   // descarta o Enter que abriu a tela
}

void WarnsScreen_Update(void) {
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE) ||
        IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        warnsScreen = false;
        return;
    }

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) warnsScroll++;
    else if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) warnsScroll--;

    const int max = WarnsMaxScroll();
    if (warnsScroll > max) warnsScroll = max;
    if (warnsScroll < 0) warnsScroll = 0;
}

void WarnsScreen_Draw(void) {
    static TextMeasure emptyMeasure;
    const int count = Log_WarnCount();

    // Titulo + contador numa pilula (vermelha quando ha avisos).
    const float titleEnd = OptUi_Backdrop("WARNS");
    char num[16];
    (void)snprintf(num, sizeof(num), "%d", count);
    const Vector2 ns = MeasureTextEx(mainFont, num, 22, 1.0f);
    const Rectangle badge = {titleEnd + 18.0f, 50.0f, ns.x + 26.0f, 32.0f};
    DrawRectangleRounded(badge, 1.0f, 12, count > 0 ? (Color) {200, 60, 50, 255} : (Color) {60, 60, 72, 255});
    DrawTextEx(mainFont, num, (Vector2) {badge.x + 13.0f, badge.y + (badge.height - ns.y) * 0.5f}, 22, 1.0f, WHITE);

    const Rectangle card = UI_CARD;
    OptUi_Card(card);

    if (count == 0) {   // estado vazio: "check" verde no meio do card
        const Vector2 c = {640.0f, 330.0f};
        DrawRing(c, 34.0f, 40.0f, 0.0f, 360.0f, 48, UI_OK);
        DrawLineEx((Vector2) {c.x - 16.0f, c.y + 1.0f}, (Vector2) {c.x - 4.0f, c.y + 13.0f}, 6.0f, UI_OK);
        DrawLineEx((Vector2) {c.x - 4.0f, c.y + 13.0f}, (Vector2) {c.x + 18.0f, c.y - 12.0f}, 6.0f, UI_OK);
        const char* msg = "Nenhum aviso desde o ultimo carregamento de gameplay.";
        const Vector2 ts = TextMeasure_Get(&emptyMeasure, mainFont, msg, 24, 1.0f);
        DrawTextEx(mainFont, msg, (Vector2) {640.0f - ts.x * 0.5f, 392.0f}, 24, 1.0f, GRAY);
    }

    warnsVisibleRows = (int)((WARNS_BOTTOM_Y - WARNS_ROW_Y) / WARNS_ROW_H);
    const int total = count < LOG_WARN_MAX ? count : LOG_WARN_MAX;
    const int first = warnsScroll;
    const int last = first + warnsVisibleRows < total ? first + warnsVisibleRows : total;
    const bool scrolls = total > warnsVisibleRows;

    // Linhas com listras alternadas e um ponto amarelo na frente de cada aviso.
    for (int i = first; i < last; i++) {
        const float y = WARNS_ROW_Y + (float)(i - first) * WARNS_ROW_H;
        if ((i & 1) == 0)
            DrawRectangleRec((Rectangle) {card.x + 16.0f, y - 3.0f, card.width - (scrolls ? 60.0f : 32.0f), WARNS_ROW_H},
                             (Color) {255, 255, 255, 7});
        DrawCircleV((Vector2) {card.x + 34.0f, y + 11.0f}, 4.0f, OPT_ACCENT);
        DrawTextEx(mainFont, Log_WarnAt(i), (Vector2) {card.x + 50.0f, y + 1.0f}, 20, 1, (Color) {230, 230, 230, 255});
    }

    // Barra de rolagem a direita do card.
    if (scrolls) {
        const Rectangle track = {card.x + card.width - 30.0f, WARNS_ROW_Y, 6.0f, (float)warnsVisibleRows * WARNS_ROW_H};
        const float thumbH = track.height * (float)warnsVisibleRows / (float)total;
        const float t = (float)warnsScroll / (float)WarnsMaxScroll();
        DrawRectangleRounded(track, 1.0f, 6, (Color) {255, 255, 255, 20});
        DrawRectangleRounded((Rectangle) {track.x, track.y + (track.height - thumbH) * t, track.width, thumbH}, 1.0f, 6,
                             Fade(OPT_ACCENT, 0.7f));
    }

    if (count > total) {
        char more[80];
        (void)snprintf(more, sizeof(more), "... e mais %d (veja assets/logs.txt)", count - total);
        DrawTextEx(mainFont, more, (Vector2) {card.x + 50.0f, WARNS_BOTTOM_Y + 2.0f}, 18, 1, GRAY);
    }

    OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"UP/DOWN", "scroll", "ESC", "back"}, 4);
}
