/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * ModsMenu.c - menu de Mods estilo Psych (hub de modding). Lista em ordem de prioridade (topo vence),
 * liga/desliga, runsGlobally do pack.json e opcoes de data/settings.json (lidas por getModSetting).
 */
#include "scenes/modding/ModsMenu.h"
#include "scenes/modding/ModdingMenuInternal.h"
#include "scenes/api/FontLoader.h"
#include "core/ModList.h"
#include "data/mod/ModSettings.h"
#include "GameData.h"
#include "Game.h"
#include "yyjson.h"

#include <stdio.h>
#include <string.h>

#define ROW_H     58.0f
#define ROWS      7
#define SET_ROW_H 38.0f
#define SET_ROWS  6

static const Rectangle listR = {50.0f, 120.0f, 520.0f, 480.0f};
static const Rectangle infoR = {600.0f, 120.0f, 630.0f, 480.0f};
static const Rectangle setBtn = {620.0f, 548.0f, 230.0f, 38.0f};
#define LIST_TOP (listR.y + 58.0f)
#define SET_TOP  (infoR.y + 196.0f)

static const Color muted = {150, 150, 160, 255};
static const Color offColor = {110, 110, 120, 255};

static int sel, setSel, infoFor = -1;
static float scroll, setScroll, wheelAcc;
static char inSettings, changed, setDirty, hasSettings;
static char title[64];
static char desc[MODDING_MSG_CAP];
static Color target, accent;
static Texture2D icon;
static ModSettingList setList;

static char Hit(int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); }
static unsigned char Byte(double v) { return (unsigned char)(v < 0.0 ? 0.0 : (v > 255.0 ? 255.0 : v)); }

/* pack.json (nome, descricao, cor), pack.png e se tem opcoes. So do mod selecionado. */
static void LoadInfo(int i)
{
    char path[320];
    const char *root = ModList_Root(i);

    infoFor = i;
    if (icon.id != 0) UnloadTexture(icon);
    icon = (Texture2D){0};
    snprintf(title, sizeof(title), "%s", ModList_Name(i));
    desc[0] = '\0';
    target = (Color){102, 90, 255, 255}; /* cor padrao da Psych */

    snprintf(path, sizeof(path), "%s/pack.json", root);
    yyjson_doc *d = FileExists(path)
        ? yyjson_read_file(path, YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS, NULL, NULL) : NULL;
    yyjson_val *r = yyjson_doc_get_root(d);
    const char *s = yyjson_get_str(yyjson_obj_get(r, "name"));
    if (s != NULL && s[0]) snprintf(title, sizeof(title), "%s", s);
    s = yyjson_get_str(yyjson_obj_get(r, "description"));
    if (s != NULL) snprintf(desc, sizeof(desc), "%s", s);
    yyjson_val *c = yyjson_obj_get(r, "color");
    if (yyjson_arr_size(c) >= 3)
        target = (Color){Byte(yyjson_get_num(yyjson_arr_get(c, 0))), Byte(yyjson_get_num(yyjson_arr_get(c, 1))),
                         Byte(yyjson_get_num(yyjson_arr_get(c, 2))), 255};
    yyjson_doc_free(d);

    snprintf(path, sizeof(path), "%s/pack.png", root);
    if (FileExists(path)) icon = Render_LoadTexture(path);
    snprintf(path, sizeof(path), "%s/data/settings.json", root);
    hasSettings = (char)FileExists(path);
}

static void Toggle(int i)
{
    ModList_SetEnabled(i, !ModList_Enabled(i));
    changed = 1;
}

/* Algum desligado: liga todos. Todos ligados: desliga todos. */
static void ToggleAll(void)
{
    const int n = ModList_Count();
    char anyOff = 0;
    for (int i = 0; i < n && !anyOff; i++) anyOff = !ModList_Enabled(i);
    for (int i = 0; i < n; i++) ModList_SetEnabled(i, anyOff);
    changed = 1;
}

static void Move(int to)
{
    if (to < 0 || to >= ModList_Count() || to == sel) return;
    ModList_Move(sel, to);
    sel = to;
    infoFor = to; /* mesmo mod, so mudou de lugar */
    changed = 1;
}

static void OpenSettings(void)
{
    if (!hasSettings || ModSettings_Load(ModList_Root(sel), ModList_Name(sel), &setList) <= 0) return;
    inSettings = 1;
    setSel = 0;
    setScroll = 0.0f;
}

static void CloseSettings(void)
{
    if (setDirty) ModSettings_Save(&setList);
    setDirty = 0;
    inSettings = 0;
}

static float ScrollTarget(int s, int n, int rows)
{
    float t = (float)(s - rows / 2);
    const float max = (float)(n > rows ? n - rows : 0);
    return t < 0.0f ? 0.0f : (t > max ? max : t);
}

/* Roda do mouse: +1/-1 por clique (touchpad manda fracoes). */
static int WheelSteps(void)
{
    wheelAcc += GetMouseWheelMove();
    if (wheelAcc >= 1.0f) { wheelAcc -= 1.0f; return -1; }
    if (wheelAcc <= -1.0f) { wheelAcc += 1.0f; return 1; }
    return 0;
}

static void UpdateSettings(Vector2 m)
{
    const int n = setList.count;
    ModSetting *s;
    int dir = 0;

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_TAB)) {
        CloseSettings();
        return;
    }
    if (Hit(KEY_UP) || Hit(KEY_W)) setSel = (setSel + n - 1) % n;
    if (Hit(KEY_DOWN) || Hit(KEY_S)) setSel = (setSel + 1) % n;
    const int w = WheelSteps();
    if (w != 0) setSel = (setSel + n + w) % n;

    if (Hit(KEY_LEFT) || Hit(KEY_A)) dir = -1;
    if (Hit(KEY_RIGHT) || Hit(KEY_D) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)) dir = 1;

    /* clique: seleciona; no ja selecionado muda o valor (direito volta) */
    for (int i = 0; i < n; i++) {
        const float y = SET_TOP + ((float)i - setScroll) * SET_ROW_H;
        if (y < SET_TOP - 1.0f || y > SET_TOP + (SET_ROWS - 1) * SET_ROW_H + 1.0f) continue;
        if (!CheckCollisionPointRec(m, (Rectangle){infoR.x + 14.0f, y, infoR.width - 28.0f, SET_ROW_H - 4.0f})) continue;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { if (i == setSel) dir = 1; setSel = i; }
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && i == setSel) dir = -1;
    }

    s = &setList.items[setSel];
    if (dir != 0 && s->type != MODSET_KEYBIND) { ModSettings_Step(s, dir); setDirty = 1; }
    if (IsKeyPressed(KEY_R) && s->value != s->def) { s->value = s->def; setDirty = 1; }
}

void ModsMenu_Enter(void)
{
    ModList_Rescan();
    sel = 0;
    scroll = 0.0f;
    wheelAcc = 0.0f;
    inSettings = changed = setDirty = 0;
    infoFor = -1;
    accent = target = (Color){102, 90, 255, 255};
    if (ModList_Count() > 0) LoadInfo(0);
    accent = target;
}

char ModsMenu_Update(void)
{
    const int n = ModList_Count();
    const Vector2 m = RayGame_MouseWorld();
    float k = RayGame_DeltaTime() * 10.0f;
    if (k > 1.0f) k = 1.0f;

    accent = ColorLerp(accent, target, k * 0.6f);
    scroll += (ScrollTarget(sel, n, ROWS) - scroll) * k;
    setScroll += (ScrollTarget(setSel, setList.count, SET_ROWS) - setScroll) * k;

    if (inSettings) {
        UpdateSettings(m);
        return 0;
    }
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) return 1;
    if (n == 0) return 0;

    const char shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    const char ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    int dir = 0;
    if (Hit(KEY_UP) || Hit(KEY_W)) dir = -1;
    else if (Hit(KEY_DOWN) || Hit(KEY_S)) dir = 1;
    if (CheckCollisionPointRec(m, listR)) dir += WheelSteps();

    if (dir != 0) {
        if (shift) Move(sel + dir);
        else sel = (sel + n + dir) % n;
    }
    if (IsKeyPressed(KEY_HOME)) Move(0);
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE)) Toggle(sel);
    if (ctrl && IsKeyPressed(KEY_A)) ToggleAll();
    if (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_RIGHT)) OpenSettings();

    /* mouse: clique na linha seleciona; na caixinha liga/desliga */
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        for (int i = 0; i < n; i++) {
            const float y = LIST_TOP + ((float)i - scroll) * ROW_H;
            if (y < LIST_TOP - 1.0f || y > LIST_TOP + (ROWS - 1) * ROW_H + 1.0f) continue;
            if (!CheckCollisionPointRec(m, (Rectangle){listR.x + 12.0f, y, listR.width - 24.0f, ROW_H - 6.0f})) continue;
            sel = i;
            if (m.x < listR.x + 64.0f) Toggle(i);
        }
        if (hasSettings && CheckCollisionPointRec(m, setBtn)) OpenSettings();
    }

    if (infoFor != sel) LoadInfo(sel);
    return 0;
}

void ModsMenu_Leave(void)
{
    if (inSettings) CloseSettings();
    if (changed) GameData_Flush();
    changed = 0;
    if (icon.id != 0) UnloadTexture(icon);
    icon = (Texture2D){0};
    infoFor = -1;
}

/* ------------------------------------------------------------------------- */
/* Draw                                                                      */
/* ------------------------------------------------------------------------- */

/* Some nas bordas da area de rolagem. */
static float RowAlpha(float y, float top, float bottom, float h)
{
    float a = 1.0f;
    if (y < top) a = 1.0f - (top - y) / h;
    if (y + h > bottom) a = 1.0f - (y + h - bottom) / h;
    return a < 0.0f ? 0.0f : a;
}

/* Corta o texto para caber em maxW (com ".."). */
static const char *Fit(const char *text, float maxW, float size, char *buf, size_t cap)
{
    if (MeasureTextEx(mainFont, text, size, 1).x <= maxW) return text;
    size_t len = strlen(text);
    if (len >= cap - 3) len = cap - 3;
    memcpy(buf, text, len);
    do {
        while (len > 0 && ((unsigned char)buf[len - 1] & 0xC0) == 0x80) len--;
        if (len > 0) len--;
        memcpy(buf + len, "..", 3);
    } while (len > 0 && MeasureTextEx(mainFont, buf, size, 1).x > maxW);
    return buf;
}

static void Panel(Rectangle r)
{
    DrawRectangleRec(r, (Color){10, 10, 16, 205});
    DrawRectangleLinesEx(r, 2, Fade(accent, 0.7f));
}

static float Tag(float x, float y, const char *text, Color c)
{
    const float w = MeasureTextEx(mainFont, text, 16, 1).x + 16.0f;
    DrawRectangleRec((Rectangle){x, y, w, 24.0f}, Fade(c, 0.25f));
    DrawRectangleLinesEx((Rectangle){x, y, w, 24.0f}, 1, c);
    DrawTextEx(mainFont, text, (Vector2){x + 8.0f, y + 4.0f}, 16, 1, c);
    return x + w + 8.0f;
}

static void DrawList(int n)
{
    char buf[80];
    const float bottom = LIST_TOP + ROWS * ROW_H;

    snprintf(buf, sizeof(buf), "INSTALLED (%d)", n);
    DrawTextEx(mainFont, buf, (Vector2){listR.x + 20.0f, listR.y + 14.0f}, 22, 2, accent);
    DrawTextEx(mainFont, "top = priority", (Vector2){listR.x + listR.width - 150.0f, listR.y + 18.0f}, 17, 1, muted);
    if (n == 0) {
        DrawTextEx(mainFont, "No mods in assets/mods.", (Vector2){listR.x + 20.0f, LIST_TOP + 10.0f}, 20, 1, muted);
        return;
    }

    for (int i = 0; i < n; i++) {
        const float y = LIST_TOP + ((float)i - scroll) * ROW_H;
        const float a = RowAlpha(y, LIST_TOP, bottom, ROW_H);
        if (a <= 0.02f) continue;
        const char on = ModList_Enabled(i);
        const char global = ModList_Global(i);
        const Rectangle rr = {listR.x + 12.0f, y, listR.width - 24.0f, ROW_H - 6.0f};
        const Rectangle cb = {rr.x + 14.0f, y + 14.0f, 24.0f, 24.0f};

        DrawRectangleRec(rr, i == sel ? Fade(accent, 0.35f * a) : Fade(WHITE, 0.05f * a));
        if (i == sel) DrawRectangleRec((Rectangle){rr.x, rr.y, 4.0f, rr.height}, Fade(accent, a));
        DrawRectangleLinesEx(cb, 2, Fade(on ? selectedColor : offColor, a));
        if (on) DrawRectangleRec((Rectangle){cb.x + 6.0f, cb.y + 6.0f, 12.0f, 12.0f}, Fade(selectedColor, a));

        snprintf(buf, sizeof(buf), "%d", i + 1);
        DrawTextEx(mainFont, buf, (Vector2){rr.x + 50.0f, y + 16.0f}, 17, 1, Fade(muted, a));
        DrawTextEx(mainFont, Fit(ModList_Name(i), rr.width - (global ? 180.0f : 100.0f), 24, buf, sizeof(buf)),
                   (Vector2){rr.x + 84.0f, y + 12.0f}, 24, 1, Fade(on ? WHITE : offColor, a));
        if (global)
            DrawTextEx(mainFont, "GLOBAL", (Vector2){rr.x + rr.width - 76.0f, y + 16.0f}, 16, 1, Fade(accent, a));
    }
}

static void DrawSettings(void)
{
    char val[96], buf[80];
    const float bottom = SET_TOP + SET_ROWS * SET_ROW_H;
    const float right = infoR.x + infoR.width - 30.0f;

    for (int i = 0; i < setList.count; i++) {
        const ModSetting *s = &setList.items[i];
        const float y = SET_TOP + ((float)i - setScroll) * SET_ROW_H;
        const float a = RowAlpha(y, SET_TOP, bottom, SET_ROW_H);
        if (a <= 0.02f) continue;
        const char cur = i == setSel;

        if (cur) DrawRectangleRec((Rectangle){infoR.x + 14.0f, y, infoR.width - 28.0f, SET_ROW_H - 4.0f}, Fade(accent, 0.3f * a));
        DrawTextEx(mainFont, Fit(s->name, 330.0f, 21, buf, sizeof(buf)), (Vector2){infoR.x + 26.0f, y + 7.0f}, 21, 1, Fade(WHITE, a));

        ModSettings_Format(s, val, sizeof(val));
        if (cur && s->type != MODSET_KEYBIND) {
            char tmp[96];
            snprintf(tmp, sizeof(tmp), "<  %s  >", val);
            snprintf(val, sizeof(val), "%s", tmp);
        }
        const Color vc = s->type == MODSET_BOOL ? (s->value != 0.0 ? selectedColor : offColor) : WHITE;
        const float w = MeasureTextEx(mainFont, val, 21, 1).x;
        DrawTextEx(mainFont, val, (Vector2){right - w, y + 7.0f}, 21, 1, Fade(vc, a));
    }
    const ModSetting *s = &setList.items[setSel];
    (void)Modding_Wrapped(2, s->desc[0] ? s->desc : "No description provided.",
                          infoR.x + 26.0f, bottom + 6.0f, infoR.width - 52.0f, 18, muted);
}

static void DrawInfo(int n)
{
    const Rectangle ic = {infoR.x + 20.0f, infoR.y + 20.0f, 150.0f, 150.0f};
    char buf[48];
    float y, x;

    if (n == 0) {
        DrawTextEx(mainFont, "Import mods in the Import Mod tab.", (Vector2){infoR.x + 20.0f, infoR.y + 20.0f}, 20, 1, muted);
        return;
    }

    if (icon.id != 0) {
        DrawTexturePro(icon, (Rectangle){0, 0, (float)icon.width, (float)icon.height}, ic, (Vector2){0}, 0.0f, WHITE);
    } else {
        DrawRectangleRec(ic, Fade(accent, 0.25f));
        Modding_DrawModsIcon(ic.x + 35.0f, ic.y + 35.0f, 80.0f, accent);
    }

    y = Modding_Wrapped(0, title, ic.x + 170.0f, ic.y, infoR.width - 210.0f, 34, WHITE);
    DrawTextEx(mainFont, ModList_Root(sel), (Vector2){ic.x + 170.0f, y + 2.0f}, 17, 1, muted);

    x = ic.x + 170.0f;
    y = ic.y + ic.height - 26.0f;
    x = Tag(x, y, ModList_Enabled(sel) ? "ENABLED" : "DISABLED", ModList_Enabled(sel) ? selectedColor : RED);
    if (ModList_Global(sel)) x = Tag(x, y, "RUNS GLOBALLY", accent);
    snprintf(buf, sizeof(buf), "PRIORITY #%d", sel + 1);
    (void)Tag(x, y, buf, muted);

    DrawRectangleRec((Rectangle){infoR.x + 20.0f, infoR.y + 186.0f, infoR.width - 40.0f, 1.0f}, Fade(WHITE, 0.15f));

    if (inSettings) {
        DrawSettings();
        return;
    }
    (void)Modding_Wrapped(1, desc[0] ? desc : "No description provided.",
                          infoR.x + 26.0f, infoR.y + 200.0f, infoR.width - 52.0f, 21, (Color){228, 228, 236, 255});
    if (hasSettings) {
        DrawRectangleRec(setBtn, Fade(accent, 0.3f));
        DrawRectangleLinesEx(setBtn, 2, accent);
        DrawTextEx(mainFont, "SETTINGS  (TAB)", (Vector2){setBtn.x + 16.0f, setBtn.y + 9.0f}, 20, 1, WHITE);
    }
}

void ModsMenu_Draw(void)
{
    const int n = ModList_Count();

    Modding_DrawTinted(accent);
    Modding_Text("MODS", 56.0f, 40.0f, 46.0f, 4.0f, WHITE, 1);

    Panel(listR);
    Panel(infoR);
    DrawList(n);
    DrawInfo(n);

    Modding_Text(inSettings ? "UP/DOWN select   LEFT/RIGHT change   R default   ESC save & back"
                            : "ENTER on/off   SHIFT+UP/DOWN move   HOME top   CTRL+A all   TAB settings   ESC back",
                 50.0f, 626.0f, 20.0f, 1.0f, Fade(WHITE, 0.85f), 0);

    Render_StopCamera();
}
