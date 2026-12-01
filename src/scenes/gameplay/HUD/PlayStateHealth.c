/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateHealth.c - vida, barra de vida e icones do PlayState.
 */

#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/flow/PlayStateChangers.h"
#include "GameData.h"
#include "data/config/HudConfig.h"
#include <float.h>
#include <math.h>

static float health;          /* 0 - 1; abaixo de 0 = morte */
static Rectangle healthbar;
static int healthbarPadding;
static Color dadColor;
static Color bfColor;
static float bop;
static float bopT;
static float bobY;            /* calculado em Update, usado no Draw */
static float sway;
static float minHealth;       /* -inf se mortal (morre abaixo de 0), senao 0 */
/* Play as oponente (sem Co-Op): "health" e a vida do jogador, que fica do lado do oponente na barra. */
static char healthOnDad;
static bool healthHidden;     /* evento Health Bar = 0: nao desenha barra nem icones */
static bool layoutHidden;     /* HUD Editor: barra escondida no layout */
static float iconScale;       /* HUD Editor: escala dos icones (1 = padrao) */

/* area interna da barra em pixels inteiros: calculada uma vez no Init */
static int innerX, innerY, innerW, innerH;
static HudXform xf[HUD_X_COUNT];
static Vector2 iconPos[2];    /* canto Psych do icone no ultimo Draw: [0] dad, [1] bf */

void PlayStateHealth_Init(char top, char mortal) {
    minHealth = mortal ? -FLT_MAX : 0.0f;   /* mortal: limite inferior finito (morre abaixo de 0) */
    healthOnDad = gameOptions.playAsOpponent && !gameOptions.coopOn && !gameOptions.botplay;
    healthbarPadding = 4;
    /* layout do HUD Editor: largura, deslocamento, escala dos icones e visibilidade */
    const HudConfig* hud = HudConfig_Get();
    const HudElement* el = &hud->el[HUD_EL_HEALTH];
    healthbar.width = roundf(600.0f * (float)hud->barWidthPct / 100.0f);
    healthbar.height = 17;
    healthbar.x = 1280.0f / 2 - healthbar.width / 2 + (float)el->offsetX;   /* centro da tela */
    /* base: y 600 (103 px da borda de baixo); topo: mesma distancia de cima */
    healthbar.y = (top ? 103.0f : 600.0f) + (float)el->offsetY;
    iconScale = (float)el->scalePct / 100.0f;
    layoutHidden = !el->visible;

    innerX = (int)healthbar.x + healthbarPadding;
    innerY = (int)healthbar.y + healthbarPadding;
    innerW = (int)healthbar.width - healthbarPadding * 2;
    innerH = (int)healthbar.height - healthbarPadding * 2;

    /* getProperty('iconP1.x') antes do primeiro Draw: vida 50% */
    const float iconY = healthbar.y + healthbar.height * 0.5f - 75.0f;
    iconPos[0] = (Vector2){(float)innerX + innerW * 0.5f - 115.0f, iconY};
    iconPos[1] = (Vector2){(float)innerX + innerW * 0.5f - 35.0f, iconY};

    dadColor = (Color) {204, 85, 180, 255};
    bfColor = (Color) {0, 217, 204, 255};
}


HudXform* PlayStateHealth_Xform(HudXformItem item) {
    return &xf[item];
}

static char XformActive(const HudXform* x) {
    return x->posX || x->posY || x->angle != 0.0f || x->scaleX != 1.0f || x->scaleY != 1.0f || x->flipX ||
           x->alpha < 1.0f || x->originSet || ColorToInt(x->color) != ColorToInt(WHITE);
}

Color PlayStateHealth_XformTint(HudXformItem item) {
    const HudXform* x = &xf[item];
    if (x->hidden) return BLANK;
    const float a = x->alpha < 0.0f ? 0.0f : (x->alpha > 1.0f ? 1.0f : x->alpha);
    return (Color){x->color.r, x->color.g, x->color.b, (unsigned char)(a * 255.0f + 0.5f)};
}

Rectangle PlayStateHealth_BarRect(char inner) {
    const float pad = inner ? (float)healthbarPadding : 0.0f;
    const HudXform* b = &xf[HUD_X_BAR];
    return (Rectangle){(b->posX ? b->x - healthbarPadding : healthbar.x) + pad,
                       (b->posY ? b->y - healthbarPadding : healthbar.y) + pad,
                       healthbar.width - pad * 2.0f, healthbar.height - pad * 2.0f};
}

Vector2 PlayStateHealth_IconPos(char p1) {
    const HudXform* x = &xf[p1 ? HUD_X_ICON_P1 : HUD_X_ICON_P2];
    return (Vector2){x->posX ? x->x : iconPos[p1 != 0].x, x->posY ? x->y : iconPos[p1 != 0].y};
}

float PlayStateHealth_IconBop(void) {
    return bop;
}

void PlayStateHealth_Reset(void) {
    for (int i = 0; i < HUD_X_COUNT; i++)
        xf[i] = (HudXform){.alpha = 1.0f, .scaleX = 1.0f, .scaleY = 1.0f, .color = WHITE};
    health = 0.5f;
    bop = 1;
    bopT = 1;
    bobY = 0;
    sway = 0;
}

void PlayStateHealth_SetCharacterColors(const Character* dad, const Character* bf) {
    if (dad->hasHealthColor) dadColor = dad->healthColor;
    if (bf->hasHealthColor) bfColor = bf->healthColor;
}

static float mult[HEALTH_MULT_COUNT] = {1.0f, 1.0f, 1.0f};

float PlayStateHealth_Mult(HealthMult which) {
    return mult[which];
}

char PlayStateHealth_SetMult(HealthMult which, float value) {
    const float v = fminf(fmaxf(roundf(value / HEALTH_MULT_STEP) * HEALTH_MULT_STEP, HEALTH_MULT_MIN(which)), HEALTH_MULT_MAX);
    const char changed = v != mult[which];
    mult[which] = v;
    return changed;
}

/* Practice Mode (pausa) deixa imortal na hora, sem reiniciar. */
static float Floor(void) {
    return PlayStateChangers_Practice() ? 0.0f : minHealth;
}

/* Soma ja escalada; deixa health em [Floor(), 1], nada mais precisa limitar depois. */
static void AddRaw(float delta) {
    const float h = health + delta, lo = Floor();
    health = h > 1.0f ? 1.0f : (h < lo ? lo : h);
}

static float Scaled(float delta) {
    return delta * mult[delta > 0.0f ? HEALTH_MULT_GAIN : HEALTH_MULT_LOSS];
}

/* Scripts (escala Psych 0..2 convertida pelo chamador): valor cru, sem multiplicador. */
float PlayStateHealth_Get(void) {
    return health;
}

void PlayStateHealth_Set(float value) {
    AddRaw(value - health);
}

void PlayStateHealth_Add(float delta) {
    AddRaw(Scaled(delta));
}

/* Escala antes de inverter: acerto do oponente no Co-Op usa o ganho (do oponente), nao a perda. */
void PlayStateHealth_AddForSide(float delta, char bfSide) {
    const float d = Scaled(delta);
    AddRaw(gameOptions.coopOn && !bfSide ? -d : d);
}

/* Drain do oponente: desce no maximo ate 0, sem matar o player (misses ainda podem matar). */
void PlayStateHealth_Drain(float delta) {
    const float h = health - delta * mult[HEALTH_MULT_DRAIN];
    if (h >= 0.0f) health = h;
    else if (health > 0.0f) health = 0.0f;
}

void PlayStateHealth_Kill(void) {
    if (Floor() < 0.0f) health = -1.0f; // imortal (botplay, Co-Op, Practice): nada
}

char PlayStateHealth_IsDead(void) {
    return health < 0;
}

void PlayStateHealth_Bop(void) {
    bopT = 0;
}

void PlayStateHealth_Update(float deltaTime) {
    if (bopT < 1) {
        bopT += deltaTime * 3.5f;
        if (bopT > 1) bopT = 1;
    }

    /* Psych recalcula iconP*.x todo frame entre onUpdate e onUpdatePost: so o onUpdatePost fica valendo */
    xf[HUD_X_ICON_P1].posX = 0;
    xf[HUD_X_ICON_P2].posX = 0;

    const float k = 1 - bopT;
    const float kk = k * k;
    bop = 1 + 0.22f * kk;
    bobY = -7 * kk;
    sway = 4 * kk;
}

float PlayStateHealth_BarY(void) {
    return healthbar.y;
}

float PlayStateHealth_CenterX(float width) {
    return healthbar.x + (healthbar.width - width) * 0.5f;
}

/* Opcao Losing Icon: o icone troca para o de derrota quando o lado esta perdendo (so visual). */
#define ICON_LOSE_BF 0.2f   /* BF perdendo: vida abaixo disso */
#define ICON_LOSE_DAD 0.8f  /* oponente perdendo: vida acima disso */

void PlayStateHealth_SetVisible(bool visible) {
    healthHidden = !visible;
}

/* Retangulo local da barra (relativo ao centro, sem escala) com flip/escala/rotacao do script. */
static void BarPart(Vector2 c, float lx, float ly, float w, float h, const HudXform* x, Color col) {
    if (x->flipX) lx = -(lx + w);
    const float sx = fabsf(x->scaleX), sy = fabsf(x->scaleY);
    DrawRectanglePro((Rectangle){c.x, c.y, w * sx, h * sy}, (Vector2){-lx * sx, -ly * sy}, x->angle, col);
}

/* Icone: caminho normal sem script; com script, posicao/escala/origin/angulo/flip/alpha da Psych. */
static void DrawIcon(Texture2D tex, Rectangle src, Rectangle r, HudXformItem item) {
    const HudXform* x = &xf[item];
    const int p1 = item == HUD_X_ICON_P1;
    iconPos[p1] = (Vector2){r.x + r.width * 0.5f - 75.0f, r.y + r.height * 0.5f - 75.0f};
    if (x->hidden) return;
    if (!XformActive(x)) {
        DrawTexturePro(tex, src, r, (Vector2){0, 0}, 0, WHITE);
        return;
    }
    const float w = r.width * fabsf(x->scaleX), h = r.height * fabsf(x->scaleY);
    const float cx = x->posX ? x->x + 75.0f : r.x + r.width * 0.5f;
    const float cy = x->posY ? x->y + 75.0f : r.y + r.height * 0.5f;
    const Vector2 o = x->originSet ? (Vector2){x->originX * w / 150.0f, x->originY * h / 150.0f}
                                   : (Vector2){w * 0.5f, h * 0.5f};
    if (x->flipX) src.width = -src.width;
    DrawTexturePro(tex, src, (Rectangle){cx - w * 0.5f + o.x, cy - h * 0.5f + o.y, w, h}, o, x->angle,
                   PlayStateHealth_XformTint(item));
}

void PlayStateHealth_Draw(Texture2D dadIcon, Texture2D bfIcon) {
    if (healthHidden || layoutHidden) return;
    const int C = 35;
    /* vida do BF (a barra e desenhada desse ponto de vista); com Play as oponente, a do BF e o inverso */
    const float bfHealth = healthOnDad ? 1.0f - health : health;
    const bool dadLosing = gameOptions.loseIcon && bfHealth > ICON_LOSE_DAD;
    const bool bfLosing = gameOptions.loseIcon && bfHealth < ICON_LOSE_BF;

    /* so a morte (vida < 0) precisa cortar em 0 */
    const float shown = bfHealth < 0 ? 0.0f : (bfHealth > 1.0f ? 1.0f : bfHealth);
    const float middle = innerW * (1.0f - shown);
    const HudXform* bx = &xf[HUD_X_BAR];
    const float barX = bx->posX ? bx->x : (float)innerX;   /* Psych: icones seguem so o x da barra */

    if (bx->hidden) {
        /* escondida pelo script: icones continuam */
    } else if (!XformActive(bx)) {
        const int splitX = innerX + (int)middle;
        const int dadW = splitX - innerX;
        const int bfW = innerX + innerW - splitX;
        DrawRectangleRec(healthbar, BLACK);
        if (dadW > 0) DrawRectangle(innerX, innerY, dadW, innerH, dadColor);
        if (bfW > 0)  DrawRectangle(splitX, innerY, bfW, innerH, bfColor);
    } else {
        const Color tint = PlayStateHealth_XformTint(HUD_X_BAR);
        const float barY = bx->posY ? bx->y : (float)innerY;
        const Vector2 c = {barX + innerW * 0.5f, barY + innerH * 0.5f};
        const float hw = healthbar.width * 0.5f, hh = healthbar.height * 0.5f;
        const float il = -hw + healthbarPadding, it = -hh + healthbarPadding;
        BarPart(c, -hw, -hh, healthbar.width, healthbar.height, bx, (Color){0, 0, 0, tint.a});
        if (middle > 0.0f) BarPart(c, il, it, middle, (float)innerH, bx, ColorTint(dadColor, tint));
        if (innerW - middle > 0.0f)
            BarPart(c, il + middle, it, innerW - middle, (float)innerH, bx, ColorTint(bfColor, tint));
    }

    const float ib = bop * iconScale;
    const float iconHalf = 75 * ib;
    const float iconCY = healthbar.y + healthbar.height / 2;
    const float iconX = barX + middle;

    DrawIcon(dadIcon, dadLosing ? Character_IconLoseFrame(dadIcon) : Character_IconFrame(dadIcon), (Rectangle) {
        .x = iconX + (C - 75) * iconScale - iconHalf - sway,
        .y = iconCY - iconHalf + bobY,
        .width = 130 * ib,
        .height = 130 * ib
    }, HUD_X_ICON_P2);

    DrawIcon(bfIcon, bfLosing ? Character_IconLoseFrame(bfIcon) : Character_IconFrame(bfIcon), (Rectangle) {
        .x = iconX + (75 - C) * iconScale - iconHalf + sway,
        .y = iconCY - iconHalf - bobY,
        .width = 145 * ib,
        .height = 145 * ib
    }, HUD_X_ICON_P1);
}
