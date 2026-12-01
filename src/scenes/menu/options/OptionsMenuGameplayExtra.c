/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * OptionsMenuGameplayExtra.c - tela "Gameplay Extra" (aberta pela opcao em [Other]):
 * Co-Op (2 jogadores no mesmo teclado, com nome e teclas de cada um) e Play as (Boyfriend ou Opponent).
 * Os valores ficam em gameOptions (GameData) e sao gravados ao fechar a tela.
 */
#include "scenes/api/FontLoader.h"
#include "scenes/menu/options/OptionsMenuInternal.h"
#include "GameData.h"
#include "rendering/TextMeasure.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Linhas da tela, de cima para baixo. */
enum { GX_COOP, GX_PLAY_AS, GX_P1_NAME, GX_P1_KEYS, GX_P2_NAME, GX_P2_KEYS, GX_COUNT };

bool gameplayExtraScreen;     // tela aberta
static int gxSel;             // linha selecionada (GX_*)
static int gxEditName = -1;   // jogador com o nome em edicao (0 ou 1); -1 = nenhum
static int gxCapture = -1;    // jogador com as teclas em captura (0 ou 1); -1 = nenhum
static int gxStep;            // 0..3 = esperando a tecla dessa direcao; 4 = confirmar
static int gxKeys[4];         // teclas capturadas ate agora
static char gxName[2][COOP_NAME_MAX]; // copia de trabalho do nome enquanto edita
static const char* gxMsg = "";

static const char* const GX_LANES[4] = {"LEFT", "DOWN", "UP", "RIGHT"};

/* Descarta teclas e digitacao acumuladas (o Enter que abriu a acao nao pode contar). */
static void DrainInput(void) {
    while (GetKeyPressed() != 0) {}
    while (GetCharPressed() != 0) {}
}

void GameplayExtra_Begin(void) {
    gameplayExtraScreen = true;
    gxSel = GX_COOP;
    gxEditName = -1;
    gxCapture = -1;
    gxMsg = "";
    DrainInput();
}

static void Close(void) {
    GameData_Flush();
    gameplayExtraScreen = false;
}

static void BeginName(int p) {
    memcpy(gxName[p], gameOptions.coopName[p], COOP_NAME_MAX);
    gxEditName = p;
    gxMsg = "";
    DrainInput();
}

/* Fim da edicao do nome: keep = grava; senao descarta. Nome so com espacos vira vazio (usa "Player N"). */
static void EndName(bool keep) {
    if (keep) {
        bool blank = true;
        for (const char* c = gxName[gxEditName]; *c; c++)
            if (*c != ' ') { blank = false; break; }
        if (blank) gxName[gxEditName][0] = 0;
        memcpy(gameOptions.coopName[gxEditName], gxName[gxEditName], COOP_NAME_MAX);
        GameData_Flush();
    }
    gxEditName = -1;
}

static void UpdateName(void) {
    const int p = gxEditName;

    if (IsKeyPressed(KEY_ESCAPE)) { EndName(false); return; }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) { EndName(true); return; }

    if (IsKeyPressed(KEY_BACKSPACE)) {
        const size_t len = strlen(gxName[p]);
        if (len > 0) gxName[p][len - 1] = 0;
    }

    int ch;
    while ((ch = GetCharPressed()) != 0) {
        const size_t len = strlen(gxName[p]);
        if (ch >= 0x20 && ch <= 0x7E && len < COOP_NAME_MAX - 1) {
            gxName[p][len] = (char)ch;
            gxName[p][len + 1] = 0;
        }
    }
}

static void BeginCapture(int p) {
    gxCapture = p;
    gxStep = 0;
    gxMsg = "";
    memset(gxKeys, 0, sizeof(gxKeys));
    DrainInput();
}

/* Tecla ja usada: nas capturadas agora ou nas do outro jogador. */
static bool KeyTaken(int p, int key) {
    for (int k = 0; k < gxStep; k++)
        if (gxKeys[k] == key) return true;
    for (int k = 0; k < 4; k++)
        if (gameOptions.coopKeys[1 - p][k] == key) return true;
    return false;
}

static void UpdateCapture(void) {
    const int p = gxCapture;
    const int key = GetKeyPressed();   // consome a fila sempre, para nao sobrar tecla de um passo para outro

    if (IsKeyPressed(KEY_ESCAPE)) { gxCapture = -1; return; }   // cancela e mantem as antigas

    if (gxStep == 4) {
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
            memcpy(gameOptions.coopKeys[p], gxKeys, sizeof(gxKeys));
            GameData_Flush();
            gxCapture = -1;
        } else if (IsKeyPressed(KEY_BACKSPACE)) {
            gxStep = 3;
            gxMsg = "";
        }
        return;
    }

    if (IsKeyPressed(KEY_BACKSPACE)) {   // volta uma direcao
        if (gxStep > 0) gxStep--;
        gxMsg = "";
        return;
    }

    if (key == 0) return;
    if (key == KEY_ENTER || key == KEY_KP_ENTER) { gxMsg = "ENTER e reservado"; return; }
    if (KeyTaken(p, key)) { gxMsg = "Tecla ja usada"; return; }

    gxKeys[gxStep++] = key;
    gxMsg = "";
}

void GameplayExtra_Update(void) {
    if (gxCapture >= 0) { UpdateCapture(); return; }
    if (gxEditName >= 0) { UpdateName(); return; }

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) { Close(); return; }

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) gxSel = (gxSel + 1) % GX_COUNT;
    else if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) gxSel = (gxSel + GX_COUNT - 1) % GX_COUNT;

    const bool side = IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D);
    const bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);

    if (gxSel == GX_COOP && (side || enter)) {
        gameOptions.coopOn = !gameOptions.coopOn;
        GameData_Flush();
    } else if (gxSel == GX_PLAY_AS && (side || enter)) {
        gameOptions.playAsOpponent = !gameOptions.playAsOpponent;
        GameData_Flush();
    } else if (enter) {
        switch (gxSel) {
            case GX_P1_NAME:  BeginName(0); break;
            case GX_P2_NAME:  BeginName(1); break;
            case GX_P1_KEYS:  BeginCapture(0); break;
            case GX_P2_KEYS:  BeginCapture(1); break;
            default: break;
        }
    }
}

/* Layout: secoes MODE, PLAYER 1 e PLAYER 2 no card; y do topo de cada linha (GX_*). */
static const float GX_Y[GX_COUNT] = {174.0f, 230.0f, 326.0f, 382.0f, 478.0f, 534.0f};
static const float GX_SECTION_Y[3] = {146.0f, 298.0f, 450.0f};
static const Color GX_PLAYER_COLOR[2] = {{90, 200, 255, 255}, {255, 120, 170, 255}};
#define GX_CY(row) (GX_Y[row] + (UI_ROW_H - 6.0f) * 0.5f)   // centro vertical da linha
#define GX_FIELD_W 340.0f
#define GX_NOTE_W 34.0f   // nota da coluna antes de cada tecla

/* Rotulo da linha; nome e teclas ficam apagados com o Co-Op desligado (so valem no Co-Op). */
static void GxRow(int row, const char* label, bool coopOnly) {
    const bool sel = row == gxSel;
    OptUi_Row(GX_Y[row], sel, coopOnly && !gameOptions.coopOn && !sel, label, sel ? WHITE : UI_DIM);
}

/* Seletor "< Boyfriend >". */
static void DrawPlayAs(void) {
    static TextMeasure whoMeasure;
    const bool sel = gxSel == GX_PLAY_AS;
    const float cy = GX_CY(GX_PLAY_AS);
    const Rectangle box = {UI_VALUE_R - 260.0f, cy - 19.0f, 260.0f, 38.0f};
    const char* who = gameOptions.playAsOpponent ? "Opponent" : "Boyfriend";

    DrawRectangleRounded(box, 0.5f, 8, (Color) {0, 0, 0, 90});
    const Vector2 ts = TextMeasure_Get(&whoMeasure, mainFont, who, 26, 1.0f);
    DrawTextEx(mainFont, who, (Vector2) {box.x + (box.width - ts.x) * 0.5f, cy - ts.y * 0.5f}, 26, 1.0f, sel ? WHITE : UI_DIM);
    const Color arrow = sel ? OPT_ACCENT : (Color) {255, 255, 255, 60};
    OptUi_Arrow(box.x + 22.0f, cy, -1, arrow);
    OptUi_Arrow(box.x + box.width - 22.0f, cy, 1, arrow);
}

/* Campo do nome: vazio mostra "Player N" apagado; em edicao, borda amarela e cursor piscando. */
static void DrawNameField(int p, int row) {
    static TextMeasure nameMeasure[2];
    const bool editing = gxEditName == p;
    const bool sel = row == gxSel;
    const float cy = GX_CY(row);
    const Rectangle f = {UI_VALUE_R - GX_FIELD_W, cy - 19.0f, GX_FIELD_W, 38.0f};

    DrawRectangleRounded(f, 0.35f, 8, (Color) {6, 6, 10, 200});
    DrawRectangleRoundedLinesEx(f, 0.35f, 8, editing ? 2.0f : 1.0f,
                                editing ? Fade(OPT_ACCENT, 0.6f + 0.4f * OptUi_Pulse()) : (Color) {255, 255, 255, 40});

    const char* text = editing ? gxName[p] : gameOptions.coopName[p];
    char placeholder[16];
    (void)snprintf(placeholder, sizeof(placeholder), "Player %d", p + 1);
    const bool empty = text[0] == 0;
    Color ink = empty ? (Color) {255, 255, 255, 70} : (sel ? WHITE : UI_DIM);
    if (!gameOptions.coopOn && !sel) ink.a /= 2;
    DrawTextEx(mainFont, empty ? placeholder : text, (Vector2) {f.x + 14.0f, cy - 12.0f}, 24, 1.0f, ink);

    if (editing && fmodf((float)GetTime(), 1.0f) < 0.55f) {
        const float tw = empty ? 0.0f : TextMeasure_Get(&nameMeasure[p], mainFont, text, 24, 1.0f).x;
        DrawRectangleRec((Rectangle) {f.x + 16.0f + tw, cy - 12.0f, 3.0f, 24.0f}, OPT_ACCENT);
    }
}

/* As 4 teclas do jogador: nota da coluna (com a cor dela) + keycap, alinhadas a direita.
   Em captura: as ja escolhidas verdes, a atual "?" pulsando, as que faltam "-". */
static void DrawKeysField(int p, int row) {
    const bool cap = gxCapture == p;
    const bool sel = row == gxSel;
    const bool dim = !gameOptions.coopOn && !sel && !cap;
    const float cy = GX_CY(row);
    const float pulse = OptUi_Pulse();

    char names[4][16];
    float total = 0.0f;
    for (int k = 0; k < 4; k++) {
        if (cap && k >= gxStep) (void)snprintf(names[k], sizeof(names[k]), "%s", k == gxStep ? "?" : "-");
        else Options_KeyName(cap ? gxKeys[k] : gameOptions.coopKeys[p][k], names[k], sizeof(names[k]));
        total += GX_NOTE_W + OptUi_KeycapWidth(names[k], 22.0f) + (k < 3 ? 14.0f : 0.0f);
    }

    float x = UI_VALUE_R - total;
    for (int k = 0; k < 4; k++) {
        NoteColors_DrawNoteIcon(k, x + 14.0f, cy, 0.19f);
        x += GX_NOTE_W;

        Color edge = {255, 255, 255, (unsigned char)(sel ? 80 : 40)};
        Color ink = sel ? WHITE : UI_DIM;
        if (cap && k < gxStep)       { edge = UI_OK; ink = WHITE; }
        else if (cap && k == gxStep) { edge = Fade(OPT_ACCENT, 0.5f + 0.5f * pulse); ink = OPT_ACCENT; }
        else if (cap)                { edge = (Color) {255, 255, 255, 30}; ink = (Color) {255, 255, 255, 80}; }
        if (dim) ink.a /= 2;
        x += OptUi_Keycap(x, cy, names[k], 22.0f, edge, ink) + 14.0f;
    }
}

static void DrawPlayer(int p) {
    const int nameRow = p == 0 ? GX_P1_NAME : GX_P2_NAME;
    const int keysRow = p == 0 ? GX_P1_KEYS : GX_P2_KEYS;

    GxRow(nameRow, "Name", true);
    DrawNameField(p, nameRow);

    if (gxCapture == p) {   // o rotulo vira a instrucao do passo atual
        char label[32];
        if (gxStep < 4) (void)snprintf(label, sizeof(label), "Press %s", GX_LANES[gxStep]);
        else (void)snprintf(label, sizeof(label), "ENTER to save");
        OptUi_Row(GX_Y[keysRow], true, false, label, gxStep < 4 ? OPT_ACCENT : UI_OK);
    } else {
        GxRow(keysRow, "Keys", true);
    }
    DrawKeysField(p, keysRow);
}

void GameplayExtra_Draw(void) {
    OptUi_Backdrop("GAMEPLAY EXTRA");
    OptUi_Card(UI_CARD);

    OptUi_Section(GX_SECTION_Y[0], "MODE", OPT_ACCENT);
    OptUi_Section(GX_SECTION_Y[1], "PLAYER 1", GX_PLAYER_COLOR[0]);
    OptUi_Section(GX_SECTION_Y[2], "PLAYER 2", GX_PLAYER_COLOR[1]);

    GxRow(GX_COOP, "Co-Op", false);
    OptUi_Toggle(UI_VALUE_R, GX_CY(GX_COOP), gameOptions.coopOn);
    GxRow(GX_PLAY_AS, "Play as", false);
    DrawPlayAs();

    DrawPlayer(0);
    DrawPlayer(1);

    // Rodape: o que as teclas fazem agora.
    if (gxCapture >= 0 && gxStep == 4)
        OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"ENTER", "save", "BACKSPACE", "undo", "ESC", "cancel"}, 6);
    else if (gxCapture >= 0)
        OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"BACKSPACE", "undo", "ESC", "cancel"}, 4);
    else if (gxEditName >= 0)
        OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"ENTER", "save", "ESC", "cancel"}, 4);
    else if (gxSel <= GX_PLAY_AS)
        OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"UP/DOWN", "move", "LEFT/RIGHT", "change", "ESC", "back"}, 6);
    else
        OptUi_Footer(UI_FOOT_X, UI_FOOT_CY, (const char*[]) {"UP/DOWN", "move", "ENTER", "edit", "ESC", "back"}, 6);
    OptUi_Message(gxMsg);
}
