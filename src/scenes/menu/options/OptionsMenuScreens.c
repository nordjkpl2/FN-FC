/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenuScreens.c - visual comum das sub-telas (OptUi_*) e as telas de captura de teclas
 * (esquema Custom) e de numero de threads.
 *
 * Todas as sub-telas seguem o mesmo molde: cabecalho no topo, card central e rodape com as teclas.
 * Enquanto uma delas esta aberta, o menu de opcoes nao desenha a lista (so o fundo).
 */
#include "scenes/api/FontLoader.h"
#include "scenes/menu/options/OptionsMenuInternal.h"
#include "GameData.h"
#include "threads/Thread.h"
#include "threads/cpu/Jobs.h"
#include "rendering/TextMeasure.h"
#include <math.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Visual comum das sub-telas                                          */
/* ------------------------------------------------------------------ */

#define UI_ROUND 0.05f   // cantos do card (relativo ao menor lado)

float OptUi_Pulse(void) { return 0.5f + 0.5f * sinf((float)GetTime() * 3.0f); }

float OptUi_Backdrop(const char* title) {
    static TextMeasure titleMeasure;   // uma sub-tela por vez: o titulo quase nunca muda
    DrawRectangleGradientV(0, 0, 1280, 720, (Color) {0, 0, 0, 140}, (Color) {0, 0, 0, 215});

    DrawTextEx(mainFont, "SETTINGS  >", (Vector2) {82.0f, 18.0f}, 20, 2, (Color) {255, 255, 255, 120});
    DrawOptionText(title, 80.0f + TEXT_SHADOW, 40.0f, 46, OPT_ACCENT, BLACK);
    const float w = TextMeasure_Get(&titleMeasure, mainFont, title, 46, TEXT_SPACING).x;
    DrawRectangleGradientH(80, 98, (int)w + 120, 3, Fade(OPT_ACCENT, 0.8f), Fade(OPT_ACCENT, 0.0f));
    return 80.0f + w;
}

void OptUi_Card(Rectangle r) {
    DrawRectangleRounded((Rectangle) {r.x + 6.0f, r.y + 10.0f, r.width, r.height}, UI_ROUND, 8, (Color) {0, 0, 0, 110});
    DrawRectangleRounded(r, UI_ROUND, 8, (Color) {16, 16, 24, 232});
    DrawRectangleRoundedLinesEx(r, UI_ROUND, 8, 1.5f, (Color) {255, 255, 255, 26});
    DrawRectangleGradientH((int)r.x + 28, (int)r.y, (int)(r.width * 0.45f), 2, Fade(OPT_ACCENT, 0.7f), Fade(OPT_ACCENT, 0.0f));
}

void OptUi_Section(float y, const char* text, Color dot) {
    DrawCircleV((Vector2) {UI_LABEL_X - 20.0f, y + 10.0f}, 5.0f, dot);
    DrawTextEx(mainFont, text, (Vector2) {UI_LABEL_X - 6.0f, y}, 20, 3, (Color) {255, 255, 255, 140});
}

/* Linha do card: faixa de selecao (mesmo estilo da lista principal) + rotulo a esquerda. */
void OptUi_Row(float y, bool selected, bool dim, const char* label, Color labelColor) {
    const float h = UI_ROW_H - 6.0f;
    if (selected) {
        const Rectangle r = {UI_CARD.x + 16.0f, y, UI_CARD.width - 32.0f, h};
        DrawRectangleRounded((Rectangle) {r.x - 3.0f, r.y - 3.0f, r.width + 6.0f, r.height + 6.0f}, 0.45f, 8,
                             Fade(OPT_ACCENT, (18.0f + 26.0f * OptUi_Pulse()) / 255.0f));
        DrawRectangleRounded(r, 0.4f, 8, OPT_PANEL_SEL);
        DrawRectangleRounded((Rectangle) {r.x, r.y + 9.0f, 5.0f, h - 18.0f}, 1.0f, 4, OPT_ACCENT);
    }
    if (dim) labelColor.a = 110;
    DrawTextEx(mainFont, label, (Vector2) {UI_LABEL_X, y + (h - 30.0f) * 0.5f}, 30, 1.0f, labelColor);
}

/* Interruptor ON/OFF alinhado pela direita em right. */
void OptUi_Toggle(float right, float cy, bool on) {
    static TextMeasure stateMeasure[2];
    const Rectangle track = {right - 66.0f, cy - 16.0f, 66.0f, 32.0f};
    DrawRectangleRounded(track, 1.0f, 12, on ? OPT_ACCENT : (Color) {64, 64, 76, 255});
    DrawCircleV((Vector2) {on ? track.x + track.width - 16.0f : track.x + 16.0f, cy}, 12.0f,
                on ? (Color) {28, 28, 28, 255} : (Color) {200, 200, 200, 255});

    const char* text = on ? "ON" : "OFF";
    const Vector2 ts = TextMeasure_Get(&stateMeasure[on], mainFont, text, 24, 1.0f);
    DrawTextEx(mainFont, text, (Vector2) {track.x - 14.0f - ts.x, cy - ts.y * 0.5f}, 24, 1.0f, on ? OPT_ACCENT : GRAY);
}

/* Seta "<" (dir = -1) ou ">" (dir = 1) em linhas, centrada em (cx, cy). */
void OptUi_Arrow(float cx, float cy, int dir, Color color) {
    const float s = 9.0f, d = (float)dir * 5.0f;
    DrawLineEx((Vector2) {cx - d, cy - s}, (Vector2) {cx + d, cy}, 4.0f, color);
    DrawLineEx((Vector2) {cx + d, cy}, (Vector2) {cx - d, cy + s}, 4.0f, color);
}

float OptUi_KeycapWidth(const char* text, float size) {
    const float w = MeasureTextEx(mainFont, text, size, 1.0f).x + size * 0.9f;
    return w > size + 12.0f ? w : size + 12.0f;   // tecla de uma letra fica quadrada
}

/* Tecla desenhada como keycap (com "base" escura embaixo). Devolve a largura. */
float OptUi_Keycap(float x, float cy, const char* text, float size, Color edge, Color ink) {
    const Vector2 ts = MeasureTextEx(mainFont, text, size, 1.0f);
    const float h = size + 12.0f;
    const float w = ts.x + size * 0.9f > h ? ts.x + size * 0.9f : h;
    const Rectangle r = {x, cy - h * 0.5f, w, h};

    DrawRectangleRounded((Rectangle) {r.x, r.y + 3.0f, w, h}, 0.3f, 6, (Color) {0, 0, 0, 140});
    DrawRectangleRounded(r, 0.3f, 6, (Color) {42, 42, 54, 255});
    DrawRectangleRoundedLinesEx(r, 0.3f, 6, 1.5f, edge);
    DrawTextEx(mainFont, text, (Vector2) {x + (w - ts.x) * 0.5f, cy - ts.y * 0.5f}, size, 1.0f, ink);
    return w;
}

/* Rodape: pares {tecla, acao}, ex.: {"ENTER", "confirm", "ESC", "back"}. */
void OptUi_Footer(float x, float cy, const char* const* pairs, int count) {
    for (int i = 0; i + 1 < count; i += 2) {
        x += OptUi_Keycap(x, cy, pairs[i], 18.0f, (Color) {255, 255, 255, 70}, WHITE) + 10.0f;
        DrawTextEx(mainFont, pairs[i + 1], (Vector2) {x, cy - 9.0f}, 18, 1.0f, (Color) {190, 190, 190, 255});
        x += MeasureTextEx(mainFont, pairs[i + 1], 18, 1.0f).x + 28.0f;
    }
}

void OptUi_Message(const char* text) {
    if (text == NULL || text[0] == 0) return;
    const Vector2 ts = MeasureTextEx(mainFont, text, 20, 1.0f);
    const Rectangle r = {UI_CARD.x + UI_CARD.width - ts.x - 32.0f, UI_FOOT_CY - 17.0f, ts.x + 32.0f, 34.0f};
    DrawRectangleRounded(r, 0.5f, 8, (Color) {110, 24, 24, 230});
    DrawRectangleRoundedLinesEx(r, 0.5f, 8, 1.5f, (Color) {255, 110, 100, 200});
    DrawTextEx(mainFont, text, (Vector2) {r.x + 16.0f, UI_FOOT_CY - ts.y * 0.5f}, 20, 1.0f, (Color) {255, 200, 190, 255});
}

/* Texto centrado em cx (medida guardada em m). */
static void DrawCentered(TextMeasure* m, const char* text, float cx, float y, float size, float spacing, Color color) {
    const Vector2 ts = TextMeasure_Get(m, mainFont, text, size, spacing);
    DrawTextEx(mainFont, text, (Vector2) {cx - ts.x * 0.5f, y}, size, spacing, color);
}

/* ------------------------------------------------------------------ */
/* Tela de teclas Custom                                               */
/* ------------------------------------------------------------------ */

static const char* const LANE_NAMES[4] = {"LEFT", "DOWN", "UP", "RIGHT"};
static TextMeasure laneNameMeasure[4]; // nomes fixos

bool capturing;           // tela de captura aberta
static int captureStep;          // 0..3 = esperando a tecla dessa direcao; 4 = confirmar
static int captureKeys[4];
static const char* captureMessage = "";

/* Nome curto da tecla para mostrar na tela. */
void Options_KeyName(int key, char* out, size_t size) {
    static const struct { int key; const char* name; } named[] = {
        {KEY_SPACE, "SPACE"}, {KEY_LEFT, "LEFT"}, {KEY_RIGHT, "RIGHT"}, {KEY_UP, "UP"}, {KEY_DOWN, "DOWN"},
        {KEY_COMMA, ","}, {KEY_PERIOD, "."}, {KEY_SEMICOLON, ";"}, {KEY_APOSTROPHE, "'"}, {KEY_SLASH, "/"},
        {KEY_BACKSLASH, "\\"}, {KEY_LEFT_BRACKET, "["}, {KEY_RIGHT_BRACKET, "]"}, {KEY_MINUS, "-"},
        {KEY_EQUAL, "="}, {KEY_GRAVE, "`"}, {KEY_TAB, "TAB"}, {KEY_LEFT_SHIFT, "L-SHIFT"},
        {KEY_RIGHT_SHIFT, "R-SHIFT"}, {KEY_LEFT_CONTROL, "L-CTRL"}, {KEY_RIGHT_CONTROL, "R-CTRL"},
        {KEY_LEFT_ALT, "L-ALT"}, {KEY_RIGHT_ALT, "R-ALT"}, {KEY_INSERT, "INSERT"}, {KEY_DELETE, "DELETE"},
        {KEY_HOME, "HOME"}, {KEY_END, "END"}, {KEY_PAGE_UP, "PGUP"}, {KEY_PAGE_DOWN, "PGDN"},
    };

    if (key >= KEY_A && key <= KEY_Z)         (void)snprintf(out, size, "%c", 'A' + (key - KEY_A));
    else if (key >= KEY_ZERO && key <= KEY_NINE) (void)snprintf(out, size, "%c", '0' + (key - KEY_ZERO));
    else if (key >= KEY_KP_0 && key <= KEY_KP_9) (void)snprintf(out, size, "NUM %d", key - KEY_KP_0);
    else if (key >= KEY_F1 && key <= KEY_F12)    (void)snprintf(out, size, "F%d", key - KEY_F1 + 1);
    else {
        for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++)
            if (named[i].key == key) { (void)snprintf(out, size, "%s", named[i].name); return; }
        (void)snprintf(out, size, "KEY %d", key);
    }
}

void Capture_Begin(void) {
    NoteColors_ReleaseFx();   /* recarrega a previa com a skin padrao */
    capturing = true;
    captureStep = 0;
    captureMessage = "";
    for (int k = 0; k < 4; k++) captureKeys[k] = 0;
    while (GetKeyPressed() != 0) {}   // descarta o Enter que abriu a tela
}

void Capture_Update(void) {
    if (IsKeyPressed(KEY_ESCAPE)) {   // cancela e mantem as teclas antigas
        capturing = false;
        return;
    }

    if (captureStep == 4) {
        if (IsKeyPressed(KEY_ENTER)) {
            for (int k = 0; k < 4; k++) game_scheme_keys[SCHEME_CUSTOM][k] = captureKeys[k];
            gameOptions.scheme = SCHEME_CUSTOM;
            options[OPTION_KEYBOARD_SCHEME].value = SCHEME_CUSTOM;
            options[OPTION_KEYBOARD_SCHEME].dirty = true;
            GameData_Flush();
            capturing = false;
        }
        else if (IsKeyPressed(KEY_BACKSPACE)) {
            captureStep = 3;
            captureMessage = "";
        }
        return;
    }

    if (IsKeyPressed(KEY_BACKSPACE)) {   // volta uma direcao
        if (captureStep > 0) captureStep--;
        captureKeys[captureStep] = 0;
        captureMessage = "";
        return;
    }

    const int key = GetKeyPressed();
    if (key == 0) return;
    if (key == KEY_ENTER || key == KEY_KP_ENTER) { captureMessage = "ENTER e reservado"; return; }

    for (int k = 0; k < captureStep; k++) {
        if (captureKeys[k] == key) { captureMessage = "Tecla ja usada"; return; }
    }

    captureKeys[captureStep++] = key;
    captureMessage = "";
}

/* 4 colunas com as notas reais da skin e a tecla de cada uma embaixo, em keycap.
   Coluna atual destacada (faixa + borda pulsando); as ja confirmadas ficam verdes. */
#define CAP_STEP 240.0f
#define CAP_NOTE_CY 290.0f
#define CAP_KEY_CY 420.0f

void Capture_Draw(void) {
    static TextMeasure promptMeasure, captionMeasure;
    OptUi_Backdrop("CUSTOM KEYS");
    OptUi_Card(UI_CARD);
    const float pulse = OptUi_Pulse();

    for (int k = 0; k < 4; k++) {
        const float cx = 640.0f + ((float)k - 1.5f) * CAP_STEP;
        const bool current = k == captureStep;
        const bool done = k < captureStep;

        if (current) {   // faixa da coluna atual
            const Rectangle col = {cx - 100.0f, UI_CARD.y + 20.0f, 200.0f, 340.0f};
            DrawRectangleRounded(col, 0.12f, 8, OPT_PANEL_SEL);
            DrawRectangleRoundedLinesEx(col, 0.12f, 8, 2.0f, Fade(OPT_ACCENT, 0.25f + 0.35f * pulse));
        }

        DrawCentered(&laneNameMeasure[k], LANE_NAMES[k], cx, UI_CARD.y + 40.0f, 26, 3,
                     current ? OPT_ACCENT : (done ? UI_OK : GRAY));

        NoteColors_DrawLanePreview(k, cx, CAP_NOTE_CY, current ? 0.8f : 0.6f);

        char name[24];
        const char* shown = current ? "?" : "-";
        if (done) { Options_KeyName(captureKeys[k], name, sizeof(name)); shown = name; }
        const Color edge = done ? UI_OK : current ? Fade(OPT_ACCENT, 0.5f + 0.5f * pulse) : (Color) {255, 255, 255, 40};
        const Color ink = done ? WHITE : current ? OPT_ACCENT : GRAY;
        OptUi_Keycap(cx - OptUi_KeycapWidth(shown, 34.0f) * 0.5f, CAP_KEY_CY, shown, 34.0f, edge, ink);
    }

    char prompt[48];
    if (captureStep < 4) (void)snprintf(prompt, sizeof(prompt), "Press the key for %s", LANE_NAMES[captureStep]);
    else (void)snprintf(prompt, sizeof(prompt), "Press ENTER to save");
    DrawCentered(&promptMeasure, prompt, 640.0f, 512.0f, 32, 2, captureStep < 4 ? WHITE : UI_OK);
    DrawCentered(&captionMeasure, "one key per note, from left to right", 640.0f, 560.0f, 20, 1, GRAY);

    if (captureStep == 4) OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"ENTER", "save", "BACKSPACE", "undo", "ESC", "cancel"}, 6);
    else OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"BACKSPACE", "undo", "ESC", "cancel"}, 4);
    OptUi_Message(captureMessage);
}

/* ------------------------------------------------------------------ */
/* Tela do numero de threads (modo "Limited")                          */
/* ------------------------------------------------------------------ */

bool threadsScreen;   // tela aberta
static int threadsInput;     // numero sendo digitado (0 = vazio)

static int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void ThreadsScreen_Begin(void) {
    threadsScreen = true;
    threadsInput = limitedThreads;
    while (GetKeyPressed() != 0) {}   // descarta o Enter que abriu a tela
}

void ThreadsScreen_Update(void) {
    if (IsKeyPressed(KEY_ESCAPE)) {   // cancela e mantem o numero antigo
        threadsScreen = false;
        return;
    }

    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        const int n = ClampInt(threadsInput, 1, THREADS_MAX);
        limitedThreads = n;
        gameOptions.threadLimit = n;
        Jobs_SetThreads(n);
        options[OPTION_THREADS].dirty = true;
        GameData_Flush();
        threadsScreen = false;
        return;
    }

    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_RIGHT)) threadsInput = ClampInt(threadsInput + 1, 1, THREADS_MAX);
    else if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_LEFT)) threadsInput = ClampInt(threadsInput - 1, 1, THREADS_MAX);
    else if (IsKeyPressed(KEY_BACKSPACE)) threadsInput /= 10;

    for (int d = 0; d <= 9; d++) {
        if (IsKeyPressed(KEY_ZERO + d) || IsKeyPressed(KEY_KP_0 + d)) {
            threadsInput = threadsInput * 10 + d;
            if (threadsInput > THREADS_MAX) threadsInput = d;   // 3o digito recomeca
        }
    }
}

#define THR_NUM_CY 318.0f
#define THR_METER_W 720.0f
#define THR_METER_Y 410.0f

void ThreadsScreen_Draw(void) {
    static TextMeasure numMeasure, captionMeasure;
    OptUi_Backdrop("THREADS");
    OptUi_Card(UI_CARD);

    // Tres blocos de informacao no topo do card.
    const int cores = Thread_CoreCount();
    const struct { const char* label; int value; } stats[3] = {{"CPU THREADS", cores}, {"AUTO", AutoThreads()}, {"MAX", THREADS_MAX}};
    char text[16];
    for (int i = 0; i < 3; i++) {
        const Rectangle t = {280.0f + (float)i * 250.0f, UI_CARD.y + 28.0f, 220.0f, 78.0f};
        DrawRectangleRounded(t, 0.25f, 8, (Color) {255, 255, 255, 10});
        DrawRectangleRoundedLinesEx(t, 0.25f, 8, 1.0f, (Color) {255, 255, 255, 22});
        DrawTextEx(mainFont, stats[i].label, (Vector2) {t.x + 16.0f, t.y + 12.0f}, 18, 2, GRAY);
        (void)snprintf(text, sizeof(text), "%d", stats[i].value);
        DrawTextEx(mainFont, text, (Vector2) {t.x + 16.0f, t.y + 36.0f}, 34, 1, WHITE);
    }

    // Numero escolhido, grande, com setas dos lados (UP / DOWN).
    if (threadsInput > 0) (void)snprintf(text, sizeof(text), "%d", threadsInput);
    else (void)snprintf(text, sizeof(text), "_");
    const Vector2 ns = TextMeasure_Get(&numMeasure, mainFont, text, 110, TEXT_SPACING);
    DrawOptionText(text, 640.0f - ns.x * 0.5f + TEXT_SHADOW, THR_NUM_CY - ns.y * 0.5f, 110, WHITE, BLACK);
    const Color arrow = Fade(OPT_ACCENT, 0.55f + 0.45f * OptUi_Pulse());
    OptUi_Arrow(640.0f - 170.0f, THR_NUM_CY, -1, arrow);
    OptUi_Arrow(640.0f + 170.0f, THR_NUM_CY, 1, arrow);

    // Medidor: um segmento por thread da CPU; acesos = limite. Acima do que a CPU tem fica laranja.
    const int segs = cores < 1 ? 1 : (cores > THREADS_MAX ? THREADS_MAX : cores);
    const float gap = segs > 32 ? 2.0f : 4.0f;
    const float segW = (THR_METER_W - gap * (float)(segs - 1)) / (float)segs;
    const Color lit = threadsInput > cores ? (Color) {255, 150, 60, 255} : OPT_ACCENT;
    for (int s = 0; s < segs; s++)
        DrawRectangleRec((Rectangle) {640.0f - THR_METER_W * 0.5f + (float)s * (segW + gap), THR_METER_Y, segW, 14.0f},
                         s < threadsInput ? lit : (Color) {255, 255, 255, 25});

    DrawCentered(&captionMeasure, "type a number (1-64) or use UP / DOWN", 640.0f, 470.0f, 22, 1, GRAY);

    OptUi_Footer(UI_FOOT_X, UI_FOOT_CY,
                 (const char*[]) {"0-9", "type", "UP/DOWN", "adjust", "BACKSPACE", "erase", "ENTER", "save", "ESC", "cancel"}, 10);
}
