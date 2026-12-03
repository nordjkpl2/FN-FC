/*
 * Friday Night Funkin' C Engine
 * (c) 2026 nordjkpl
 * EnterToPlay.c - title screen: logo no beat, chao em perspectiva, aneis e visualizer do audio.
 */

#include "scenes/api/FontLoader.h"
#include "scenes/menu/MenuState.h"
#include "scenes/menu/EnterToPlay.h"
#include "scenes/menu/MenuAudioLevel.h"
#include "core/AudioPath.h"
#include "rendering/TextMeasure.h"

#include <math.h>
#include <stdbool.h>
#include "Game.h"
#include "logic/beatmanager/BeatManager.h"

#define SW 1280.0f
#define SH 720.0f

#define TITLE_SWITCH_TIME 1.4f   /* troca de cena depois do ENTER */
#define TITLE_WIPE_START 0.75f   /* cortina comeca aqui */
#define TITLE_WIPE_SPEED 1800.0f
#define TITLE_WIPE_EDGE 160.0f
#define TITLE_FLASH_TIME 0.35f

#define LOGO_CX 640.0f
#define LOGO_CY 280.0f
#define LOGO_SCALE 0.62f          /* logo.png e 600x600 */
#define LOGO_LERP_SPEED 10.0f

#define HORIZON_Y 470.0f          /* linha do horizonte do chao */
#define GRID_V_LINES 22
#define GRID_H_LINES 12

#define RING_COUNT 4
#define RING_LIFE 0.9f

#define BAR_COUNT 64              /* visualizer: espelhado a partir do centro */
#define BAR_MAX_H 110.0f
#define BAR_SAMPLE_RATE 45.0f     /* amostras por segundo (independe do FPS) */

static const Color TITLE_PINK = {255, 64, 150, 255};
static const Color TITLE_CYAN = {80, 200, 255, 255};
static const Color TITLE_SKY_TOP = {8, 6, 20, 255};
static const Color TITLE_SKY_BOTTOM = {44, 12, 58, 255};

static BeatManager beatHandle;
static Texture2D logo;
static Sound sfxConfirm;

static float logoScale = 1.0f;
static float enterElapsed;
static float beatPulse;           /* 1 no beat, cai ate 0 */
static float gridScroll;          /* 0..1: linhas do chao vindo na direcao da camera */

static float ringAge[RING_COUNT];
static int ringNext;

static float history[BAR_COUNT / 2]; /* [0] = mais novo */
static float envelope;
static float sampleAcc;

static bool pressedEnter;

static void EnterToPlay_OnBeatHit(void)
{
    logoScale = 1.08f;
    beatPulse = 1.0f;
    ringAge[ringNext] = 0.0f;
    ringNext = (ringNext + 1) % RING_COUNT;
}

static void EnterToPlay_Create([[maybe_unused]] RayScene *scene)
{
    pressedEnter = false;
    logoScale = 1.0f;
    enterElapsed = 0.0f;
    beatPulse = 0.0f;
    gridScroll = 0.0f;
    envelope = 0.0f;
    sampleAcc = 0.0f;
    ringNext = 0;
    for (int i = 0; i < RING_COUNT; i++) ringAge[i] = RING_LIFE;
    for (int i = 0; i < BAR_COUNT / 2; i++) history[i] = 0.0f;

    logo = Render_LoadTexture("assets/images/title/logo.png");
    SetTextureFilter(logo, TEXTURE_FILTER_BILINEAR);
    sfxConfirm = AudioPath_LoadSound("assets/sounds/menu/confirm.ogg");

    BeatManager_New(&beatHandle);
    beatHandle.bpm = 102;
    beatHandle.music = &gameMusic;
    beatHandle.loop = 1;

    MenuAudioLevel_Begin();
}

/* Visualizer: o envelope do pico entra no centro e "anda" para as bordas, numa taxa fixa. */
static void Visualizer_Update(float dt)
{
    const float level = MenuAudioLevel_Take();
    envelope = fmaxf(level, envelope * expf(-dt * 9.0f));

    sampleAcc += dt * BAR_SAMPLE_RATE;
    while (sampleAcc >= 1.0f)
    {
        sampleAcc -= 1.0f;
        for (int i = BAR_COUNT / 2 - 1; i > 0; i--)
            history[i] = history[i - 1] * 0.97f;
        history[0] = fminf(envelope, 1.0f);
    }
}

static void EnterToPlay_Update([[maybe_unused]] RayScene *scene)
{
    float dt = RayGame_DeltaTime();
    if (!(dt > 0.0f))
        dt = 0.0f;

    BeatManager_Update(&beatHandle, NULL, EnterToPlay_OnBeatHit);
    Visualizer_Update(dt);

    const float blend = 1.0f - expf(-LOGO_LERP_SPEED * dt);
    logoScale += (1.0f - logoScale) * blend;
    beatPulse *= expf(-dt * 5.0f);
    for (int i = 0; i < RING_COUNT; i++)
        ringAge[i] += dt;

    /* Chao anda uma linha por beat (102 bpm); mais rapido depois do ENTER. */
    gridScroll += dt * (102.0f / 60.0f) * (pressedEnter ? 4.0f : 1.0f);
    gridScroll -= floorf(gridScroll);

    if (!pressedEnter)
    {
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            pressedEnter = true;
            enterElapsed = 0.0f;
            PlaySound(sfxConfirm);
        }
        return;
    }

    enterElapsed += dt;
    if (enterElapsed >= TITLE_SWITCH_TIME)
        MenuState_SetScene();
}

/* Ceu em gradiente + chao em perspectiva (linhas indo ao ponto de fuga). */
static void DrawStage(void)
{
    DrawRectangleGradientV(0, 0, (int)SW, (int)HORIZON_Y, TITLE_SKY_TOP, TITLE_SKY_BOTTOM);
    DrawRectangle(0, (int)HORIZON_Y, (int)SW, (int)(SH - HORIZON_Y), TITLE_SKY_TOP);

    /* Brilho do horizonte, mais forte no beat. */
    const unsigned char glow = (unsigned char)(70.0f + 90.0f * beatPulse);
    DrawRectangleGradientV(0, (int)HORIZON_Y - 90, (int)SW, 90, (Color) {255, 64, 150, 0}, (Color) {255, 64, 150, glow});
    DrawRectangleGradientV(0, (int)HORIZON_Y, (int)SW, 60, (Color) {255, 64, 150, glow}, (Color) {255, 64, 150, 0});

    const Color line = {TITLE_PINK.r, TITLE_PINK.g, TITLE_PINK.b, 110};
    const float floorH = SH - HORIZON_Y;

    for (int i = 0; i <= GRID_V_LINES; i++)
    {
        const float t = (float)i / (float)GRID_V_LINES;     /* 0..1 */
        const float bottomX = -900.0f + t * (SW + 1800.0f);
        DrawLineEx((Vector2) {LOGO_CX, HORIZON_Y}, (Vector2) {bottomX, SH}, 1.5f, line);
    }

    for (int i = 0; i < GRID_H_LINES; i++)
    {
        /* z de 1 (horizonte) a 0 (camera): y = horizonte + h * (1 - z)^2 da a perspectiva. */
        const float z = 1.0f - ((float)i + gridScroll) / (float)GRID_H_LINES;
        const float y = HORIZON_Y + floorH * (1.0f - z) * (1.0f - z);
        const unsigned char a = (unsigned char)(30.0f + 120.0f * (1.0f - z));
        DrawLineEx((Vector2) {0.0f, y}, (Vector2) {SW, y}, 1.5f, (Color) {TITLE_PINK.r, TITLE_PINK.g, TITLE_PINK.b, a});
    }

    DrawLineEx((Vector2) {0.0f, HORIZON_Y}, (Vector2) {SW, HORIZON_Y}, 2.0f, (Color) {255, 150, 210, 200});
}

/* Aneis que saem do logo a cada beat. */
static void DrawRings(void)
{
    for (int i = 0; i < RING_COUNT; i++)
    {
        const float t = ringAge[i] / RING_LIFE;
        if (t >= 1.0f)
            continue;
        const float r = 170.0f + 260.0f * (1.0f - (1.0f - t) * (1.0f - t));
        const float w = 6.0f * (1.0f - t) + 1.0f;
        const unsigned char a = (unsigned char)(150.0f * (1.0f - t));
        DrawRing((Vector2) {LOGO_CX, LOGO_CY}, r - w, r, 0.0f, 360.0f, 72, (Color) {TITLE_CYAN.r, TITLE_CYAN.g, TITLE_CYAN.b, a});
    }
}

/* Barras do visualizer, espelhadas: o centro e o som de agora. */
static void DrawVisualizer(void)
{
    const float barW = SW / (float)BAR_COUNT;
    const int half = BAR_COUNT / 2;

    for (int i = 0; i < BAR_COUNT; i++)
    {
        const int age = i < half ? half - 1 - i : i - half;
        const float h = 4.0f + BAR_MAX_H * history[age];
        const float t = (float)age / (float)(half - 1);
        const Color top = ColorLerp(TITLE_CYAN, TITLE_PINK, t);
        const Color bottom = {top.r, top.g, top.b, 0};
        DrawRectangleGradientV((int)(i * barW + 3.0f), (int)(SH - h), (int)(barW - 6.0f), (int)h, top, bottom);
    }
}

static void DrawLogo(void)
{
    float scale = LOGO_SCALE * logoScale;
    if (pressedEnter)
        scale *= 1.0f + 0.25f * fminf(enterElapsed / TITLE_WIPE_START, 1.0f);

    const float w = (float)logo.width * scale;
    const float h = (float)logo.height * scale;

    /* Halo atras do logo. */
    DrawCircleGradient((int)LOGO_CX, (int)LOGO_CY, 230.0f + 30.0f * beatPulse,
                       (Color) {255, 64, 150, (unsigned char)(60.0f + 60.0f * beatPulse)}, (Color) {255, 64, 150, 0});

    DrawTexturePro(logo, (Rectangle) {0.0f, 0.0f, (float)logo.width, (float)logo.height},
                   (Rectangle) {LOGO_CX - w * 0.5f, LOGO_CY - h * 0.5f, w, h}, (Vector2) {0.0f, 0.0f}, 0.0f, WHITE);
}

/* Tecla ENTER desenhada como keycap + "PRESS TO START". Pisca no beat; rapido depois do ENTER. */
static void DrawPrompt(void)
{
    static TextMeasure keyMeasure, textMeasure;
    const float keySize = 24.0f, textSize = 30.0f;
    const Vector2 ks = TextMeasure_Get(&keyMeasure, mainFont, "ENTER", keySize, 2.0f);
    const Vector2 ts = TextMeasure_Get(&textMeasure, mainFont, "PRESS TO START", textSize, 6.0f);

    float alpha;
    if (pressedEnter)
        alpha = fmodf(enterElapsed * 12.0f, 2.0f) < 1.0f ? 1.0f : 0.2f;
    else
        alpha = 0.55f + 0.45f * beatPulse;

    const float capW = ks.x + 28.0f, capH = ks.y + 16.0f, gap = 22.0f;
    const float total = capW + gap + ts.x;
    const float x = (SW - total) * 0.5f;
    const float cy = 585.0f;
    const Rectangle cap = {x, cy - capH * 0.5f, capW, capH};

    DrawRectangleRounded((Rectangle) {cap.x, cap.y + 4.0f, cap.width, cap.height}, 0.3f, 6, Fade(BLACK, 0.6f * alpha));
    DrawRectangleRounded(cap, 0.3f, 6, Fade((Color) {30, 24, 44, 255}, alpha));
    DrawRectangleRoundedLinesEx(cap, 0.3f, 6, 2.0f, Fade(TITLE_CYAN, alpha));
    DrawTextEx(mainFont, "ENTER", (Vector2) {cap.x + 14.0f, cy - ks.y * 0.5f}, keySize, 2.0f, Fade(WHITE, alpha));

    const Vector2 tp = {x + capW + gap, cy - ts.y * 0.5f};
    DrawTextEx(mainFont, "PRESS TO START", (Vector2) {tp.x + 3.0f, tp.y + 3.0f}, textSize, 6.0f, Fade(BLACK, 0.7f * alpha));
    DrawTextEx(mainFont, "PRESS TO START", tp, textSize, 6.0f, Fade(WHITE, alpha));
}

static void DrawVersion(void)
{
    static TextMeasure m;
    const Vector2 s = TextMeasure_Get(&m, mainFont, ENGINE_VERSION_TEXT, 20.0f, 2.0f);
    DrawTextEx(mainFont, ENGINE_VERSION_TEXT, (Vector2) {SW - s.x - 20.0f, 16.0f}, 20.0f, 2.0f, (Color) {255, 255, 255, 120});
}

/* Cortina preta subindo de baixo para cima, com borda suave. */
static void DrawWipe(void)
{
    const float top = SH - TITLE_WIPE_SPEED * (enterElapsed - TITLE_WIPE_START);
    if (top >= SH)
        return;
    if (top <= 0.0f)
    {
        DrawRectangle(0, 0, (int)SW, (int)SH, BLACK);
        return;
    }
    DrawRectangleGradientV(0, (int)top, (int)SW, (int)TITLE_WIPE_EDGE, (Color) {0, 0, 0, 0}, BLACK);
    const int fillY = (int)top + (int)TITLE_WIPE_EDGE;
    if (fillY < (int)SH)
        DrawRectangle(0, fillY, (int)SW, (int)SH - fillY, BLACK);
}

static void EnterToPlay_Draw([[maybe_unused]] RayScene *scene)
{
    ClearBackground(BLACK);

    DrawStage();
    DrawVisualizer();
    DrawRings();
    DrawLogo();
    DrawPrompt();
    DrawVersion();

    if (pressedEnter)
    {
        if (enterElapsed < TITLE_FLASH_TIME)
        {
            const float f = 1.0f - enterElapsed / TITLE_FLASH_TIME;
            DrawRectangle(0, 0, (int)SW, (int)SH, Fade(WHITE, 0.6f * f * f));
        }
        DrawWipe();
    }
}

static void EnterToPlay_Destroy([[maybe_unused]] RayScene *scene)
{
    MenuAudioLevel_End();
    UnloadTexture(logo);
    UnloadSound(sfxConfirm);
}

static RayScene titleScene;
Scene_MakeSceneCode(
    titleScene,
    EnterToPlay_SetScene,
    EnterToPlay_Create,
    EnterToPlay_Update,
    EnterToPlay_Draw,
    EnterToPlay_Destroy
);
