/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * MenuState.c - menu principal em cartoes: Story Mode, Freeplay, Options e Modding.
 * Cartoes arredondados em pastel sobre o fundo escuro. O cartao escolhido cresce com mola,
 * inclina e mostra um subtitulo. O pulso vem do audio mixado (sem BPM: funciona com qualquer faixa).
 * Assets: Kenney (CC0) em images/menu/main e sounds/menu; fonte Fredoka (OFL).
 */
#include "scenes/api/FontLoader.h"
#include "scenes/menu/MenuState.h"
#include "scenes/menu/freeplay/Freeplay.h"
#include "scenes/menu/storymode/StoryMode.h"
#include "scenes/menu/options/OptionsMenu.h"
#include "scenes/modding/ModdingMenu.h"
#include "core/AudioPath.h"
#include <math.h>
#include <stdatomic.h>
#include "Game.h"
#include "raymath.h"
#include "rlgl.h"

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

#define ITEM_COUNT 4
#define MODDING_INDEX 3

#define CARD_W 440.0f
#define CARD_H 104.0f
#define CARD_X 770.0f            // borda esquerda do cartao em repouso
#define CARD_FIRST_Y 190.0f      // centro do primeiro cartao
#define CARD_SPACING 132.0f
#define CARD_ROUND 0.5f
#define CARD_SEGMENTS 16
#define CARD_BORDER 6.0f
#define CARD_SHIFT 46.0f         // quanto o selecionado anda para a esquerda
#define CARD_GROW 0.08f
#define CARD_TILT -2.5f          // graus

#define SPRING_K 320.0f
#define SPRING_DAMP 16.0f

#define LABEL_SIZE 50.0f
#define SUB_SIZE 22.0f
#define FONT_BASE 72

#define CONFIRM_TIME 0.7f
#define FLASH_PERIOD 0.08f

#define PARTICLE_COUNT 48

#define VERSION_FONT_SIZE 18
#define VERSION_SHADOW 1.5f

typedef struct {
    const char* label;
    const char* sub;
    const char* icon;
    Color color;
} MenuItemDef;

static const MenuItemDef items[ITEM_COUNT] = {
    {"STORY MODE", "Follow the story, week by week", "assets/images/menu/main/story.png",    {255, 143, 190, 255}},
    {"FREEPLAY",   "Play any song you want",         "assets/images/menu/main/freeplay.png", {255, 214, 102, 255}},
    {"OPTIONS",    "Tune the game your way",         "assets/images/menu/main/options.png",  {130, 200, 255, 255}},
    {"MODDING",    "Create and edit mods",           "assets/images/menu/main/modding.png",  {130, 230, 170, 255}},
};

typedef struct {
    float sel, vel; // mola 0..1 (selecionado)
} CardAnim;

typedef struct {
    float x, y, speed, size, phase;
} Particle;

static Texture2D bgTex;
static Texture2D icons[ITEM_COUNT];
static Font cardFont;
static Sound sfxScroll, sfxConfirm;
static CardAnim cards[ITEM_COUNT];
static Particle particles[PARTICLE_COUNT];
static int selectedItem; // mantido ao voltar pro menu, de proposito
static Camera2D cam;
static float timeAcc;
static float confirmTimer; // >0 = confirmando
static float bgShift;

// Pulso: pico do audio mixado (thread de audio) -> envelope -> "batida".
static _Atomic float audioPeak;
static float envelope, envAvg, bump, bumpCooldown;

static const char* const versionText = ENGINE_VERSION_TEXT;
static const Color VERSION_FILL = {255, 255, 255, 180};
static const Color TEXT_DARK = {45, 25, 55, 255};
static const Color CARD_DIM = {70, 58, 82, 255};
static const Color SHADOW = {15, 8, 25, 150};

/* Thread de audio: buffer f32 estereo do mix final. Guarda o maior pico ate o jogo ler. */
static void PeakProcessor(void* buffer, unsigned int frames) {
    const float* s = buffer;
    float peak = 0.0f;
    for (unsigned int i = 0; i < frames * 2; i++) {
        const float a = fabsf(s[i]);
        if (a > peak) peak = a;
    }
    if (peak > atomic_load_explicit(&audioPeak, memory_order_relaxed))
        atomic_store_explicit(&audioPeak, peak, memory_order_relaxed);
}

static void Pulse_Update(float dt) {
    const float level = atomic_exchange_explicit(&audioPeak, 0.0f, memory_order_relaxed);
    envelope = fmaxf(level, envelope * expf(-dt * 12.0f));
    envAvg = Lerp(envAvg, envelope, fminf(1.0f, dt * 1.5f));

    bumpCooldown -= dt;
    if (bumpCooldown <= 0.0f && envelope > envAvg * 1.3f + 0.03f) {
        bump = 1.0f;
        bumpCooldown = 0.22f;
    }
    bump *= expf(-dt * 7.0f);
}

static void Particles_Init(void) {
    for (int i = 0; i < PARTICLE_COUNT; i++) {
        particles[i] = (Particle) {
            .x = (float)GetRandomValue(0, (int)SCREEN_W),
            .y = (float)GetRandomValue(0, (int)SCREEN_H),
            .speed = (float)GetRandomValue(12, 45),
            .size = (float)GetRandomValue(15, 45) / 10.0f,
            .phase = (float)GetRandomValue(0, 628) / 100.0f
        };
    }
}

static void Particles_Update(float dt) {
    for (int i = 0; i < PARTICLE_COUNT; i++) {
        Particle* p = particles + i;
        p->y -= p->speed * dt;
        p->x += sinf(timeAcc * 0.8f + p->phase) * 10.0f * dt;
        if (p->y < -10.0f) {
            p->y = SCREEN_H + 10.0f;
            p->x = (float)GetRandomValue(0, (int)SCREEN_W);
        }
    }
}

static void Particles_Draw(void) {
    for (int i = 0; i < PARTICLE_COUNT; i++) {
        const Particle* p = particles + i;
        const float twinkle = 0.5f + 0.5f * sinf(timeAcc * 2.5f + p->phase);
        const unsigned char a = (unsigned char)(50 + 120 * twinkle);
        const float r = p->size * (1.0f + bump * 0.8f);
        // um em cada quatro e um brilho em losango; o resto, pontinhos de giz
        if (i % 4 == 0)
            DrawPoly((Vector2) {p->x, p->y}, 4, r * 1.8f, timeAcc * 40.0f + p->phase * 57.0f,
                     (Color) {255, 235, 250, a});
        else
            DrawCircleV((Vector2) {p->x, p->y}, r * 0.6f, (Color) {255, 255, 255, a});
    }
}

static float Card_CenterY(int i) {
    return CARD_FIRST_Y + i * CARD_SPACING;
}

/* Deslocamento horizontal na saida (confirmar): os nao escolhidos escorregam para a direita. */
static float Card_ExitOffset(int i) {
    if (confirmTimer <= 0.0f || i == selectedItem) return 0.0f;
    const float t = 1.0f - confirmTimer / CONFIRM_TIME;
    return t * t * 700.0f;
}

static Rectangle Card_Rect(int i) {
    const float x = CARD_X - cards[i].sel * CARD_SHIFT + Card_ExitOffset(i);
    return (Rectangle) {x, Card_CenterY(i) - CARD_H / 2, CARD_W, CARD_H};
}

static void Card_Draw(int i) {
    const CardAnim* c = cards + i;
    const MenuItemDef* def = items + i;
    const float sel = Clamp(c->sel, -0.2f, 1.3f);
    const float selC = Clamp(sel, 0.0f, 1.0f);
    const Rectangle r = Card_Rect(i);
    const float scale = 1.0f + CARD_GROW * sel + 0.03f * bump * selC;

    rlPushMatrix();
    rlTranslatef(r.x + r.width / 2, r.y + r.height / 2, 0.0f);
    rlRotatef(CARD_TILT * sel, 0.0f, 0.0f, 1.0f);
    rlScalef(scale, scale, 1.0f);

    const Rectangle local = {-CARD_W / 2, -CARD_H / 2, CARD_W, CARD_H};

    if (selC > 0.01f) {
        const float g = 10.0f + 8.0f * bump;
        const Rectangle glow = {local.x - g, local.y - g, local.width + g * 2, local.height + g * 2};
        DrawRectangleRounded(glow, CARD_ROUND, CARD_SEGMENTS, Fade(def->color, 0.30f * selC));
    }

    DrawRectangleRounded((Rectangle) {local.x + 9, local.y + 10, local.width, local.height},
                         CARD_ROUND, CARD_SEGMENTS, SHADOW);

    Color fill = ColorLerp(CARD_DIM, def->color, 0.5f + 0.5f * selC);
    const char flashing = confirmTimer > 0.0f && i == selectedItem &&
                          ((int)(confirmTimer / FLASH_PERIOD) & 1);
    if (flashing) fill = WHITE;

    DrawRectangleRounded(local, CARD_ROUND, CARD_SEGMENTS, fill);
    DrawRectangleRoundedLinesEx(local, CARD_ROUND, CARD_SEGMENTS, CARD_BORDER,
                                ColorLerp((Color) {200, 190, 210, 255}, WHITE, selC));

    // Icone num disco mais escuro, com uma balancadinha na batida.
    const Vector2 iconC = {local.x + 62.0f, 0.0f};
    DrawCircleV(iconC, 38.0f, ColorBrightness(fill, -0.25f));
    const float iconSize = 58.0f * (1.0f + 0.12f * bump * selC);
    const float wiggle = sinf(timeAcc * 9.0f) * 6.0f * selC + bump * 10.0f * selC;
    DrawTexturePro(icons[i], (Rectangle) {0, 0, (float)icons[i].width, (float)icons[i].height},
                   (Rectangle) {iconC.x, iconC.y, iconSize, iconSize},
                   (Vector2) {iconSize / 2, iconSize / 2}, wiggle, WHITE);

    // Rotulo sobe um pouco para caber o subtitulo quando selecionado.
    const float textX = local.x + 118.0f;
    const Color textCol = ColorLerp((Color) {30, 20, 40, 255}, TEXT_DARK, selC);
    DrawTextEx(cardFont, def->label, (Vector2) {textX, -LABEL_SIZE / 2 - 13.0f * selC}, LABEL_SIZE, 1.0f, textCol);
    if (selC > 0.01f)
        DrawTextEx(cardFont, def->sub, (Vector2) {textX + 2.0f, 12.0f}, SUB_SIZE, 0.5f, Fade(TEXT_DARK, 0.8f * selC));

    rlPopMatrix();
}

static void MenuState_Create([[maybe_unused]] RayScene* scene) {
    cam.target = (Vector2) {SCREEN_W / 2, SCREEN_H / 2};
    cam.zoom = 1;

    bgTex = Render_LoadTexture("assets/images/menu/main/bg.png");
    for (int i = 0; i < ITEM_COUNT; i++) {
        icons[i] = Render_LoadTexture(items[i].icon);
        cards[i] = (CardAnim) {.sel = i == selectedItem ? 1.0f : 0.0f};
    }

    cardFont = LoadFontEx("assets/fonts/fredoka.ttf", FONT_BASE, NULL, 0);
    GenTextureMipmaps(&cardFont.texture);
    SetTextureFilter(cardFont.texture, TEXTURE_FILTER_TRILINEAR);

    sfxScroll = AudioPath_LoadSound("assets/sounds/menu/scroll.ogg");
    sfxConfirm = AudioPath_LoadSound("assets/sounds/menu/confirm.ogg");

    Particles_Init();
    timeAcc = 0.0f;
    confirmTimer = 0.0f;
    bgShift = -selectedItem * 10.0f;
    envelope = envAvg = bump = bumpCooldown = 0.0f;
    atomic_store(&audioPeak, 0.0f);
    AttachAudioMixedProcessor(PeakProcessor);
}

/* Abre a cena do item escolhido. */
static void OpenSelected(void) {
    switch (selectedItem) {
        case 0: StoryMode_SetScene(); break;
        case 1: Freeplay_SetScene(); break;
        case 2: OptionsMenu_SetScene(); break;
        case MODDING_INDEX:
            RayGame_ToggleMusic(0);
            ModdingMenu_SetScene();
            break;
    }
}

/* Indice do cartao sob o mouse, ou -1. */
static int ItemAtMouse(void) {
    const Vector2 mouse = RayGame_MouseWorld();
    for (int i = 0; i < ITEM_COUNT; i++)
        if (CheckCollisionPointRec(mouse, Card_Rect(i))) return i;
    return -1;
}

static void Select(int item) {
    if (item == selectedItem) return;
    selectedItem = item;
    PlaySound(sfxScroll);
}

static void MenuState_Update([[maybe_unused]] RayScene* scene) {
    const float dt = RayGame_DeltaTime();
    timeAcc += dt;
    Pulse_Update(dt);
    Particles_Update(dt);

    // Mola de cada cartao (passo limitado para nao explodir em frames longos).
    const float step = fminf(dt, 1.0f / 30.0f);
    for (int i = 0; i < ITEM_COUNT; i++) {
        CardAnim* c = cards + i;
        const float target = i == selectedItem ? 1.0f : 0.0f;
        c->vel += (target - c->sel) * SPRING_K * step;
        c->vel *= expf(-SPRING_DAMP * step);
        c->sel += c->vel * step;
    }

    const float bgTarget = -selectedItem * 10.0f;
    bgShift = Lerp(bgShift, bgTarget, fminf(1.0f, dt * 6.0f));

    if (confirmTimer > 0.0f) {
        confirmTimer -= dt;
        if (confirmTimer <= 0.0f) OpenSelected();
        return;
    }

    int open = 0;

    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))
        Select((selectedItem + ITEM_COUNT - 1) % ITEM_COUNT);
    else if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
        Select((selectedItem + 1) % ITEM_COUNT);
    else if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))
        open = 1;

    const float wheel = GetMouseWheelMove();
    if (wheel > 0.0f) Select((selectedItem + ITEM_COUNT - 1) % ITEM_COUNT);
    else if (wheel < 0.0f) Select((selectedItem + 1) % ITEM_COUNT);

    // Mouse: passar por cima seleciona (so quando ele se mexe); clique abre.
    const Vector2 md = GetMouseDelta();
    if (md.x != 0.0f || md.y != 0.0f) {
        const int hit = ItemAtMouse();
        if (hit >= 0) Select(hit);
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        const int hit = ItemAtMouse();
        if (hit >= 0) {
            Select(hit);
            open = 1;
        }
    }

    if (open) {
        PlaySound(sfxConfirm);
        confirmTimer = CONFIRM_TIME;
    }
}

/* Texto com sombra deslocada. */
static void DrawShadowedText(Font font, const char* text, Vector2 pos, float fontSize, float spacing,
                             float shadow, Color fill, Color outline) {
    DrawTextEx(font, text, (Vector2) {pos.x + shadow, pos.y + shadow}, fontSize, spacing, outline);
    DrawTextEx(font, text, pos, fontSize, spacing, fill);
}

/* Fundo cobrindo a tela, preso embaixo (a figura fica no canto inferior esquerdo); zoom leve na batida. */
static void Background_Draw(void) {
    const float cover = fmaxf(SCREEN_W / bgTex.width, SCREEN_H / bgTex.height);
    const float z = cover * (1.04f + 0.012f * bump);
    const float w = bgTex.width * z, h = bgTex.height * z;
    const Rectangle dest = {(SCREEN_W - w) / 2, SCREEN_H - h + 24.0f + bgShift, w, h};
    DrawTexturePro(bgTex, (Rectangle) {0, 0, (float)bgTex.width, (float)bgTex.height}, dest,
                   (Vector2) {0}, 0.0f, WHITE);

    // Escurece a direita para os cartoes saltarem.
    DrawRectangleGradientH((int)(SCREEN_W / 2), 0, (int)(SCREEN_W / 2), (int)SCREEN_H,
                           (Color) {0, 0, 0, 0}, (Color) {10, 0, 20, 150});
}

/* Chip de tecla: "[ENTER] Confirm". Retorna a largura usada. */
static float KeyChip_Draw(float x, float y, const char* key, const char* label) {
    const float size = 20.0f;
    const Vector2 ks = MeasureTextEx(cardFont, key, size, 0.5f);
    const Rectangle chip = {x, y, ks.x + 20.0f, 30.0f};
    DrawRectangleRounded(chip, 0.6f, 8, (Color) {255, 255, 255, 230});
    DrawTextEx(cardFont, key, (Vector2) {x + 10.0f, y + 15.0f - ks.y / 2}, size, 0.5f, TEXT_DARK);

    const Vector2 ls = MeasureTextEx(cardFont, label, size, 0.5f);
    DrawTextEx(cardFont, label, (Vector2) {chip.x + chip.width + 8.0f, y + 15.0f - ls.y / 2}, size, 0.5f,
               (Color) {255, 255, 255, 210});
    return chip.width + 8.0f + ls.x + 22.0f;
}

static void MenuState_Draw([[maybe_unused]] RayScene* scene) {
    Render_SetCamera(&cam);

    ClearBackground(BLACK);
    Background_Draw();
    Particles_Draw();

    for (int i = 0; i < ITEM_COUNT; i++)
        if (i != selectedItem) Card_Draw(i);
    Card_Draw(selectedItem); // selecionado por cima

    float x = 820.0f;
    x += KeyChip_Draw(x, 676.0f, "UP/DOWN", "Select");
    KeyChip_Draw(x, 676.0f, "ENTER", "Confirm");

    DrawShadowedText(mainFont, versionText, (Vector2) {12.0f, 694.0f}, VERSION_FONT_SIZE, 1, VERSION_SHADOW,
                     VERSION_FILL, BLACK);

    // Fade para preto no fim do confirmar.
    if (confirmTimer > 0.0f && confirmTimer < 0.25f)
        DrawRectangle(0, 0, (int)SCREEN_W, (int)SCREEN_H, Fade(BLACK, 1.0f - confirmTimer / 0.25f));

    Render_StopCamera();
}

static void MenuState_Destroy([[maybe_unused]] RayScene* scene) {
    DetachAudioMixedProcessor(PeakProcessor);
    UnloadTexture(bgTex);
    for (int i = 0; i < ITEM_COUNT; i++) UnloadTexture(icons[i]);
    UnloadFont(cardFont);
    UnloadSound(sfxScroll);
    UnloadSound(sfxConfirm);
}

static RayScene menuState;
Scene_MakeSceneCode(
    menuState,
    MenuState_SetScene,
    MenuState_Create,
    MenuState_Update,
    MenuState_Draw,
    MenuState_Destroy
)
