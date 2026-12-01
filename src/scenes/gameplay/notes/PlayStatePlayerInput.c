/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * PlayStatePlayerInput.c - input do jogador: teclas, julgamento, score e misses.
 * Co-Op: cada jogador (slot 0 e 1) tem o seu conjunto de teclas e so acerta as notas do seu lado.
 */

#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/notes/PlayStatePlayerInput.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/flow/PlayStateChangers.h"
#include "scenes/gameplay/notes/PlayStateNoteSpawn.h"
#include "logic/notes/NoteTypes.h"
#include <math.h>
#include "GameData.h"

// se motal = 0 fica imortal se mortal = 1 morre
static int score;
static int misses;
static PlayStatePlayerInputEvents events;

/* Precisao estilo Psych: soma do peso de cada acerto / notas jogadas (acertos + misses). */
static float hitWeight;
static int notesPlayed;
static const float ratingWeight[4] = {
    [PLAYER_RATING_SHIT] = 0.0f, [PLAYER_RATING_BAD] = 0.34f,
    [PLAYER_RATING_GOOD] = 0.67f, [PLAYER_RATING_SICK] = 1.0f,
};

void PlayStatePlayerInput_SetEvents(const PlayStatePlayerInputEvents* newEvents) {
    events = *newEvents;
}

void PlayStatePlayerInput_Reset(void) {
    score = 0;
    misses = 0;
    hitWeight = 0.0f;
    notesPlayed = 0;
}

int PlayStatePlayerInput_Score(void) { return score; }
int PlayStatePlayerInput_Misses(void) { return misses; }
void PlayStatePlayerInput_AddScore(int amount) { score += amount; }

void PlayStatePlayerInput_CountHit(PlayerRating rating) {
    hitWeight += ratingWeight[rating];
    notesPlayed++;
}

int PlayStatePlayerInput_Accuracy(void) {
    if (notesPlayed <= 0) return 0;
    return (int)(hitWeight * 10000.0f / (float)notesPlayed + 0.5f);
}

/* ------------------------------------------------------------------ */
/* Quem controla cada lado (Co-Op e Play as)                           */
/* ------------------------------------------------------------------ */

/* Lado do BF (mustHit) e do jogador 1: BF normalmente, oponente com Play as. O jogador 2 (Co-Op) pega o outro lado. */
int PlayStatePlayerInput_Owner(const Note* note) {
    if (gameOptions.botplay) return -1;
    const char p1Side = gameOptions.playAsOpponent ? 0 : 1;
    if (note->mustHit == p1Side) return 0;
    return gameOptions.coopOn ? 1 : -1;
}

int PlayStatePlayerInput_Slots(void) { return gameOptions.coopOn ? 2 : 1; }

int PlayStatePlayerInput_Key(int slot, int lane) {
    if (!gameOptions.coopOn) return game_scheme_keys[gameOptions.scheme][lane];
    return gameOptions.coopKeys[slot][lane];
}

char PlayStatePlayerInput_Lane(int slot, int lane, int mode) {
    static const int dpad[4] = {GAMEPAD_BUTTON_LEFT_FACE_LEFT, GAMEPAD_BUTTON_LEFT_FACE_DOWN,
                                GAMEPAD_BUTTON_LEFT_FACE_UP, GAMEPAD_BUTTON_LEFT_FACE_RIGHT};
    static const int face[4] = {GAMEPAD_BUTTON_RIGHT_FACE_LEFT, GAMEPAD_BUTTON_RIGHT_FACE_DOWN,
                                GAMEPAD_BUTTON_RIGHT_FACE_UP, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT};
    const int key = PlayStatePlayerInput_Key(slot, lane);
    if (mode == 0 ? IsKeyPressed(key) : mode == 1 ? IsKeyDown(key) : IsKeyReleased(key)) return 1;
    if (!IsGamepadAvailable(slot)) return 0;
    if (mode == 0) return IsGamepadButtonPressed(slot, dpad[lane]) || IsGamepadButtonPressed(slot, face[lane]);
    if (mode == 1) return IsGamepadButtonDown(slot, dpad[lane]) || IsGamepadButtonDown(slot, face[lane]);
    return IsGamepadButtonReleased(slot, dpad[lane]) || IsGamepadButtonReleased(slot, face[lane]);
}

char PlayStatePlayerInput_SlotSideBf(int slot) {
    if (slot == 0) return gameOptions.playAsOpponent ? 0 : 1;
    return gameOptions.playAsOpponent ? 1 : 0;
}

char PlayStatePlayerInput_AutoSkips(const Note* note) {
    const NoteTypeInfo* t = NoteTypes_Get(note->type);
    if (note->mustHit) return t->ignorePlayer || t->hitCausesMiss;   /* bot do BF nao aperta nota de dano */
    return t->ignoreOpponent;
}

char PlayStatePlayerInput_Ignorable(const Note* note) {
    if (PlayStatePlayerInput_Owner(note) < 0) return PlayStatePlayerInput_AutoSkips(note);
    return NoteTypes_Get(note->type)->ignorePlayer;   /* humano usa as regras do lado do jogador */
}

/* ------------------------------------------------------------------ */
/* Acerto e miss                                                       */
/* ------------------------------------------------------------------ */

/* Vida, misses e callback de um miss (nota perdida ou nota de dano acertada). */
static void ApplyMiss(const Note* note) {
    const NoteTypeInfo* t = NoteTypes_Get(note->type);
    const float loss = isfinite(t->missHealth) ? t->missHealth : HEALTH_LOSS_MISS;
    PlayStateHealth_AddForSide(-loss, (char)note->mustHit);
    if (PlayStateChangers_Instakill() || t->missKills) PlayStateHealth_Kill();
    misses++;
    notesPlayed++;
    if (note->mustHit) events.miss(note->id, note); // so a nota do lado do BF tem animacao de erro
}

/* 1 = acerto (receptor confirma); 0 = nota de dano (so aperta). */
static char HitNote(Note* note, float songTime) {
    const NoteTypeInfo* t = NoteTypes_Get(note->type);
    if (t->hitCausesMiss) {   /* Hurt Note: apertar e o erro; some a cabeca e o sustain fica cinza */
        note->pressed = 1;
        note->missed = 1;
        ApplyMiss(note);
        return 0;
    }

    // Diferenca em tempo real: com Song speed a janela em segundos de musica escala junto.
    float diff = fabsf(note->time - songTime) / PlayStateAudio_Speed();
    PlayerRating rating;

    if (diff > 0.1503f) {
        score += 50;
        rating = PLAYER_RATING_SHIT;
    }
    else if (diff > 0.126f) {
        score += 100;
        rating = PLAYER_RATING_BAD;
    }
    else if (diff > 0.033f) {
        score += 200;
        rating = PLAYER_RATING_GOOD;
    }
    else {
        score += 350;
        rating = PLAYER_RATING_SICK;
    }

    PlayStatePlayerInput_CountHit(rating);
    PlayStateHealth_AddForSide(isfinite(t->hitHealth) ? t->hitHealth : HEALTH_GAIN_HIT, (char)note->mustHit);
    if (t->hitKills) PlayStateHealth_Kill();
    note->pressed = 1;
    events.hit(note, rating);
    return 1;
}

void PlayStatePlayerInput_MissNote(Note* note) {
    if (gameOptions.botplay) return; // BOTPLAY NUNCA DISPARA MISS

    note->missed = 1;
    ApplyMiss(note);
}

static void GhostMiss(int slot, int lane) {
    if (gameOptions.botplay) return; // BOTPLAY NUNCA DISPARA MISS
    if (lane < 0 || lane > 3) return;

    PlayStateHealth_AddForSide(-HEALTH_LOSS_MISS, PlayStatePlayerInput_SlotSideBf(slot));
    if (PlayStateChangers_Instakill()) PlayStateHealth_Kill();
    misses++;
    notesPlayed++;
    if (PlayStatePlayerInput_SlotSideBf(slot)) events.miss(lane, NULL);
}

/* Input de um jogador (slot): teclas dele e so as notas do lado dele. */
static void UpdateSlot(int slot, float songTime, PlayStatePlayerKeys* keys) {
    Note* notes = PlayStateNoteSpawn_Notes();
    const size_t noteCount = PlayStateNoteSpawn_Count();
    const size_t firstNote = PlayStateNoteSpawn_First();

    char* pressed = keys->pressed;
    int* keyPressed = keys->keyPressed;
    char* keyDown = keys->keyDown;

    char anyPressed = 0;
    for (int i = 0; i < 4; i++) {
        pressed[i] = 0;
        keyPressed[i] = PlayStatePlayerInput_Lane(slot, i, 0);
        keyDown[i] = PlayStatePlayerInput_Lane(slot, i, 1);
        if (keyPressed[i])
            anyPressed = 1;
    }

    if (!anyPressed) return;

    // Uma varredura guarda a nota acertavel de cada lane: a primeira, mas nota normal ganha de
    // lowPriority (Hurt Note) na mesma janela, como o sortHitNotes da Psych.
    Note* candidate[4] = {NULL, NULL, NULL, NULL};
    char settled[4] = {0, 0, 0, 0};
    char anyHittable = 0;
    for (size_t i = firstNote; i < noteCount; i++) {
        Note* n = notes + i;
        if (PlayStatePlayerInput_Owner(n) != slot || n->missed || n->pressed || n->skipped)
            continue;
        if (Note_TooEarly(n, songTime))
            break;
        if (n->id < 0 || n->id > 3 || settled[n->id] || !Note_CanBeHit(n, songTime))
            continue;
        const char low = NoteTypes_Get(n->type)->lowPriority;
        if (candidate[n->id] == NULL || !low) candidate[n->id] = n;
        if (!low) settled[n->id] = 1;
        anyHittable = 1;
    }

    if (gameOptions.ghost == 1) {
        if (anyHittable) {
            for (int i = 0; i < 4; i++) {
                if (keyPressed[i] && !candidate[i]) {
                    keyPressed[i] = 0;
                    keyDown[i] = 0;
                }
            }
        }

        for (int i = 0; i < 4; i++)
            if (keyPressed[i] && candidate[i])
                pressed[i] = HitNote(candidate[i], songTime);
        return;
    }

    char used[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; i++) {
        if (keyPressed[i] && candidate[i]) {
            used[i] = 1;
            pressed[i] = HitNote(candidate[i], songTime);
        }
    }

    if (gameOptions.ghost == 2) {
        for (int i = 0; i < 4; i++) {
            if (keyPressed[i] && !used[i])
                GhostMiss(slot, i);
        }
    }
}

char PlayStatePlayerInput_Update(float songTime, PlayStatePlayerKeys keys[2]) {
    // SE BOTPLAY ESTIVER ATIVO: O acerto agora ocorre diretamente no receptor (em PlayState_Draw)
    // exatamente como o oponente, deixando as notas 100% visíveis e imunes a morte!
    // Vida do botplay nao e tocada aqui: fica no 0.5 do Reset (sem drain) ou so cai com o drain, que nunca mata.
    if (gameOptions.botplay)
        return 0;

    const int slots = PlayStatePlayerInput_Slots();
    for (int slot = 0; slot < slots; slot++)
        UpdateSlot(slot, songTime, &keys[slot]);
    return 1;
}
