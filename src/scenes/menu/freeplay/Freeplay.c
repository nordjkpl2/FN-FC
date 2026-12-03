/*
 * Freeplay.c - seletor de musicas: destaque (capa, titulo, infos, PLAY) a esquerda e lista de
 * cartoes inclinados em arco a direita, entre uma barra de cima (titulo + busca) e uma de baixo (teclas).
 * Tema dos menus (MenuTheme.h).
 * Icones: a busca e a decodificacao sao pedidas com antecedencia (vizinhos da selecao),
 * entao trocar de musica nao trava a thread principal.
 */

#include "scenes/api/FontLoader.h"
#include "scenes/gameplay/PlayState.h"
#include "scenes/LoadingState.h"
#include "scenes/menu/MenuBackground.h"
#include "scenes/menu/MenuState.h"
#include "scenes/menu/MenuTheme.h"
#include "scenes/menu/freeplay/Freeplay.h"
#include "data/song/SongList.h"
#include "scenes/menu/freeplay/FreeplayIcon.h"
#include "scenes/menu/freeplay/FreeplayStars.h"
#include "ui/SearchBox.h"
#include "rendering/TextMeasure.h"
#include "rlgl.h"
#include <stdlib.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Game.h"

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

/* Barras */
#define TOP_H 64.0f
#define BOTTOM_Y 676.0f

/* Lista (direita): cartoes inclinados em arco, sangrando pela borda direita */
#define LIST_X 640.0f           /* x do cartao selecionado */
#define ROW_CENTER_Y 372.0f     /* y do centro do cartao selecionado */
#define ROW_STEP 62.0f
#define ROW_VISIBLE 7.0f        /* linhas desenhadas para cada lado */
#define ROW_H 46.0f
#define ROW_SLANT 0.35f         /* inclinacao: dx por pixel de altura */
#define LIST_TOP (TOP_H + 8.0f) /* acima disso o cartao some */
#define LIST_BOTTOM (BOTTOM_Y - 8.0f)
#define LIST_FADE 56.0f
#define LIST_SCROLL_SPEED 10.0f
#define SELECT_EASE 12.0f       /* velocidade do pulso ao trocar de musica */
#define WARM_RADIUS 4           /* quantas musicas de cada lado ja ficam com icone pronto */
#define PAGE_STEP 10            /* musicas por PgUp/PgDn */
#define STARS_EASE 7.0f         /* velocidade com que as estrelas enchem */
#define STAR_SIZE 18.0f

/* Destaque (esquerda) */
#define HERO_X 64.0f
#define HERO_W 496.0f
#define COVER_Y 100.0f
#define COVER_SIZE 240.0f
#define SIDE_X (HERO_X + COVER_SIZE + 24.0f)    /* coluna ao lado da capa */
#define SIDE_W (HERO_X + HERO_W - SIDE_X)
#define TITLE_Y 360.0f
#define TILE_Y 440.0f
#define TILE_W ((HERO_W - 16.0f) * 0.5f)
#define TILE_H 76.0f
static const Rectangle PLAY_BTN = {HERO_X, 540.0f, 300.0f, 56.0f};

#define ACCENT THEME_ACCENT
#define CYAN THEME_ACCENT2
#define TEXT_DIM THEME_MUTED
#define CARD_BG THEME_PANEL
#define CARD_EDGE THEME_EDGE
#define SHADOW THEME_SHADOW
static const Color TEXT_IDLE = {196, 190, 226, 255};
static const Color ROW_BG = {14, 11, 30, 220};
static const Color ICON_EMPTY_BG = {16, 13, 32, 255};

static SongEntry* songs;
static int songCount;
/* Lista filtrada: shown[linha] = indice em songs. selectedSong e uma linha de shown. */
static int* shown;
static int shownCount;
static int selectedSong;
static SearchBox search;
static float listOffset;
static float selectPulse = 1.0f;   /* 0 logo apos trocar a musica, sobe ate 1 */
static float backFade = 1.0f;      /* 0 logo apos trocar, sobe ate 1 (fundo com o icone) */
static float starsShown;           /* estrelas desenhadas: sobem ate a nota da musica */
static char notesText[32];
static char levelText[16];
static int notesTextFor = -3;      /* contagem que gerou notesText/levelText */

static RayGraphicObject bg;
static Camera2D cam;

/* Layout do titulo: mede so quando a selecao muda. */
static float titleSize;
static char indexText[16];
static char totalText[20];

/* ------------------------------------------------------------------ */
/* Selecao                                                             */
/* ------------------------------------------------------------------ */

static const SongEntry* CurrentSong(void) {
    return songs + shown[selectedSong];
}

/* Pede icones dos vizinhos em background: quando o jogador descer, o icone ja estara pronto. */
static void WarmAround(void) {
    for (int d = 1; d <= WARM_RADIUS; ++d) {
        if (selectedSong + d < shownCount) FreeplayIcon_Warm(songs + shown[selectedSong + d]);
        if (selectedSong - d >= 0) FreeplayIcon_Warm(songs + shown[selectedSong - d]);
    }
}

static void SelectSong(void) {
    FreeplayIcon_Load(CurrentSong());

    // Titulo cabe na coluna: diminui a fonte se for longo (so ao trocar de musica).
    titleSize = 48.0f;
    static TextMeasure titleMeasure;
    const float w = TextMeasure_Get(&titleMeasure, mainFont, CurrentSong()->name, titleSize, 2.0f).x;
    if (w > HERO_W) titleSize = fmaxf(20.0f, titleSize * HERO_W / w);

    snprintf(indexText, sizeof(indexText), "%02d", selectedSong + 1);
    snprintf(totalText, sizeof(totalText), "/ %02d", shownCount);

    selectPulse = 0.0f;
    backFade = 0.0f;
    starsShown = 0.0f;
    FreeplayStars_Request(CurrentSong());
    WarmAround();
}

/* Refaz a lista filtrada; mantem a musica atual se ainda aparecer. So roda ao aplicar a busca. */
static void ApplyFilter(void) {
    const int keep = shownCount > 0 ? shown[selectedSong] : -1;
    int row = 0;

    shownCount = 0;
    for (int i = 0; i < songCount; ++i) {
        if (!SearchBox_Match(&search, songs[i].name)) continue;
        if (i == keep) row = shownCount;
        shown[shownCount++] = i;
    }

    selectedSong = row;
    listOffset = (float)row;

    if (shownCount > 0) SelectSong();
    else FreeplayIcon_Load(NULL);
}

static void PlaySelected(void) {
    const char* dir = CurrentSong()->dir;

    // O destino vale tanto para o PlayState direto quanto via LoadingState.
    PlayState_SetSongDir(dir);
    RayGame_ToggleMusic(0);

    if (SongList_IsHeavy(dir)) {
        LoadingState_SetSongDir(dir);
        LoadingState_SetScene();
    } else {
        PlayState_SetScene();
    }
}

/* ------------------------------------------------------------------ */
/* Cena                                                                */
/* ------------------------------------------------------------------ */

static void Freeplay_Create(RayScene* scene) {
    FreeplayIcon_Unload();
    FreeplayStars_Unload();
    SongList_Free(songs);
    songs = NULL;
    free(shown);
    shown = NULL;
    shownCount = 0;
    SearchBox_Init(&search, (Rectangle) {812.0f, 12.0f, 428.0f, 40.0f});
    scene->staticWhenIdle = true;   /* parada e assentada: o loop pode pular o draw */

    Render_DefaultRGT(&bg);
    bg.objType = RGT_IMAGE;
    bg.image = MenuBackground_Get();

    cam = (Camera2D) {
        .target = {SCREEN_W / 2, SCREEN_H / 2},
        .zoom = 1.0f
    };

    songCount = SongList_Scan(&songs);
    if (songCount < 0) songCount = 0;

    selectedSong = 0;
    listOffset = 0.0f;

    if (songCount > 0) {
        shown = malloc((size_t)songCount * sizeof(int));
        if (shown == NULL) {
            SongList_Free(songs);
            songs = NULL;
            songCount = 0;
            return;
        }
        for (int i = 0; i < songCount; ++i) shown[i] = i;
        shownCount = songCount;
        FreeplayIcon_Init(songs, songCount);
        FreeplayStars_Init(songs, songCount);
        SelectSong();
    }
}

static void Freeplay_Update(RayScene* scene) {
    const float dt = fmaxf(RayGame_DeltaTime(), 0.0f);

    if (songCount <= 0) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) MenuState_SetScene();
        return;
    }

    // Icone que ainda esta sendo resolvido/decodificado em fundo: redesenha ate chegar.
    if (FreeplayIcon_Tick()) RayScene_RequestRedraw(scene);

    // Letras, Backspace, Esc e Enter pertencem ao campo enquanto ele estava focado.
    const bool typing = SearchBox_Focused(&search);
    if (SearchBox_Update(&search)) ApplyFilter();

    if (!typing && (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE))) {
        MenuState_SetScene();
        return;
    }

    if (shownCount > 0) {
        const int previous = selectedSong;
        const bool down = IsKeyPressed(KEY_DOWN) || (!typing && IsKeyPressed(KEY_S));
        const bool up = IsKeyPressed(KEY_UP) || (!typing && IsKeyPressed(KEY_W));

        if (down) {
            if (++selectedSong >= shownCount) selectedSong = 0;
        } else if (up) {
            if (--selectedSong < 0) selectedSong = shownCount - 1;
        }

        // PgUp/PgDn pulam uma pagina de musicas (sem dar a volta). Home/End vao pras pontas.
        if (!typing) {
            if (IsKeyPressed(KEY_PAGE_DOWN)) selectedSong += PAGE_STEP;
            if (IsKeyPressed(KEY_PAGE_UP)) selectedSong -= PAGE_STEP;
            if (IsKeyPressed(KEY_HOME)) selectedSong = 0;
            if (IsKeyPressed(KEY_END)) selectedSong = shownCount - 1;
            if (selectedSong >= shownCount) selectedSong = shownCount - 1;
            if (selectedSong < 0) selectedSong = 0;
        }

        // Roda do mouse: so faz algo quando rolada. Shift = 5 itens. Sem dar a volta.
        const float wheel = GetMouseWheelMove();
        if (wheel != 0.0f) {
            const int step = (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? 5 : 1;
            selectedSong += wheel > 0.0f ? -step : step;
            if (selectedSong < 0) selectedSong = 0;
            if (selectedSong >= shownCount) selectedSong = shownCount - 1;
        }

        // Mouse: clicar num cartao seleciona; no selecionado (ou no botao PLAY) toca.
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            const Vector2 m = RayGame_MouseWorld();
            if (CheckCollisionPointRec(m, PLAY_BTN)) {
                PlaySelected();
                return;
            }
            if (m.x > LIST_X - 24.0f && m.y > LIST_TOP && m.y < LIST_BOTTOM) {
                const int hit = (int)lroundf(listOffset + (m.y - ROW_CENTER_Y) / ROW_STEP);
                if (hit == selectedSong && previous == selectedSong) {
                    PlaySelected();
                    return;
                }
                if (hit >= 0 && hit < shownCount) selectedSong = hit;
            }
        }

        if (selectedSong != previous)
            SelectSong();

        if (!typing && (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))) {
            PlaySelected();
            return;
        }
    }

    // Rolagem e pulsos independentes de framerate.
    const float factor = 1.0f - expf(-LIST_SCROLL_SPEED * dt);
    listOffset += ((float)selectedSong - listOffset) * factor;

    const float ease = 1.0f - expf(-SELECT_EASE * dt);
    selectPulse += (1.0f - selectPulse) * ease;
    backFade += (1.0f - backFade) * ease;

    // Estrelas: enchem ate a nota quando a contagem chega; vizinhos so depois (fila de jobs curta).
    bool starsBusy = false;
    if (shownCount > 0) {
        const int notes = FreeplayStars_Notes(CurrentSong());
        starsBusy = notes == -2;
        if (!starsBusy) {
            const float target = FreeplayStars_Rating(notes);
            starsShown += (target + 0.25f - starsShown) * (1.0f - expf(-STARS_EASE * dt));
            if (starsShown >= target) starsShown = target;
            if (selectedSong + 1 < shownCount) FreeplayStars_Request(songs + shown[selectedSong + 1]);
            if (selectedSong > 0) FreeplayStars_Request(songs + shown[selectedSong - 1]);
            starsBusy = starsShown < target;
        }
    }

    // Encaixa nos alvos quando chega perto; so pede redesenho enquanto ainda anima (ou cursor da busca piscando).
    if (fabsf(listOffset - (float)selectedSong) < 0.001f) listOffset = (float)selectedSong;
    if (selectPulse > 0.999f) selectPulse = 1.0f;
    if (backFade > 0.999f) backFade = 1.0f;
    if (listOffset != (float)selectedSong || selectPulse < 1.0f || backFade < 1.0f || starsBusy ||
        SearchBox_Focused(&search))
        RayScene_RequestRedraw(scene);
}

/* ------------------------------------------------------------------ */
/* Desenho                                                             */
/* ------------------------------------------------------------------ */

/* Recorte quadrado no centro da textura, mantendo a proporcao. */
static Rectangle SquareCrop(Texture2D texture) {
    const float w = (float)texture.width;
    const float h = (float)texture.height;
    Rectangle source = {0.0f, 0.0f, w, h};

    if (w > h) {
        source.x = (w - h) * 0.5f;
        source.width = h;
    } else if (h > w) {
        source.y = (h - w) * 0.5f;
        source.height = w;
    }
    return source;
}

/* Multiplica o alfa (Fade do raylib substitui o alfa, nao multiplica). */
static Color Alpha(Color c, float a) {
    c.a = (unsigned char)((float)c.a * fminf(fmaxf(a, 0.0f), 1.0f));
    return c;
}

static float Clamp01(float v) {
    return fminf(fmaxf(v, 0.0f), 1.0f);
}

/* Paralelogramo "/" com gradiente horizontal, no lote de formas.
 * r.x = canto inferior esquerdo; r.width = largura de cada borda; o topo anda slant*altura pra direita.
 * (DrawRectangleGradientEx do raylib 5.5 troca os cantos da direita, por isso o quad manual.) */
static void DrawSlant(Rectangle r, float slant, Color left, Color right) {
    const Texture2D tex = GetShapesTexture();
    const Rectangle sr = GetShapesTextureRectangle();
    const float u0 = sr.x / (float)tex.width, v0 = sr.y / (float)tex.height;
    const float u1 = (sr.x + sr.width) / (float)tex.width, v1 = (sr.y + sr.height) / (float)tex.height;
    const float s = r.height * slant;

    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    rlColor4ub(left.r, left.g, left.b, left.a);
    rlTexCoord2f(u0, v0);
    rlVertex2f(r.x + s, r.y);
    rlTexCoord2f(u0, v1);
    rlVertex2f(r.x, r.y + r.height);
    rlColor4ub(right.r, right.g, right.b, right.a);
    rlTexCoord2f(u1, v1);
    rlVertex2f(r.x + r.width, r.y + r.height);
    rlTexCoord2f(u1, v0);
    rlVertex2f(r.x + r.width + s, r.y);
    rlEnd();
    rlSetTexture(0);
}

/* Fonte que cabe em maxW (mede com cache). */
static float FitSize(TextMeasure* m, const char* s, float size, float spacing, float maxW) {
    const float w = TextMeasure_Get(m, mainFont, s, size, spacing).x;
    return w > maxW ? fmaxf(12.0f, size * maxW / w) : size;
}

/* Fundo: menu espacial + capa gigante esmaecida, coluna esquerda escura e painel diagonal da lista. */
static void DrawBackdrop(void) {
    Render_DrawGraphicObject(&bg);
    DrawRectangle(0, 0, (int)SCREEN_W, (int)SCREEN_H, (Color){6, 5, 14, 80});

    if (FreeplayIcon_IsLoaded()) {
        const Texture2D texture = FreeplayIcon_Texture();
        DrawTexturePro(texture, SquareCrop(texture), (Rectangle){-120.0f, -40.0f, SCREEN_W + 240.0f, SCREEN_W + 240.0f},
                       (Vector2){0.0f, 0.0f}, 0.0f, Fade(WHITE, 0.14f * backFade));
    }

    DrawRectangleGradientH(0, 0, 720, (int)SCREEN_H, Alpha(THEME_VOID, 0.85f), Alpha(THEME_VOID, 0.0f));
    // Painel diagonal atras da lista, com filete de acento na borda.
    DrawSlant((Rectangle){560.0f, 0.0f, 800.0f, SCREEN_H}, 0.18f, Alpha(THEME_VOID, 0.55f), Alpha(THEME_VOID, 0.25f));
    DrawSlant((Rectangle){556.0f, 0.0f, 3.0f, SCREEN_H}, 0.18f, Alpha(ACCENT, 0.45f), Alpha(ACCENT, 0.45f));
}

/* Geometria de um cartao; false se ele esta fora da area da lista. Usada nas duas passadas. */
typedef struct {
    float x, y, h, sel, fade, size;   /* y = centro */
} FreeplayRow;

static bool FreeplayRow_Get(int i, FreeplayRow* row) {
    const float dist = (float)i - listOffset;
    const float ad = fabsf(dist);
    row->y = ROW_CENTER_Y + dist * ROW_STEP;
    // Some perto das barras em vez de passar por baixo delas.
    const float edge = Clamp01((row->y - LIST_TOP) / LIST_FADE) * Clamp01((LIST_BOTTOM - row->y) / LIST_FADE);
    if (edge <= 0.0f)
        return false;

    const float a = fminf(ad, 5.0f);
    row->sel = fmaxf(0.0f, 1.0f - ad);               /* 1 = selecionado, 0 = longe */
    row->x = LIST_X + a * 20.0f + a * a * 6.0f;      /* arco: os de longe recuam pra direita */
    row->h = ROW_H + 12.0f * row->sel;
    row->size = 26.0f + 8.0f * row->sel;
    row->fade = fmaxf(0.3f, 1.0f - ad * 0.15f) * edge;
    return true;
}

/* Passada de formas: cartao de vidro; o selecionado ganha gradiente, sombra e faixa ciano. */
static void DrawRowShapes(const FreeplayRow* row) {
    const float top = row->y - row->h * 0.5f;
    const Rectangle card = {row->x, top, SCREEN_W + 20.0f - row->x, row->h};
    const float f = row->fade, s = row->sel * row->fade;

    if (s > 0.01f)
        DrawSlant((Rectangle){card.x + 8.0f, top + 8.0f, card.width, card.height}, ROW_SLANT, Alpha(SHADOW, s),
                  Alpha(SHADOW, 0.0f));
    DrawSlant(card, ROW_SLANT, Alpha(ROW_BG, f), Alpha(ROW_BG, f * 0.5f));
    if (s > 0.01f) {
        DrawSlant(card, ROW_SLANT, Alpha(ACCENT, 0.9f * s), Alpha(THEME_VIOLET, 0.2f * s));
        DrawSlant((Rectangle){card.x - 16.0f, top, 7.0f, card.height}, ROW_SLANT, Alpha(CYAN, s), Alpha(CYAN, s));
        // Brilho no topo do cartao.
        DrawSlant((Rectangle){card.x + card.height * ROW_SLANT - 1.0f, top, card.width, 2.0f}, ROW_SLANT,
                  Alpha(THEME_HOT, 0.8f * s), Alpha(THEME_HOT, 0.0f));
    } else {
        // Marcador discreto na borda dos nao selecionados.
        DrawSlant((Rectangle){card.x, top, 3.0f, card.height}, ROW_SLANT, Alpha(THEME_EDGE, f), Alpha(THEME_EDGE, f));
    }
}

/* Passada de textos: numero da faixa e nome. */
static void DrawRowText(int i, const FreeplayRow* row) {
    const float base = row->x + row->h * 0.5f * ROW_SLANT;   /* x da borda inclinada no meio da altura */
    char num[12];
    snprintf(num, sizeof(num), "%02d", i + 1);
    const Color numColor = row->sel > 0.5f ? Alpha(WHITE, 0.75f * row->fade) : Alpha(TEXT_DIM, row->fade);
    DrawTextEx(mainFont, num, (Vector2){base + 16.0f, row->y - 9.0f}, 18.0f, 1.0f, numColor);

    const char* name = songs[shown[i]].name;
    const Vector2 pos = {base + 58.0f, row->y - row->size * 0.5f};
    Color main = {
        (unsigned char)(TEXT_IDLE.r + (255 - TEXT_IDLE.r) * row->sel),
        (unsigned char)(TEXT_IDLE.g + (255 - TEXT_IDLE.g) * row->sel),
        (unsigned char)(TEXT_IDLE.b + (255 - TEXT_IDLE.b) * row->sel),
        255
    };
    if (row->sel > 0.01f)
        DrawTextEx(mainFont, name, (Vector2){pos.x + 2.0f, pos.y + 3.0f}, row->size, 2.0f,
                   Alpha((Color){40, 0, 30, 255}, 0.6f * row->sel * row->fade));
    DrawTextEx(mainFont, name, pos, row->size, 2.0f, Alpha(main, row->fade));
}

static Rectangle CoverFrame(void) {
    const float pulse = 1.0f + 0.05f * (1.0f - selectPulse);   /* entra com leve zoom */
    const float side = COVER_SIZE * pulse;
    return (Rectangle){HERO_X + (COVER_SIZE - side) * 0.5f, COVER_Y + (COVER_SIZE - side) * 0.5f, side, side};
}

/* Capa: placa inclinada atras, fundo (ou disco sem imagem), imagem, borda. */
static void DrawCoverBack(Rectangle frame) {
    DrawSlant((Rectangle){frame.x + 10.0f, frame.y + 14.0f, frame.width, frame.height}, 0.1f, ACCENT,
              Alpha(THEME_VIOLET, 0.9f));
    DrawRectangleRec((Rectangle){frame.x + 4.0f, frame.y + 6.0f, frame.width, frame.height}, SHADOW);
    DrawRectangleRec(frame, ICON_EMPTY_BG);
    if (FreeplayIcon_IsLoaded() || FreeplayIcon_Busy())
        return;
    // Sem imagem: um disco (sulcos, rotulo magenta e furo).
    const Vector2 c = {frame.x + frame.width * 0.5f, frame.y + frame.height * 0.5f};
    const float r = frame.width * 0.36f;
    DrawCircleGradient((int)c.x, (int)c.y, r * 1.35f, Fade(THEME_VIOLET, 0.25f), Fade(THEME_VIOLET, 0.0f));
    DrawCircleV(c, r, (Color){8, 7, 16, 255});
    for (float g = r * 0.48f; g < r - 4.0f; g += 7.0f)
        DrawRing(c, g, g + 1.0f, 0.0f, 360.0f, 48, (Color){255, 255, 255, 16});
    DrawRing(c, r * 0.80f, r * 0.80f + 2.0f, 200.0f, 250.0f, 16, Fade(CYAN, 0.5f));
    DrawCircleV(c, r * 0.34f, ACCENT);
    DrawCircleV(c, r * 0.07f, ICON_EMPTY_BG);
}

static void DrawCoverImage(Rectangle frame) {
    if (FreeplayIcon_IsLoaded()) {
        const Texture2D texture = FreeplayIcon_Texture();
        DrawTexturePro(texture, SquareCrop(texture), frame, (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
    }
}

/* Bloco de info: painel com faixa colorida a esquerda (so formas). */
static void DrawTileBack(float x, Color stripe) {
    DrawRectangleRec((Rectangle){x, TILE_Y, TILE_W, TILE_H}, CARD_BG);
    DrawRectangleGradientH((int)x, (int)TILE_Y, (int)TILE_W, 1, Alpha(WHITE, 0.18f), Alpha(WHITE, 0.0f));
    DrawRectangle((int)x, (int)TILE_Y, 4, (int)TILE_H, stripe);
}

static void DrawTileText(float x, const char* label, const char* value, TextMeasure* m, Color color) {
    DrawTextEx(mainFont, label, (Vector2){x + 18.0f, TILE_Y + 12.0f}, 15.0f, 3.0f, TEXT_DIM);
    const float size = FitSize(m, value, 28.0f, 2.0f, TILE_W - 32.0f);
    DrawTextEx(mainFont, value, (Vector2){x + 18.0f, TILE_Y + 34.0f + (28.0f - size) * 0.5f}, size, 2.0f, color);
}

/* Lado esquerdo: capa, faixa/progresso/dificuldade ao lado, titulo, blocos de info e botao PLAY.
 * Todas as formas primeiro, depois a capa (textura), depois os textos. */
static void DrawHero(void) {
    const Rectangle frame = CoverFrame();
    const SongEntry* song = CurrentSong();
    const int notes = FreeplayStars_Notes(song);
    const float rating = FreeplayStars_Rating(notes);
    if (notes != notesTextFor) {
        notesTextFor = notes;
        if (notes == -2) snprintf(notesText, sizeof(notesText), "...");
        else if (notes < 0) snprintf(notesText, sizeof(notesText), "-");
        else snprintf(notesText, sizeof(notesText), "%d", notes);
        if (notes > 0) snprintf(levelText, sizeof(levelText), "LV %.1f", (double)rating);
        else snprintf(levelText, sizeof(levelText), "LV --");
    }

    // --- formas ---
    DrawCoverBack(frame);

    const float barY = 196.0f;
    const float frac = shownCount > 0 ? (float)(selectedSong + 1) / (float)shownCount : 0.0f;
    DrawRectangle((int)SIDE_X, (int)barY, (int)SIDE_W, 6, (Color){40, 34, 70, 255});
    DrawRectangleGradientH((int)SIDE_X, (int)barY, (int)(SIDE_W * frac), 6, ACCENT, CYAN);
    FreeplayStars_Draw((Vector2){SIDE_X, 252.0f}, STAR_SIZE, starsShown, rating, 1.0f);
    DrawRectangle((int)SIDE_X, 292, (int)SIDE_W, 1, CARD_EDGE);

    // Filete sob o titulo.
    DrawRectangleGradientH((int)HERO_X, (int)TITLE_Y + 62, 220, 4, ACCENT, Alpha(CYAN, 0.0f));

    DrawTileBack(HERO_X, ACCENT);
    DrawTileBack(HERO_X + TILE_W + 16.0f, CYAN);

    // Botao PLAY inclinado, com sombra e tecla ENTER dentro.
    DrawSlant((Rectangle){PLAY_BTN.x + 6.0f, PLAY_BTN.y + 6.0f, PLAY_BTN.width, PLAY_BTN.height}, 0.3f, SHADOW,
              SHADOW);
    DrawSlant(PLAY_BTN, 0.3f, ACCENT, THEME_VIOLET);
    DrawSlant((Rectangle){PLAY_BTN.x + PLAY_BTN.height * 0.3f - 1.0f, PLAY_BTN.y, PLAY_BTN.width, 2.0f}, 0.3f,
              Alpha(THEME_HOT, 0.9f), Alpha(THEME_HOT, 0.1f));
    const Rectangle enterCap = {PLAY_BTN.x + PLAY_BTN.width - 84.0f, PLAY_BTN.y + 16.0f, 70.0f, 24.0f};
    DrawRectangleRounded(enterCap, 0.3f, 6, Alpha(WHITE, 0.22f));
    // Seta de play.
    const float px = PLAY_BTN.x + 40.0f, pcy = PLAY_BTN.y + PLAY_BTN.height * 0.5f;
    DrawTriangle((Vector2){px, pcy - 11.0f}, (Vector2){px, pcy + 11.0f}, (Vector2){px + 16.0f, pcy}, WHITE);

    // --- capa ---
    DrawCoverImage(frame);
    DrawRectangleLinesEx(frame, 2.0f, Alpha(WHITE, 0.55f + 0.45f * selectPulse));

    // --- textos ---
    static TextMeasure indexMeasure, levelMeasure, nextMeasure, oppMeasure, notesMeasure;
    DrawTextEx(mainFont, "TRACK", (Vector2){SIDE_X, 100.0f}, 15.0f, 3.0f, TEXT_DIM);
    const float iw = TextMeasure_Get(&indexMeasure, mainFont, indexText, 64.0f, 2.0f).x;
    DrawTextEx(mainFont, indexText, (Vector2){SIDE_X, 118.0f}, 64.0f, 2.0f, THEME_TEXT);
    DrawTextEx(mainFont, totalText, (Vector2){SIDE_X + iw + 10.0f, 152.0f}, 24.0f, 2.0f, TEXT_DIM);

    DrawTextEx(mainFont, "DIFFICULTY", (Vector2){SIDE_X, 222.0f}, 15.0f, 3.0f, TEXT_DIM);
    const float lw = TextMeasure_Get(&levelMeasure, mainFont, levelText, 16.0f, 2.0f).x;
    DrawTextEx(mainFont, levelText, (Vector2){SIDE_X + SIDE_W - lw, 222.0f}, 16.0f, 2.0f, CYAN);

    if (selectedSong + 1 < shownCount) {
        const char* next = songs[shown[selectedSong + 1]].name;
        DrawTextEx(mainFont, "UP NEXT", (Vector2){SIDE_X, 304.0f}, 13.0f, 3.0f, TEXT_DIM);
        const float ns = FitSize(&nextMeasure, next, 20.0f, 1.0f, SIDE_W);
        DrawTextEx(mainFont, next, (Vector2){SIDE_X, 320.0f}, ns, 1.0f, TEXT_IDLE);
    }

    DrawTextEx(mainFont, song->name, (Vector2){HERO_X + 3.0f, TITLE_Y + 4.0f}, titleSize, 2.0f, Alpha(BLACK, 0.6f));
    DrawTextEx(mainFont, song->name, (Vector2){HERO_X, TITLE_Y}, titleSize, 2.0f, WHITE);

    DrawTileText(HERO_X, "CHARACTER", FreeplayIcon_Opponent(), &oppMeasure, ACCENT);
    DrawTileText(HERO_X + TILE_W + 16.0f, "NOTES", notesText, &notesMeasure, CYAN);

    DrawTextEx(mainFont, "PLAY", (Vector2){PLAY_BTN.x + 70.0f, PLAY_BTN.y + 12.0f}, 32.0f, 6.0f, WHITE);
    DrawTextEx(mainFont, "ENTER", (Vector2){enterCap.x + 10.0f, enterCap.y + 4.0f}, 16.0f, 1.0f, WHITE);
}

/* Barra de cima: etiqueta inclinada "FREEPLAY", contagem e espaco da busca a direita. */
static void DrawHeader(void) {
    static char sub[40];
    static int subFor = -1;
    if (subFor != shownCount) {
        subFor = shownCount;
        snprintf(sub, sizeof(sub), "%d SONGS", shownCount);
    }
    DrawRectangleGradientV(0, 0, (int)SCREEN_W, (int)TOP_H, Alpha(THEME_VOID, 0.95f), Alpha(THEME_VOID, 0.75f));
    DrawRectangle(0, (int)TOP_H, (int)SCREEN_W, 1, CARD_EDGE);
    DrawSlant((Rectangle){-40.0f, 0.0f, 320.0f, TOP_H}, 0.35f, ACCENT, THEME_VIOLET);
    DrawSlant((Rectangle){290.0f, 0.0f, 6.0f, TOP_H}, 0.35f, CYAN, CYAN);
    DrawRectangle(0, (int)TOP_H - 3, 300, 3, Alpha(THEME_HOT, 0.6f));

    DrawTextEx(mainFont, "FREEPLAY", (Vector2){HERO_X - 24.0f, 15.0f}, 34.0f, 6.0f, WHITE);
    DrawTextEx(mainFont, sub, (Vector2){340.0f, 24.0f}, 16.0f, 3.0f, TEXT_DIM);
}

/* Barra de baixo: legenda em "caixas de tecla", uma depois da outra (medidas, sem sobrepor). */
#define HINT_COUNT 4
static void DrawFooter(void) {
    static const struct { const char* key; const char* action; } hints[HINT_COUNT] = {
        {"UP / DOWN", "SELECT"},
        {"ENTER", "PLAY"},
        {"PGUP / PGDN", "PAGE"},
        {"ESC", "BACK"},
    };
    static TextMeasure keyMeasure[HINT_COUNT], actMeasure[HINT_COUNT];
    Vector2 k[HINT_COUNT];
    float x[HINT_COUNT];
    const float y = BOTTOM_Y + 10.0f;

    DrawRectangle(0, (int)BOTTOM_Y, (int)SCREEN_W, (int)(SCREEN_H - BOTTOM_Y), Alpha(THEME_VOID, 0.9f));
    DrawRectangle(0, (int)BOTTOM_Y, (int)SCREEN_W, 1, CARD_EDGE);
    float cx = HERO_X;
    for (int h = 0; h < HINT_COUNT; ++h) {
        k[h] = TextMeasure_Get(&keyMeasure[h], mainFont, hints[h].key, 15.0f, 1.0f);
        const float a = TextMeasure_Get(&actMeasure[h], mainFont, hints[h].action, 15.0f, 2.0f).x;
        x[h] = cx;
        const Rectangle cap = {cx, y, k[h].x + 16.0f, 24.0f};
        DrawRectangleRounded(cap, 0.3f, 6, Alpha(WHITE, 0.12f));
        DrawRectangle((int)cap.x + 3, (int)(cap.y + cap.height) - 2, (int)cap.width - 6, 2, ACCENT);
        cx += cap.width + 10.0f + a + 30.0f;
    }
    for (int h = 0; h < HINT_COUNT; ++h) {
        DrawTextEx(mainFont, hints[h].key, (Vector2){x[h] + 8.0f, y + 4.0f}, 15.0f, 1.0f, WHITE);
        DrawTextEx(mainFont, hints[h].action, (Vector2){x[h] + k[h].x + 26.0f, y + 5.0f}, 15.0f, 2.0f, TEXT_DIM);
    }
}

static void Freeplay_Draw([[maybe_unused]] RayScene* scene) {
    Render_SetCamera(&cam);
    DrawBackdrop();

    if (songCount <= 0 || shownCount <= 0) {
        const bool none = songCount <= 0;
        DrawTextEx(mainFont, none ? "NO SONGS FOUND" : "NO MATCH", (Vector2){HERO_X, 300.0f}, 48.0f, 3.0f,
                   THEME_TEXT);
        DrawRectangleGradientH((int)HERO_X, 360, 220, 4, ACCENT, Alpha(CYAN, 0.0f));
        DrawTextEx(mainFont,
                   none ? "Add songs to assets/songs/ or assets/mods/<mod>/songs/" : "Try another name and press ENTER",
                   (Vector2){HERO_X, 380.0f}, 21.0f, 1.5f, THEME_MUTED);
        DrawHeader();
        if (!none) SearchBox_Draw(&search, mainFont);
        DrawFooter();
        Render_StopCamera();
        return;
    }

    // So os cartoes perto da selecao; os demais nem sao percorridos.
    const int first = (int)fmaxf(0.0f, floorf(listOffset - ROW_VISIBLE));
    const int last = (int)fminf((float)(shownCount - 1), ceilf(listOffset + ROW_VISIBLE));
    // Passadas por tipo (formas, depois textos): cada troca de textura quebra o lote de draw calls.
    FreeplayRow row;
    for (int i = first; i <= last; ++i)
        if (FreeplayRow_Get(i, &row))
            DrawRowShapes(&row);
    for (int i = first; i <= last; ++i)
        if (FreeplayRow_Get(i, &row))
            DrawRowText(i, &row);

    DrawHero();
    DrawHeader();
    SearchBox_Draw(&search, mainFont);
    DrawFooter();

    Render_StopCamera();
}

static void Freeplay_Destroy([[maybe_unused]] RayScene* scene) {
    FreeplayIcon_Unload();
    FreeplayStars_Unload();
    bg.image = (Texture2D) {0}; // textura compartilhada: quem libera e MenuBackground_Free

    SongList_Free(songs);
    songs = NULL;
    songCount = 0;
    free(shown);
    shown = NULL;
    shownCount = 0;
    selectedSong = 0;
    listOffset = 0.0f;
}

static RayScene scene;
Scene_MakeSceneCode(
    scene,
    Freeplay_SetScene,
    Freeplay_Create,
    Freeplay_Update,
    Freeplay_Draw,
    Freeplay_Destroy
);
