/*
 * MenuBackground.c - fundo espacial compartilhado pelas telas de menu.
 *
 * Gerado uma vez por shader (nebulosa em fbm + 3 camadas de estrelas + vinheta) numa
 * RenderTexture e mantido residente ate o fim do jogo: a troca de cena destroi a anterior
 * antes de criar a nova, entao uma contagem de referencias geraria a textura de novo a cada tela.
 * Sem shader (GL sem GLSL 330): gradiente simples.
 */
#include "scenes/menu/MenuBackground.h"
#include "scenes/menu/MenuTheme.h"
#include "rlgl.h"
#include <stddef.h>

#define BG_W 1280
#define BG_H 720

static const char kFsSpace[] =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "uniform vec2 uRes;\n"
    "out vec4 finalColor;\n"
    "float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }\n"
    "float noise(vec2 p) {\n"
    "    vec2 i = floor(p); vec2 f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);\n"
    "}\n"
    "float fbm(vec2 p) { float v = 0.0; float a = 0.5; for (int i = 0; i < 6; i++) { v += a * noise(p); p = p * 2.03 + vec2(1.7, 9.2); a *= 0.5; } return v; }\n"
    /* Uma estrela por celula (com probabilidade prob), longe da borda da celula para nao cortar o brilho. */
    "vec3 stars(vec2 px, float cell, float prob, float rad, float seed) {\n"
    "    vec2 c = floor(px / cell); vec2 f = px - c * cell;\n"
    "    if (hash(c + seed) > prob) return vec3(0.0);\n"
    "    vec2 pos = (0.2 + 0.6 * vec2(hash(c + seed + 1.3), hash(c + seed + 7.1))) * cell;\n"
    "    vec2 d = f - pos;\n"
    "    float b = 0.3 + 0.7 * hash(c + seed + 3.7);\n"
    "    float s = exp(-dot(d, d) / (rad * rad)) * b;\n"
    "    s += (exp(-abs(d.x) * 0.9) * exp(-abs(d.y) * 0.18) + exp(-abs(d.y) * 0.9) * exp(-abs(d.x) * 0.18)) * b * step(4.0, rad) * 0.35;\n"
    "    float t = hash(c + seed + 5.5);\n"
    "    vec3 tint = t < 0.3 ? vec3(1.0, 0.75, 0.9) : (t < 0.6 ? vec3(0.7, 0.88, 1.0) : vec3(1.0));\n"
    "    return tint * s;\n"
    "}\n"
    "void main() {\n"
    "    vec2 uv = vec2(fragTexCoord.x, 1.0 - fragTexCoord.y);\n" /* render texture fica de ponta cabeca */
    "    vec2 px = uv * uRes;\n"
    "    vec2 p = (px - 0.5 * uRes) / uRes.y;\n"
    "    vec3 col = mix(vec3(0.016, 0.012, 0.040), vec3(0.040, 0.018, 0.070), uv.y);\n"
    "    vec2 q = p * 1.5 + vec2(3.1, 1.7);\n"
    "    float n1 = fbm(q + 1.6 * vec2(fbm(q * 1.3), fbm(q * 1.3 + 4.7)));\n"
    "    float n2 = fbm(q * 2.2 - vec2(5.2, 1.3));\n"
    "    vec3 violet = vec3(0.40, 0.20, 0.95);\n"
    "    vec3 magenta = vec3(1.0, 0.25, 0.59);\n"
    "    vec3 cyan = vec3(0.31, 0.78, 1.0);\n"
    "    float neb = smoothstep(0.42, 0.95, n1);\n"
    "    col += violet * neb * 0.24;\n"
    "    col += magenta * smoothstep(0.30, 0.75, n1 * n2) * 0.22;\n"
    "    col += cyan * smoothstep(0.60, 0.92, n2) * 0.10 * (1.0 - neb);\n"
    "    col *= 0.70 + 0.30 * smoothstep(0.25, 0.65, fbm(q * 3.1 + 7.0));\n" /* faixas de poeira */
    "    float dust = 0.6 + 0.4 * neb;\n"
    "    col += stars(px, 9.0, 0.10, 0.7, 0.0) * 0.55 * dust;\n"
    "    col += stars(px, 31.0, 0.22, 1.2, 17.0) * 0.85;\n"
    "    col += stars(px, 140.0, 0.30, 4.5, 41.0);\n"
    "    col *= 1.0 - 0.6 * smoothstep(0.45, 1.15, length(p * vec2(0.85, 1.15)));\n"
    "    col += (hash(px) - 0.5) / 255.0;\n" /* dither: sem faixas no gradiente */
    "    finalColor = vec4(col, 1.0);\n"
    "}\n";

static RenderTexture2D target;
static char loaded;

void MenuBackground_Init(void)
{
    if (loaded) return;
    loaded = 1;

    target = LoadRenderTexture(BG_W, BG_H);
    if (target.id == 0) return;

    const Shader shader = LoadShaderFromMemory(NULL, kFsSpace);
    const Texture2D white = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};

    BeginTextureMode(target);
    ClearBackground(THEME_VOID);
    if (shader.id != rlGetShaderIdDefault()) {
        const float res[2] = {(float)BG_W, (float)BG_H};
        SetShaderValue(shader, GetShaderLocation(shader, "uRes"), res, SHADER_UNIFORM_VEC2);
        BeginShaderMode(shader);
        DrawTexturePro(white, (Rectangle) {0, 0, 1, 1}, (Rectangle) {0, 0, BG_W, BG_H}, (Vector2) {0}, 0.0f, WHITE);
        EndShaderMode();
    } else {
        DrawRectangleGradientV(0, 0, BG_W, BG_H, (Color) {20, 8, 36, 255}, THEME_VOID);
    }
    EndTextureMode();

    UnloadShader(shader);
    SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
}

Texture2D MenuBackground_Get(void)
{
    MenuBackground_Init();
    return target.texture;
}

void MenuBackground_Free(void)
{
    if (target.id != 0)
        UnloadRenderTexture(target);
    target = (RenderTexture2D) {0};
    loaded = 0;
}
