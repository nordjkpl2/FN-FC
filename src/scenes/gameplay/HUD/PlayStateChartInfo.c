/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateChartInfo.c - Chart Debug Info: notas e NPS de cada lado, "atual (max)".
 *
 * No Load copia so os tempos (4 bytes por nota, e so com a opcao ligada), ordena e acha o NPS maximo
 * (janela de 1 s do chart). No Refresh dois ponteiros andam com o tempo: passadas e janela atual.
 * O texto e rasterizado numa textura so quando algum numero muda.
 */

#include "scenes/gameplay/HUD/PlayStateChartInfo.h"
#include "scenes/gameplay/HUD/PlayStateText.h"
#include "data/song/SongStream.h"
#include "logic/notes/Note.h"
#include "GameData.h"
#include "core/Log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 1280.0f
#define INFO_W 440
#define INFO_LINE_H 26
#define INFO_LINES 4
#define INFO_H (INFO_LINE_H * INFO_LINES)
#define INFO_FONT 22.0f
#define NPS_WINDOW_S 1.0f
#define INFO_MARGIN 8.0f

typedef struct {
    float* times;   /* ordenados */
    size_t count, cap;
    int maxNps;
    size_t passed;  /* times[0..passed) <= agora */
    size_t lo;      /* times[lo..passed) dentro do ultimo segundo */
} SideInfo;

static SideInfo sides[2];   /* 0 = oponente, 1 = BF (Note.mustHit) */
static char loaded = 0;
static float lastTime = 0.0f;
static size_t shown[4];
static char textDirty = 1;
static RenderTexture2D rt = {0};

static int CompareFloat(const void* a, const void* b) {
    const float x = *(const float*)a, y = *(const float*)b;
    return (x > y) - (x < y);
}

static void Push(SideInfo* s, float t) {
    if (s->count == s->cap) {
        const size_t cap = s->cap > 0 ? s->cap * 2 : 1024;
        float* grown = realloc(s->times, sizeof(float) * cap);
        if (grown == NULL) Log_FatalF("PlayStateChartInfo: sem memoria para %zu notas", cap);
        s->times = grown;
        s->cap = cap;
    }
    s->times[s->count++] = t;
}

static void Collect(DataNote* data, int count) {
    for (int i = 0; i < count; i++) {
        Note n;
        Note_Load(&n, data + i);   /* mesma regra de lane/lado da gameplay */
        if (n.id >= 0) Push(&sides[n.mustHit ? 1 : 0], n.time);
    }
}

static void Finish(SideInfo* s) {
    char sorted = 1;
    for (size_t i = 1; i < s->count && sorted; i++)
        if (s->times[i] < s->times[i - 1]) sorted = 0;
    if (!sorted) qsort(s->times, s->count, sizeof(float), CompareFloat);

    size_t lo = 0;
    for (size_t hi = 0; hi < s->count; hi++) {
        while (s->times[lo] <= s->times[hi] - NPS_WINDOW_S) lo++;
        if ((int)(hi - lo + 1) > s->maxNps) s->maxNps = (int)(hi - lo + 1);
    }
}

void PlayStateChartInfo_Load(const Song* song) {
    PlayStateChartInfo_Unload();
    if (!gameOptions.chartInfo || song == NULL) return;

    if (song->stream != NULL) {   /* streaming: le cada secao uma vez e solta */
        const int total = SongStream_SectionCount(song->stream);
        for (int k = 0; k < total; k++) {
            DataNote* data = NULL;
            char mustHit = 0;
            const int count = SongStream_LoadSection(song->stream, k, &data, &mustHit);
            Collect(data, count);
            free(data);
        }
    } else {
        for (int i = 0; i < song->sectionCount; i++)
            Collect(song->sections[i].notes, song->sections[i].noteCount);
    }
    Finish(&sides[0]);
    Finish(&sides[1]);
    loaded = 1;
    lastTime = 0.0f;
    textDirty = 1;
}

void PlayStateChartInfo_Unload(void) {
    for (int i = 0; i < 2; i++) {
        free(sides[i].times);
        sides[i] = (SideInfo) {0};
    }
    loaded = 0;
    /* rt fica: reaproveitada pela proxima musica */
}

static void Advance(SideInfo* s, float t) {
    while (s->passed < s->count && s->times[s->passed] <= t) s->passed++;
    while (s->lo < s->passed && s->times[s->lo] <= t - NPS_WINDOW_S) s->lo++;
}

static void Rasterize(void) {
    const Font* font = PlayStateText_Font();
    const SideInfo* bf = &sides[1];
    const SideInfo* opp = &sides[0];
    char lines[INFO_LINES][64];
    (void)snprintf(lines[0], sizeof(lines[0]), "BF Notes: %zu (%zu)", bf->passed, bf->count);
    (void)snprintf(lines[1], sizeof(lines[1]), "BF NPS: %zu (%d)", bf->passed - bf->lo, bf->maxNps);
    (void)snprintf(lines[2], sizeof(lines[2]), "Oppo Notes: %zu (%zu)", opp->passed, opp->count);
    (void)snprintf(lines[3], sizeof(lines[3]), "Oppo NPS: %zu (%d)", opp->passed - opp->lo, opp->maxNps);

    static const int dirs[4][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}};
    BeginTextureMode(rt);
    ClearBackground((Color) {0, 0, 0, 0});
    for (int l = 0; l < INFO_LINES; l++) {
        const Vector2 m = MeasureTextEx(*font, lines[l], INFO_FONT, 1.0f);
        const float x = (float)INFO_W - m.x - 2.0f;   /* alinhado a direita, sobra p/ contorno */
        const float y = (float)(l * INFO_LINE_H) + ((float)INFO_LINE_H - m.y) * 0.5f;
        for (int k = 0; k < 4; k++)   /* contorno preto, como o score */
            DrawTextEx(*font, lines[l], (Vector2) {x + (float)dirs[k][0], y + (float)dirs[k][1]}, INFO_FONT, 1.0f, BLACK);
        DrawTextEx(*font, lines[l], (Vector2) {x, y}, INFO_FONT, 1.0f, WHITE);
    }
    EndTextureMode();
}

void PlayStateChartInfo_Refresh(float songTime) {
    if (!loaded || !gameOptions.chartInfo) return;
    if (songTime < lastTime)   /* restart ou seek para tras: reconta do inicio */
        for (int i = 0; i < 2; i++) sides[i].passed = sides[i].lo = 0;
    lastTime = songTime;
    Advance(&sides[0], songTime);
    Advance(&sides[1], songTime);

    const size_t now[4] = {sides[1].passed, sides[1].passed - sides[1].lo, sides[0].passed, sides[0].passed - sides[0].lo};
    if (!textDirty && memcmp(now, shown, sizeof(now)) == 0) return;

    if (rt.id == 0) {
        rt = LoadRenderTexture(INFO_W, INFO_H);
        if (rt.id == 0) return;
        SetTextureFilter(rt.texture, TEXTURE_FILTER_BILINEAR);
    }
    memcpy(shown, now, sizeof(now));
    textDirty = 0;
    Rasterize();
}

void PlayStateChartInfo_Draw(void) {
    if (!loaded || !gameOptions.chartInfo || rt.id == 0) return;
    const Vector2 pos = {SCREEN_W - (float)INFO_W - INFO_MARGIN, INFO_MARGIN};   /* canto superior direito */
    DrawTextureRec(rt.texture, (Rectangle) {0.0f, 0.0f, (float)INFO_W, -(float)INFO_H}, pos, WHITE);
}
