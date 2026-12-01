/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStateBeat.c - relogio da musica do PlayState.
 */

#include "scenes/gameplay/characters/PlayStateBeat.h"
#include <math.h>
#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/flow/PlayStateIntro.h"
#include "scenes/gameplay/stage/PlayStateStage.h"
#include "scenes/gameplay/events/PlayStateEventsInGameplay.h"
#include "scenes/gameplay/characters/PlayStateExtraChars.h"
#include "logic/beatmanager/BeatManager.h"
#include "scenes/gameplay/script/PlayStateLua.h"
#include "GameData.h"

static const Song* beatSong;   /* musica da cena (ponteiro para o Song do PlayState) */
static BeatManager songBeat;
static int currentSteps;
static int currentSection;
static float beatSeconds;      /* 60 / bpm: recalculado so quando o bpm muda, nao a cada frame */

static void SetBpm(float bpm) {
    songBeat.bpm = bpm;
    beatSeconds = 60.0f / bpm;
}

/* Troca a secao atual: a camera segue quem canta e o bpm passa a ser o da secao. */
static void UpdateSection(void) {
    if (currentSection >= beatSong->sectionCount)
        return;

    const Section* section = beatSong->sections + currentSection;
    PlayStateCamera_Follow(section->mustHit ? PlayStateAnimations_Bf() : PlayStateAnimations_Dad());
    PlayStateLua_MoveCamera(section->mustHit);
    SetBpm(section->bpm);
}

static void StepHit(void) {
    PlayStateStage_Trigger(STAGE_TRIGGER_STEP, songBeat.step >> 2, songBeat.step, currentSection, 0);
    PlayStateLua_Step(songBeat.step);
    if (currentSection >= beatSong->sectionCount)
        return;

    PlayStateAudio_SyncVoices();

    const Section* section = beatSong->sections + currentSection;
    if (++currentSteps >= section->len) {
        currentSteps = 0;
        currentSection++;
        UpdateSection();
        PlayStateStage_Trigger(STAGE_TRIGGER_SECTION, songBeat.step >> 2, songBeat.step, currentSection, 0);
        PlayStateLua_Section(currentSection, currentSection < beatSong->sectionCount && beatSong->sections[currentSection].mustHit);
    }
}

/* Volta a um personagem para idle no beat, se ele nao estiver cantando. */
static void BeatIdle(Character* character) {
    if (character->object.currentAnim.animationIndex != character->animations.idle)
        return;

    if (!character->idled || AnimatedObject_FinishedAnimation(&character->object))
        AnimatedObject_SetAnimation(&character->object, character->animations.idle);

    character->idled = 0;
}

static void BeatHit(void) {
    const int beat = songBeat.beat;
    PlayStateAnimations_GfBeat(beat);   /* Set GF Speed e animacao especial ficam la */
    PlayStateStage_Trigger(STAGE_TRIGGER_BEAT, beat, songBeat.step, currentSection, 0); /* onBeatHit do .lua */
    PlayStateExtraChars_Beat(beat);

    if (gameOptions.bopIcons)
        PlayStateHealth_Bop();

    /* a cada 4 batidas por padrao (Camera Bopping / camZooming mudam) */
    PlayStateCamera_BeatBump(beat, gameOptions.zoomFactorUI, gameOptions.zoomFactorGAME);
    PlayStateEvents_BeatHit(beat);   /* Bopping HUD / NewBopping HUD */
    PlayStateLua_Beat(beat);

    /* beat nunca e negativo: "& 1" equivale a "% 2" sem divisao */

    if ((beat & 1) == 0) {
        BeatIdle(PlayStateAnimations_Bf());
        BeatIdle(PlayStateAnimations_Dad());
    }
}

/* sing_duration em passos (padrao 4 = 1 beat). */
static void UpdateCharacterIdle(Character* character, float beatSecs, float dt) {
    const float singTime = beatSecs * (character->singDuration * 0.25f);

    character->idleTimer += dt;
    if (character->object.currentAnim.animationIndex != character->animations.idle && character->idleTimer > singTime) {
        character->idled = 1;
        AnimatedObject_SetAnimation(&character->object, character->animations.idle);
    }
}

void PlayStateBeat_Start(const Song* song) {
    beatSong = song;
    currentSteps = 0;
    currentSection = 0;

    BeatManager_New(&songBeat);
    songBeat.music = PlayStateAudio_Inst();
    SetBpm(song->sections[0].bpm);

    songBeat.time = PlayStateIntro_Start(songBeat.bpm);
    UpdateSection();
}

void PlayStateBeat_Update(void) {
    songBeat.latency = PlayStateAudio_OutputDelay(); // 0 em 1x; com stretch o som sai ~0.1-0.2 s depois
    BeatManager_Update(&songBeat, StepHit, BeatHit);
}

/* Duracao de um step (1/4 de batida) para um bpm. Protegido contra bpm invalido. */
static double StepSeconds(float bpm) {
    return 15.0 / (double)(bpm >= 1.0f ? bpm : 1.0f);
}

/* Reposiciona o relogio em t (segundos). Percorre as secoes para achar secao, step e bpm
   corretos, e atualiza camera e bpm como se a musica tivesse chegado ali. Nao toca em notas. */
void PlayStateBeat_SeekTo(double t) {
    if (beatSong == NULL || !isfinite(t) || t < 0.0)
        return;

    double sectionStart = 0.0;   /* tempo em que a secao atual comeca */
    int globalStep = 0;          /* steps completos antes da secao atual */
    int section = 0;
    int localSteps = 0;
    double stepSecs = StepSeconds(beatSong->bpm);

    for (; section < beatSong->sectionCount; section++) {
        const Section* s = beatSong->sections + section;
        stepSecs = StepSeconds(s->bpm);
        const double span = (double)s->len * stepSecs;

        if (t < sectionStart + span) {
            localSteps = (int)floor((t - sectionStart) / stepSecs);
            break;
        }
        sectionStart += span;
        globalStep += s->len;
    }

    // Depois da ultima secao: fica no fim, sem novos steps.
    if (section >= beatSong->sectionCount)
        localSteps = 0;

    const int oldStep = songBeat.step;
    const int oldSection = currentSection;
    currentSection = section;
    currentSteps = localSteps;

    const int step = globalStep + localSteps;
    const double btime = sectionStart + (double)localSteps * stepSecs;
    BeatManager_SeekTo(&songBeat, t, btime, step);

    UpdateSection();   // ajusta camera e bpm da secao alvo (no-op se passou do fim)

    // Para frente: os scripts veem os steps pulados (curStep == N no onUpdate/onStepHit)
    if (step > oldStep) {
        PlayStateLua_SeekSteps(oldStep, step);
        if (section != oldSection)
            PlayStateLua_Section(section, section < beatSong->sectionCount && beatSong->sections[section].mustHit);
    }
}

char PlayStateBeat_SingerIsBf(void) {
    if (beatSong == NULL || currentSection >= beatSong->sectionCount)
        return 1;
    return beatSong->sections[currentSection].mustHit;
}

double PlayStateBeat_Time(void) {
    return songBeat.time;
}

double PlayStateBeat_StepCrochet(void) {
    return songBeat.stepCrochet;
}

void PlayStateBeat_SkipCountdown(void) {
    if (songBeat.time < 0) songBeat.time = 0;
}

char PlayStateBeat_InCountdown(void) {
    return songBeat.time < 0;
}

void PlayStateBeat_Countdown(float deltaTime) {
    songBeat.time += deltaTime;
    PlayStateIntro_Update(deltaTime, PlayStateAnimations_GfLoaded());
}

void PlayStateBeat_UpdateIdle(float deltaTime) {
    UpdateCharacterIdle(PlayStateAnimations_Dad(), beatSeconds, deltaTime);
    UpdateCharacterIdle(PlayStateAnimations_Bf(), beatSeconds, deltaTime);
}
