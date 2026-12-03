/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/*
 * MenuAudioLevel.c - guarda o maior pico do mix final ate o jogo ler (uma atomica, sem lock).
 */
#include "scenes/menu/MenuAudioLevel.h"
#include "raylib.h"
#include <math.h>
#include <stdatomic.h>

static _Atomic float audioPeak;

/* Thread de audio: buffer f32 estereo do mix final. */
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

void MenuAudioLevel_Begin(void) {
    atomic_store(&audioPeak, 0.0f);
    AttachAudioMixedProcessor(PeakProcessor);
}

float MenuAudioLevel_Take(void) {
    return atomic_exchange_explicit(&audioPeak, 0.0f, memory_order_relaxed);
}

void MenuAudioLevel_End(void) {
    DetachAudioMixedProcessor(PeakProcessor);
}
