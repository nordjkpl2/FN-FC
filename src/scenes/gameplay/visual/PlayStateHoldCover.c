/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateHoldCover.c - Note Style Vanilla: hold cover do FNF nos receptores.
 *
 * holdCoverStart (1 frame) -> holdCover (loop) enquanto segura -> holdCoverEnd se o sustain terminou inteiro.
 * Atlas unico vermelho (R = 1, G = B = quanto vai para o branco), recolorido por coluna num shader.
 * Custo: 1 textura + 1 shader carregados uma vez; 8 covers fixos, sem alocar no jogo.
 */

#include "scenes/gameplay/visual/PlayStateHoldCover.h"
#include "scenes/gameplay/notes/PlayStateStrums.h"
#include "GameData.h"

#define COVER_TEXTURE     "assets/images/holdCover.png"
#define COVER_ATLAS       "assets/images/holdCover.xml"
#define COVER_FPS         24
#define COVER_ANCHOR      150.0f /* centro do brilho no quadro 300x400 do atlas */
#define STRUM_BASE_SCALE  0.7f   /* escala normal do receptor: cover em escala 1 */

enum { COVER_OFF, COVER_START, COVER_LOOP, COVER_END };

typedef struct {
    RayAnimatedObject object;
    float endTime; /* fim do sustain atual (s) */
    float timer;   /* tempo restante do start/end */
    char state;
    char held;     /* _Hold chamado neste frame */
    char burst;
} HoldCover;

/* Atlas vermelho com brilho branco: vira a cor da coluna (fragColor) misturada ao branco por G. */
static const char kFsCover[] =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "in vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec4 t = texture(texture0, fragTexCoord);\n"
    "    finalColor = vec4(mix(fragColor.rgb, vec3(1.0), t.g), t.a * fragColor.a);\n"
    "}\n";

/* Cores padrao das notas (Psych): roxo, ciano, verde, vermelho. */
static const Color kLaneColors[PLAYSTATE_LANES] = {
    {0xC2, 0x4B, 0x99, 255}, {0x00, 0xFF, 0xFF, 255}, {0x12, 0xFA, 0x05, 255}, {0xF9, 0x39, 0x3F, 255},
};

static RayAnimationHandler coverSet;
static char coverLoaded;
static int animStart = -1, animLoop = -1, animEnd = -1;
static Shader tintShader;
static char tintOk;
static Color laneColor[PLAYSTATE_LANES];
static HoldCover covers[2][PLAYSTATE_LANES]; /* [bfSide][lane] */

void PlayStateHoldCover_Load(void) {
    // Cor das colunas: mesma regra das notas (skin de mod colorida tem cor propria; padrao e mascara
    // RGB usam o ajuste da coluna; kLaneColors = canal R da paleta da Psych 0.7).
    const bool shift = Note_ColorMode() != NOTE_COLOR_NONE;
    for (int lane = 0; lane < PLAYSTATE_LANES; lane++)
        laneColor[lane] = shift && GameData_LaneShifted(lane)
            ? GameData_ShiftColor(kLaneColors[lane], GameData_LaneShift(lane)) : kLaneColors[lane];

    if (gameOptions.noteStyle != NOTE_STYLE_VANILLA || coverLoaded)
        return;
    coverLoaded = 1;
    if (!FileExists(COVER_TEXTURE) || !FileExists(COVER_ATLAS))
        return;

    coverSet = AnimationSet_LoadAnimations(COVER_ATLAS, Render_LoadTexture(COVER_TEXTURE));
    AnimationSet_SetData(animStart, coverSet, "holdCoverStart", COVER_FPS, 0, 0, 0);
    AnimationSet_SetData(animLoop, coverSet, "holdCover", COVER_FPS, 1, 0, 0);
    AnimationSet_SetData(animEnd, coverSet, "holdCoverEnd", COVER_FPS, 0, 0, 0);

    tintShader = LoadShaderFromMemory(NULL, kFsCover);
    tintOk = IsShaderValid(tintShader);
}

void PlayStateHoldCover_Reset(void) {
    for (int side = 0; side < 2; side++)
        for (int lane = 0; lane < PLAYSTATE_LANES; lane++)
            covers[side][lane].state = COVER_OFF;
}

static void Play(HoldCover* c, char state, int anim) {
    c->state = state;
    AnimatedObject_SetAnimation(&c->object, anim);
    c->timer = AnimationSet_AnimationLength(&coverSet, anim);
}

void PlayStateHoldCover_Hold(int lane, char bfSide, float endTime, char burst) {
    if (animLoop < 0 || (unsigned int)lane >= PLAYSTATE_LANES || gameOptions.noteStyle != NOTE_STYLE_VANILLA)
        return;

    HoldCover* c = &covers[bfSide != 0][lane];
    c->held = 1;
    if (c->state == COVER_START || c->state == COVER_LOOP) {
        // Sustains encadeados (ou sobrepostos) na mesma coluna: o cover so estende.
        if (endTime > c->endTime) c->endTime = endTime;
        c->burst |= burst;
        return;
    }

    Render_DefaultAnimated(&c->object);
    c->object.animationSet = coverSet;
    c->endTime = endTime;
    c->burst = burst;
    Play(c, animStart >= 0 ? COVER_START : COVER_LOOP, animStart >= 0 ? animStart : animLoop);
}

void PlayStateHoldCover_Update(float time, char paused) {
    if (paused)
        return;

    for (int side = 0; side < 2; side++) {
        for (int lane = 0; lane < PLAYSTATE_LANES; lane++) {
            HoldCover* c = &covers[side][lane];
            if ((c->state == COVER_START || c->state == COVER_LOOP) && !c->held) {
                // Sem hold neste frame: chegou ao fim do sustain (estoura) ou soltou/errou antes (some).
                if (c->burst && animEnd >= 0 && time >= c->endTime) Play(c, COVER_END, animEnd);
                else c->state = COVER_OFF;
            }
            c->held = 0;
        }
    }
}

/* Centraliza no receptor pelo frame parado (o confirm tem outro tamanho/offset) e segue a escala dele. */
static void Place(HoldCover* c, const StrumNote* strum) {
    const RayAnimatedObject* s = &strum->object;
    const float scale = s->scaleX / STRUM_BASE_SCALE;
    Vector2 center = s->position;

    const int idle = StrumNote_IdleAnimation(strum->id);
    if ((unsigned int)idle < (unsigned int)s->animationSet.animationCount) {
        const RayAnimation* a = &s->animationSet.animations[idle];
        if (a->frameCount > 0) {
            const Frame* f = &a->frames[0];
            center.x += -a->animationOffset.x + ((float)f->w * 0.5f - (float)f->fx) * s->scaleX;
            center.y += -a->animationOffset.y + ((float)f->h * 0.5f - (float)f->fy) * s->scaleY;
        }
    }

    c->object.scaleX = scale;
    c->object.scaleY = scale;
    c->object.position.x = center.x - COVER_ANCHOR * scale;
    c->object.position.y = center.y - COVER_ANCHOR * scale;
}

void PlayStateHoldCover_Draw(float deltaTime) {
    if (animLoop < 0)
        return;

    char began = 0;
    for (int side = 0; side < 2; side++) {
        const StrumNote* strums = side ? PlayStateStrums_Bf() : PlayStateStrums_Dad();
        for (int lane = 0; lane < PLAYSTATE_LANES; lane++) {
            HoldCover* c = &covers[side][lane];
            if (c->state == COVER_OFF)
                continue;

            if (c->state != COVER_LOOP) {
                c->timer -= deltaTime;
                if (c->timer <= 0.0f) {
                    if (c->state == COVER_END) {
                        c->state = COVER_OFF;
                        continue;
                    }
                    Play(c, COVER_LOOP, animLoop);
                }
            }

            const StrumNote* strum = &strums[lane];
            Place(c, strum);
            const Color col = laneColor[lane];
            c->object.color = tintOk ? (Color){col.r, col.g, col.b, strum->object.color.a}
                                     : (Color){255, 255, 255, strum->object.color.a};

            if (!began && tintOk) {
                BeginShaderMode(tintShader);
                began = 1;
            }
            AnimatedObject_UpdateFrame(&c->object);
            Render_DrawAnimatedObject(&c->object);
        }
    }
    if (began)
        EndShaderMode();
}
