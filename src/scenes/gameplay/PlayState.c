/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl outd day30 of10 2026 */
/*
 * PlayState.c - coordenador da gameplay.
 * Cada parte pesada vive em um modulo gameplay/PlayState*.c. Aqui ficam o estado da cena,
 * a ordem de carregamento, o fluxo (saida, fim da musica) e a ligacao entre os modulos
 * por callbacks. Batida, popup de rating e personagens tem modulo proprio.
 */
#include "scenes/api/FontLoader.h"
#include "scenes/api/NoteSkinCache.h"
#include "scenes/gameplay/PlayState.h"
#include "scenes/modding/charteditor/ChartEditor.h"
#include "scenes/menu/freeplay/Freeplay.h"
#include "scenes/menu/storymode/StoryMode.h"
#include "logic/notes/Note.h"
#include "data/song/Song.h"
#include "scenes/gameplay/stage/PlayStateStage.h"
#include "scenes/gameplay/HUD/PlayStateHealth.h"
#include "scenes/gameplay/audio/PlayStateAudio.h"
#include "scenes/gameplay/HUD/PlayStateText.h"
#include "scenes/gameplay/HUD/PlayStateChartInfo.h"
#include "scenes/gameplay/notes/PlayStateNoteSpawn.h"
#include "scenes/gameplay/notes/PlayStatePlayerInput.h"
#include "scenes/gameplay/visual/PlayStateCamera.h"
#include "scenes/gameplay/notes/PlayStateStrums.h"
#include "scenes/gameplay/flow/PlayStatePause.h"
#include "scenes/gameplay/flow/PlayStateChangers.h"
#include "scenes/gameplay/flow/PlayStateDeath.h"
#include "scenes/gameplay/flow/PlayStateIntro.h"
#include "scenes/gameplay/characters/PlayStateBeat.h"
#include "scenes/gameplay/characters/PlayStateAnimations.h"
#include "scenes/gameplay/HUD/PlayStateRatingPopups.h"
#include "scenes/gameplay/visual/PlayStateNoteSplash.h"
#include "scenes/gameplay/visual/PlayStateHoldCover.h"
#include "logic/notes/NoteTypes.h"
#include "scenes/gameplay/events/PlayStateEventsInGameplay.h"
#include "scenes/gameplay/characters/PlayStateExtraChars.h"
#include "scenes/gameplay/script/PlayStateLua.h"
#include "core/Log.h"
#include "core/ModPath.h"
#include "data/dialogue/Dialogue.h"
#include "logic/dialogue/DialogueBox.h"
#include "scenes/Transition.h"
#include "rendering/cpu/ImagePrefetch.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "Game.h"
#include "GameData.h"
#include "data/week/Week.h"
#include "rlgl.h"

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f
#define PAUSE_SEEK_SECS 5.0   /* passo das setas na opcao Skip time da pausa */

/* ------------------------------------------------------------------ */
/* Estado                                                             */
/* ------------------------------------------------------------------ */

// cena
static char songDir[256];
static char returnToEditor, returnToWeek, diffSuf[16], overrideP2[SONG_NAME_MAX];
static char restarted;
static float lastAppliedMusicVolume = -1.0f;
static PlayStateTestMode testMode = PLAYSTATE_TEST_FULL;  // so o test play do chart editor muda isto

// musica (a batida e o tempo ficam em PlayStateBeat)
static Song song;

// dialogo da Psych antes da contagem (dialogue.json da musica)
static char dialogueOn;
static char dialogueLua;   /* aberto por startDialogue de script: no fim o Lua segue (contagem ou fim) */
static int dialogueLine;   /* fala atual (onNextDialogue) */
static DialogueFile dialogueFile;

// cenario
static PlayStateStage stage;

// vida: taxas por evento, decididas uma vez por cena (ver ConfigureHealthRates)
static char luaDeadSent; // onGameOver ja chamado nesta tentativa
static float oppDrain;   // perda por nota do oponente (0 = drain desligado)
static float botGain;    // ganho por nota do botplay (0 = desligado)

// Foto da cena para a pausa: mundo + HUD desenhados uma vez (ao abrir e depois de seek).
// Pausado, o Draw so cola a foto e desenha o menu; o loop pula o draw quando nada muda.
static RenderTexture2D pauseShot;
static char pauseShotOk;

static float NoteVelocity(void) {
    return PlayStateStrums_IsDown() ? 450.0f : -450.0f;   /* Arrow flip inverte */
}

static PlayStateNoteView NoteView(void) {
    return (PlayStateNoteView) {
        .time = PlayStateBeat_Time(),
        .songSpeed = PlayStateChangers_SongSpeed(song.speed, PlayStateEvents_ScrollMult()),   // Scroll Type/Speed + Change Scroll Speed
        .scrollVelocity = NoteVelocity(),
        .paused = PlayStatePause_IsPaused(),
        .dadStrums = PlayStateStrums_Dad(),
        .bfStrums = PlayStateStrums_Bf(),
    };
}

static const char* OpponentName(void) {
    return overrideP2[0] != 0 ? overrideP2 : song.player2;
}

/* ------------------------------------------------------------------ */
/* Eventos (chamados pelos modulos NoteSpawn e PlayerInput)            */
/* Os que so mexem em animacao ou popup vao direto para o modulo dono. */
/* ------------------------------------------------------------------ */

/* health_drain/shake_screen do personagem que cantou (JS Engine). parts = pedacos de nota (1 na cabeca;
   no hold, fracao de step deste frame: a Psych drena/treme a cada pedaco do sustain). Vida da Psych = 2x. */
static void CharHitFx_Apply(const Character* c, char drain, float parts) {
    const CharHitFx* fx = &c->hitFx;
    if (drain && fx->healthDrain && oppDrain <= 0.0f) {   /* opcao de drain ligada ja drena */
        const float floor = (fx->drainFloor != 0.0f ? fx->drainFloor : 0.1f) * 0.5f;
        if (PlayStateHealth_Get() > floor)
            PlayStateHealth_Drain((fx->drainAmount != 0.0f ? fx->drainAmount : 0.023f) * 0.5f * parts);
    }
    if (fx->shakeScreen && fx->shakeIntensity > 0.0f) {
        const float secs = fx->shakeDuration / PlayStateAudio_Speed();
        PlayStateCamera_Shake(0, fx->shakeIntensity, secs);
        PlayStateCamera_Shake(1, fx->shakeIntensity * 0.5f, secs);
    }
}

static float HoldParts(void) {
    const double step = PlayStateBeat_StepCrochet();
    return step > 0.0 ? (float)(RayGame_DeltaTime() * PlayStateAudio_Speed() / step) : 0.0f;
}

static void Event_OpponentHit(Note* note) {
    if (oppDrain > 0.0f)
        PlayStateHealth_Drain(oppDrain);   // drain nunca mata: para em 0
    CharHitFx_Apply(PlayStateAnimations_Dad(), 1, 1.0f);
    PlayStateAnimations_OpponentHit(note);
    PlayStateStrums_ConfirmDad(note->id);
    PlayStateLua_NoteHit(note);
}

/* Acerto automatico do lado do BF (botplay, ou a IA no Play as oponente). */
static void Event_BotHit(Note* note) {
    if (gameOptions.botplay) {
        PlayStatePlayerInput_AddScore(350); // sick fixo no botplay
        PlayStatePlayerInput_CountHit(PLAYER_RATING_SICK);
        if (botGain > 0.0f)
            PlayStateHealth_Add(botGain);
    }
    else if (oppDrain > 0.0f)
        PlayStateHealth_Drain(oppDrain);    // a IA do BF acertando desconta a vida, como o oponente
    CharHitFx_Apply(PlayStateAnimations_Bf(), !gameOptions.botplay, 1.0f);
    PlayStateAnimations_BotHit(note);
    PlayStateStrums_ConfirmBf(note->id);
    PlayStateLua_NoteHit(note);
    if (!NoteTypes_Get(note->type)->noSplash)
        PlayStateNoteSplash_Spawn(note->id, 1);
}

/* Note Style Vanilla: cover no receptor do lado da nota; estouro final so no lado de quem joga (ou do botplay). */
static void HoldCover(const Note* note) {
    if (NoteTypes_Get(note->type)->noSplash) return;
    const char burst = PlayStatePlayerInput_Owner(note) >= 0 || (gameOptions.botplay && note->mustHit);
    PlayStateHoldCover_Hold(note->id, (char)note->mustHit, note->time + note->length, burst);
}

static void Event_OpponentHold(const Note* note) {
    CharHitFx_Apply(PlayStateAnimations_Dad(), 1, HoldParts());
    PlayStateAnimations_OpponentHold(note);
    HoldCover(note);
}

static void Event_BotHold(const Note* note) {
    CharHitFx_Apply(PlayStateAnimations_Bf(), !gameOptions.botplay, HoldParts());
    PlayStateAnimations_BotHold(note);
    HoldCover(note);
}

static void Event_PlayerHold(const Note* note) {
    PlayStateHealth_AddForSide(0.04f * RayGame_DeltaTime(), (char)note->mustHit);
    CharHitFx_Apply(note->mustHit ? PlayStateAnimations_Bf() : PlayStateAnimations_Dad(), 0, 0.0f);
    if (note->mustHit) PlayStateAnimations_PlayerHold(note);
    else PlayStateAnimations_OpponentHold(note);   // jogador no lado do oponente (Co-Op ou Play as)
    HoldCover(note);
}

static void Event_PlayerHit(Note* note, PlayerRating rating) {
    PlayStateRatingPopups_Show(rating);
    PlayStateText_Bump();
    CharHitFx_Apply(note->mustHit ? PlayStateAnimations_Bf() : PlayStateAnimations_Dad(), 0, 0.0f);
    if (note->mustHit) PlayStateAnimations_PlayerHit(note);
    else PlayStateAnimations_OpponentHit(note);
    if (!NoteTypes_Get(note->type)->noSplash)
        PlayStateNoteSplash_Spawn(note->id, note->mustHit);   // splash no receptor do lado que acertou
    PlayStateLua_NoteHit(note);
}

static void Event_PlayerMiss(int lane, const Note* note) {
    PlayStateAnimations_PlayerMiss(lane, note);
    PlayStateLua_NoteMiss(lane, note);
}

static void SetupEvents(void) {
    static const PlayStateNoteEvents noteEvents = {
        .opponentHit = Event_OpponentHit,
        .botHit = Event_BotHit,
        .opponentHold = Event_OpponentHold,
        .botHold = Event_BotHold,
        .playerHold = Event_PlayerHold,
        .miss = PlayStatePlayerInput_MissNote,
    };
    static const PlayStatePlayerInputEvents inputEvents = {
        .hit = Event_PlayerHit,
        .miss = Event_PlayerMiss,
    };

    PlayStateNoteSpawn_SetEvents(&noteEvents);
    PlayStatePlayerInput_SetEvents(&inputEvents);
}

/* ------------------------------------------------------------------ */
/* Volume                                                              */
/* ------------------------------------------------------------------ */

// Propaga o volume global (Game.c) para todas as faixas; so age quando o valor muda.
static void ApplyMusicVolume(void) {
    const float volume = RayGame_MusicVolumeLevel();

    if (volume == lastAppliedMusicVolume)
        return;

    lastAppliedMusicVolume = volume;

    PlayStateAudio_SetVolume(volume);
    PlayStateDeath_SetVolume(volume);
    PlayStateAnimations_SetHitVolume(volume);
}

/* ------------------------------------------------------------------ */
/* Create                                                              */
/* ------------------------------------------------------------------ */

// Le as opcoes de drain/ganho uma vez por cena, em vez de a cada nota acertada.
static void ConfigureHealthRates(void) {
    const char drainOpp = gameOptions.botplay ? gameOptions.healthDrainBotplay : gameOptions.healthDrainPlay;
    oppDrain = drainOpp ? HEALTH_DRAIN_OPP : 0.0f;
    botGain = gameOptions.healthDrainBotplay ? HEALTH_GAIN_HIT : 0.0f;
}

static void ResetState(void) {
    ConfigureHealthRates();
    lastAppliedMusicVolume = -1.0f;
    luaDeadSent = 0;

    PlayStatePlayerInput_Reset();
    PlayStateText_Reset();
    PlayStateAudio_Reset();
    PlayStateHealth_Reset();
    PlayStateCamera_Reset(PlayStateAnimations_Dad());
    PlayStateRatingPopups_Reset();
    PlayStateNoteSplash_Reset();
    PlayStateHoldCover_Reset();
    PlayStatePause_Reset();
    PlayStateDeath_Reset();
}

// Posicao inicial da camera: o oponente (ja carregado).
static Vector2 DadPosition(void) {
    return PlayStateAnimations_Dad()->object.position;
}

// Restart: reaproveita tudo que ja esta carregado.
static void Restart(void) {
    PlayStateAnimations_Restart();
    PlayStateNoteSpawn_Reset();

    PlayStateAudio_Load(songDir);
    PlayStateAudio_StartPaused();

    PlayStateBeat_Start(&song);
    PlayStateEvents_Reset();
    PlayStateLua_Restart();
    if (PlayStateLua_SkipCountdown()) PlayStateBeat_SkipCountdown();

    const Vector2 dad = DadPosition();
    PlayStateCamera_SetPosition(dad.x + SCREEN_W / 2, dad.y + SCREEN_H / 2);

    PlayStateIntro_Restart();
    restarted = 0;
}

// Janela de acerto por dificuldade, em tempo real: vezes a Song speed (em segundos de musica).
static void ApplyNoteWindow(void) {
    float window = 0.200f;
    if (strcmp(diffSuf, "easy") == 0) window = 0.240f;
    else if (strcmp(diffSuf, "hard") == 0) window = 0.180f;
    Note_SetWindow(window * PlayStateAudio_Speed());
}

static void LoadSong(void) {
    if (diffSuf[0] != 0)
        Song_LoadSongFromDirDiff(&song, songDir, diffSuf, gameOptions.streamingJsonParse);
    else
        Song_LoadSongFromDir(&song, songDir, gameOptions.streamingJsonParse);

    ApplyNoteWindow();
}

// Logo depois do chart (que diz quais personagens/stage): decodifica os PNG em threads de fundo
// (a parte lenta) enquanto sons etc. carregam. Os Load abaixo so enviam a imagem pronta para a GPU.
static void PrefetchAssets(void) {
    PlayStateAnimations_Prefetch(&song, songDir, OpponentName()); // personagens primeiro (PNGs maiores)
    PlayStateStage_Prefetch(song.stage, songDir);
    PlayStateEvents_ForEachCharChange(PlayStateAnimations_PrefetchCharacter); // alvos de Change Character
}

// Sons comuns (acerto, erro, contagem, morte) ficam carregados entre as musicas.
static char commonSoundsLoaded;

static void LoadSounds(void) {
    if (commonSoundsLoaded) return;
    commonSoundsLoaded = 1;

    PlayStateAnimations_LoadSounds();
    PlayStateIntro_LoadSounds();
    PlayStateDeath_LoadSounds();
}

// Medicao do carregamento: cada etapa soma o tempo desde a anterior; o resumo sai no log.
static double loadLast;
static double loadTexStart;
static char loadReport[400];
static int loadLen;

static void LoadMark_Begin(void) {
    loadLast = GetTime();
    loadTexStart = Render_TextureTime();

    // Nome da musica = ultima pasta de songDir (para comparar os logs).
    const char* name = songDir;
    size_t n = strlen(songDir);
    while (n > 0 && (songDir[n - 1] == '/' || songDir[n - 1] == '\\')) n--;
    for (size_t i = 0; i < n; i++)
        if (songDir[i] == '/' || songDir[i] == '\\') name = songDir + i + 1;
    n -= (size_t)(name - songDir);
    loadLen = snprintf(loadReport, sizeof(loadReport), "LOAD [%.*s]", (int)n, name);
}

static void LoadMark(const char* step) {
    double now = GetTime();
    if (loadLen > 0 && loadLen < (int)sizeof(loadReport))
        loadLen += snprintf(loadReport + loadLen, sizeof(loadReport) - (size_t)loadLen, " %s: %.1f ms,", step, (now - loadLast) * 1000.0);
    loadLast = now;
}

static void LoadMark_End(double start) {
    char tail[96];
    snprintf(tail, sizeof(tail), " (textures on main thread: %.1f ms) total: %.1f ms",
             (Render_TextureTime() - loadTexStart) * 1000.0, (GetTime() - start) * 1000.0);
    if (loadLen > 0 && loadLen + (int)strlen(tail) < (int)sizeof(loadReport))
        memcpy(loadReport + loadLen, tail, strlen(tail) + 1);
    Log_Info(loadReport);
}

// Psych (script padrao): dialogue.json so no Story Mode e so na primeira vez (o restart pula).
static void StartDialogue(void) {
    dialogueOn = 0;
    dialogueLua = 0;
    dialogueLine = 0;
    if (!returnToWeek || testMode != PLAYSTATE_TEST_FULL || PlayStateLua_ScriptDialogue()) return;

    char path[512];
    if (!Dialogue_FindForSong(songDir, path, sizeof(path)) || !Dialogue_Load(path, &dialogueFile) ||
        dialogueFile.count == 0)
        return;

    char root[512];
    DialogueBox_Begin(ModPath_Root(songDir, root, sizeof(root)) ? root : NULL);
    DialogueBox_Start(&dialogueFile);
    dialogueOn = 1;
}

/* startDialogue('dialogue', musica) de script (a musica fica com o Lua). */
static char OpenLuaDialogue(const char* path) {
    if (dialogueOn) return 1;
    if (!Dialogue_Load(path, &dialogueFile) || dialogueFile.count == 0) return 0;
    char root[512];
    DialogueBox_Begin(ModPath_Root(songDir, root, sizeof(root)) ? root : NULL);
    DialogueBox_Start(&dialogueFile);
    dialogueOn = 1;
    dialogueLua = 1;
    dialogueLine = 0;
    return 1;
}

static void PlayState_Create([[maybe_unused]] RayScene* scene) {
    ResetState();

    if (restarted) {
        Restart();
        return;
    }

    const double loadStart = GetTime();
    PlayStateAudio_SetSpeed(1.0f); // musica nova comeca em 1x (o restart mantem a Song speed)
    PlayStateHealth_SetMult(HEALTH_MULT_GAIN, 1.0f);   // idem para os multiplicadores de vida
    PlayStateHealth_SetMult(HEALTH_MULT_LOSS, 1.0f);
    PlayStateHealth_SetMult(HEALTH_MULT_DRAIN, 1.0f);
    PlayStateChangers_Reset();                         // e Scroll Type/Speed, Instakill
    LoadMark_Begin();
    Log_WarnClear();
    // Botplay nunca morre (com ou sem drain): a vida so cai ate 0.
    PlayStateHealth_Init(SCROLL_IS_DOWN(gameOptions.scroll), !gameOptions.botplay && !gameOptions.coopOn); /* Co-Op: imortal */
    PlayStateText_Init(songDir);

    PlayStateNoteSpawn_Init();
    SetupEvents();
    LoadMark("init");

    LoadSong();
    PlayStatePause_SetInfo(songDir, diffSuf);
    PlayStateEvents_Load(songDir, diffSuf);
    // Skin de notas desta musica (vazia = padrao). Sempre definida, para nao herdar a da anterior.
    // noteSkin (nosso) tem prioridade; senao o arrowSkin do Psych ("@" = imagem em images/).
    char skinName[SONG_NAME_MAX + 2] = "";
    if (song.noteSkin[0] != 0)
        snprintf(skinName, sizeof(skinName), "%s", song.noteSkin);
    else if (song.arrowSkin[0] != 0)
        snprintf(skinName, sizeof(skinName), "@%s", song.arrowSkin);
    Note_SetCurrentSkin(skinName[0] != 0 ? Cache_GetNoteSkinPtr(skinName, songDir) : NULL);
    Note_SetRgbDisabled(song.disableNoteRGB);   // Psych 0.7: skin mascara sem a paleta RGB
    PlayStateNoteSpawn_LoadTypes(songDir);   // custom_notetypes + textura de cada tipo (Hurt Note...)
    PlayStateStrums_Load();   // depois da skin: os receptores usam as animacoes dela
    LoadMark("chart");
    PrefetchAssets();
    LoadSounds();               // roda enquanto o prefetch decodifica
    LoadMark("sounds");
    PlayStateAnimations_Load(&song, OpponentName());
    PlayStateEvents_ForEachCharChange(PlayStateAnimations_PreloadCharacter); // troca sem disco
    LoadMark("characters");

    // Scripts Lua (VM so se houver): o stage .lua roda la, aqui o stage le so o .json.
    PlayStateLua_SetStory(returnToWeek && testMode == PLAYSTATE_TEST_FULL, 0);
    PlayStateLua_SetDialogueHook(OpenLuaDialogue);
    PlayStateStage_SetScriptOwned(PlayStateLua_Load(&song, songDir, song.stage));
    PlayStateStage_Load(&stage, song.stage, songDir,
                        PlayStateAnimations_Gf(), PlayStateAnimations_Dad(), PlayStateAnimations_Bf());
    PlayStateStage_SetScriptOwned(0);
    if (stage.hideGirlfriend)
        PlayStateAnimations_HideGirlfriend();
    LoadMark("stage");

    PlayStateAudio_Load(songDir);
    LoadMark("song audio");
    PlayStateChartInfo_Load(&song);   // antes do NoteSpawn: ele assume o stream
    PlayStateNoteSpawn_Load(&song);
    Song_ReleaseNotes(&song);   /* as notas agora vivem no array da gameplay */
    PlayStateAudio_StartPaused();
    LoadMark("notes");

    PlayStateLua_Create();      // onCreate (custom_notetypes precisam das notas)
    PlayStateExtraChars_Load(songDir, PlayStateStage_BackCount(&stage) + PlayStateLua_WorldBackCount(),
                             PlayStateStage_FrontCount(&stage) + PlayStateLua_WorldFrontCount(),
                             PlayStateEvents_LuaBackSprites());   // scripts da musica (modelo ItsCapp)
    PlayStateEvents_WarnMissingExtraChars();
    PlayStateEvents_WarnUnsupported();
    ImagePrefetch_Clear();      // descarta o que ninguem usou
    LoadMark("scripts");

    PlayStateNoteSplash_Load();
    PlayStateHoldCover_Load();
    PlayStateBeat_Start(&song);
    const Vector2 dad = DadPosition();
    PlayStateCamera_SetPosition(dad.x, dad.y);

    PlayStateIntro_LoadUi(PlayStateRatingPopups_LoadUi());
    StartDialogue();
    LoadMark("ui");

    PlayStateCamera_SetGameZoom(stage.defaultCameraZoom);
    PlayStateCamera_SetSpeed(stage.cameraSpeed);
    PlayStateLua_CreatePost();
    if (PlayStateLua_SkipCountdown()) PlayStateBeat_SkipCountdown();

    // Aquece os streams de audio antes do primeiro frame.
    ClearBackground(BLACK);
    for (int i = 0; i < 10; i++)
        PlayStateAudio_UpdateStreams();
    LoadMark("warmup");
    LoadMark_End(loadStart);
}

/* ------------------------------------------------------------------ */
/* Saida de cena                                                       */
/* ------------------------------------------------------------------ */

// Volta ao Chart Editor (nao ao menu): o editor tem o proprio som, a musica do menu nao toca.
static char LeavesToEditor(char allowEditor) {
    return !returnToWeek && allowEditor && returnToEditor;
}

// Volta para a tela de origem: semana > editor (se permitido) > freeplay.
static void LeaveGameplay(char allowEditor) {
    if (returnToWeek) {
        StoryMode_SetScene();
    } else if (allowEditor && returnToEditor) {
        ChartEditor_SetSongDir(songDir);
        ChartEditor_SetScene();
    } else {
        Freeplay_SetScene();
    }
}

// Fim da musica na semana: soma o score e segue para a proxima ou encerra.
static void FinishWeekSong(void) {
    WeekRun_AddScore(PlayStatePlayerInput_Score());

    if (WeekRun_Advance()) {
        PlayState_SetSongDir(WeekRun_Dir());
        PlayState_SetReturnWeek(1);
        PlayState_SetCharsOverride(WeekRun_Char());
        PlayState_SetDiff(WeekRun_DiffSuffix());
        PlayState_SetScene();
    } else {
        WeekRun_Finish();
        StoryMode_SetScene();
    }
}

/* ------------------------------------------------------------------ */
/* Update                                                              */
/* ------------------------------------------------------------------ */

// Seek pedido pela pausa (Skip time). Nao age na contagem nem sem musica; limita a [0, duracao).
static void SeekBy(double deltaSecs) {
    const float length = PlayStateAudio_Length();
    if (PlayStateBeat_InCountdown() || length <= 0.0f) return;

    double target = PlayStateBeat_Time() + deltaSecs;
    if (target < 0.0) target = 0.0;
    if (target > (double)length - 0.05) target = (double)length - 0.05;

    PlayStateAudio_SeekTo(target);            // inst e vozes; mantem a pausa
    PlayStateBeat_SeekTo(target);             // passo, secao, bpm e camera
    PlayStateEvents_SeekTo(target);           // eventos (fades) do events.json
    PlayStateNoteSpawn_SeekTo((float)target); // notas: anteriores resolvidas sem score
}

// Saindo da gameplay: na semana a musica do menu continua pausada entre as musicas (e na tela da semana).
static void ResumeMenuMusic(void) {
    if (!LeavesToEditor(1) && !returnToWeek) {
        RayGame_ResetMusic();
        RayGame_ToggleMusic(1);
    }
}

// loadSong(nome, dificuldade) de script: outra musica da mesma pasta (nome ou formatado como a Psych).
static char LoadLuaSong(void) {
    char name[128], dir[512];
    const int diff = PlayStateLua_TakeLoadSong(name, sizeof(name));
    if (name[0] == 0 || strstr(name, "..") != NULL) return 0;
    char parent[512];
    snprintf(parent, sizeof(parent), "%s", songDir);
    for (size_t n = strlen(parent); n > 0 && (parent[n - 1] == '/' || parent[n - 1] == '\\'); --n)
        parent[n - 1] = 0;
    char* slash = strrchr(parent, '/');
    char* bslash = strrchr(parent, '\\');
    if (bslash != NULL && (slash == NULL || bslash > slash)) slash = bslash;
    if (slash == NULL) return 0;
    *slash = 0;
    snprintf(dir, sizeof(dir), "%s/%s", parent, name);
    if (!DirectoryExists(dir)) {   // Paths.formatToSongPath: minusculas, espaco vira '-'
        for (char* c = name; *c; c++) *c = *c == ' ' ? '-' : (char)tolower((unsigned char)*c);
        snprintf(dir, sizeof(dir), "%s/%s", parent, name);
        if (!DirectoryExists(dir)) {
            Log_WarnF("Lua loadSong: musica nao encontrada: %s", name);
            return 0;
        }
    }
    PlayState_SetSongDirKeep(dir);
    if (diff >= 0) PlayState_SetDiff(diff == 0 ? "easy" : diff == 2 ? "hard" : "");
    overrideP2[0] = 0;
    PlayState_SetScene();
    return 1;
}

// Retorna 1 se a cena mudou (fim da musica).
static char UpdateSong(void) {
    PlayStateAudio_Update();

    PlayStateBeat_Update();
    PlayStateEvents_Update(PlayStateBeat_Time());

    const int luaReq = PlayStateLua_TakeRequest();   // endSong/restartSong/exitSong de script
    if (luaReq == PLAYSTATE_LUA_REQ_RESTART) {
        restarted = 1;
        PlayState_SetScene();
        return 1;
    }
    if (luaReq == PLAYSTATE_LUA_REQ_LOADSONG && LoadLuaSong())
        return 1;
    if (luaReq == PLAYSTATE_LUA_REQ_EXIT) {
        ResumeMenuMusic();
        LeaveGameplay(1);
        return 1;
    }
    // onEndSong com Function_Stop segura aqui (musica parada) ate o script liberar.
    if ((!PlayStateAudio_IsPlaying() || luaReq == PLAYSTATE_LUA_REQ_END) && PlayStateLua_EndSong()) {
        ResumeMenuMusic();
        if (returnToWeek)
            FinishWeekSong();
        else
            LeaveGameplay(1);
        return 1;
    }

    PlayStateLua_Keys(1, NULL);   // onKeyPressPre/onKeyReleasePre (so se algum script define)
    PlayStatePlayerKeys keys[2] = {{{0}}};   // botplay nao preenche: fica zerado e o monitor apaga
    if (PlayStatePlayerInput_Update(PlayStateBeat_Time(), keys)) {
        for (int slot = 0; slot < PlayStatePlayerInput_Slots(); slot++)
            PlayStateStrums_ApplyInput(&keys[slot], PlayStatePlayerInput_SlotSideBf(slot));
    }
    PlayStateStrums_UpdateGlow(keys);
    PlayStateLua_Keys(0, keys[0].pressed);   // onGhostTap/onKeyPress/onKeyRelease

    // Hits automaticos, hold e miss das notas (antes ficava no Draw).
    const PlayStateNoteView view = NoteView();
    PlayStateNoteSpawn_Update(&view);
    PlayStateHoldCover_Update(view.time, view.paused);

    return 0;
}

static void DrawScene(float dt);

// Desenha a cena (sem a pausa) na foto. Roda no Update: aqui ainda nao ha render target ativo.
static void CapturePauseShot(void) {
    if (pauseShot.id == 0) pauseShot = LoadRenderTexture((int)SCREEN_W, (int)SCREEN_H);
    pauseShotOk = IsRenderTextureValid(pauseShot);
    if (!pauseShotOk) return; // sem RT: o Draw desenha a cena inteira (caminho antigo)

    BeginTextureMode(pauseShot);
    DrawScene(0.0f); // dt 0: splash e popups nao andam
    EndTextureMode();
}

static void OpenPause(void) {
    PlayStatePause_Open();
    CapturePauseShot();
}

// Input da pausa. Retorna 1 se a cena mudou.
static char UpdatePause(float dt) {
    const PlayStatePauseAction action = PlayStatePause_Update(dt);
    switch (action) {
        case PLAYSTATE_PAUSE_RESTART:
            restarted = 1;
            PlayState_SetScene();
            return 1;
        case PLAYSTATE_PAUSE_EXIT:
            ResumeMenuMusic();
            LeaveGameplay(1);
            return 1;
        case PLAYSTATE_PAUSE_SEEK_BACK:
        case PLAYSTATE_PAUSE_SEEK_FORWARD:
            SeekBy(action == PLAYSTATE_PAUSE_SEEK_BACK ? -PAUSE_SEEK_SECS : PAUSE_SEEK_SECS);
            CapturePauseShot(); // notas e camera mudaram
            return 0;
        case PLAYSTATE_PAUSE_SPEED:
            ApplyNoteWindow(); // janela de acerto segue a velocidade
            return 0;
        case PLAYSTATE_PAUSE_SCROLL:
            CapturePauseShot(); // notas mudaram de lugar
            return 0;
        default:
            return 0;
    }
}

static void PlayState_Update(RayScene* scene) {
    const float dt = RayGame_DeltaTime();

    ApplyMusicVolume();

    // Textos do HUD rasterizam aqui (so os que mudaram). Nao pode ser no Draw: la a cena
    // ja esta dentro de render target (tela cheia) e o raster aninhado quebra o framebuffer.
    PlayStateText_Refresh(PlayStatePlayerInput_Score(), PlayStatePlayerInput_Misses(), PlayStatePlayerInput_Accuracy(),
                          (float)PlayStateBeat_Time(),
                          gameOptions.showScore, gameOptions.scorePosition);
    PlayStateChartInfo_Refresh((float)PlayStateBeat_Time());

    if (!IsWindowFocused()) {
        PlayStateAudio_Pause();
        return;
    }

    if (PlayStatePause_IsPaused()) {
        if (UpdatePause(dt)) return; // cena trocada: `scene` ja nao e desta tela
        if (PlayStatePause_TakeRedraw()) RayScene_RequestRedraw(scene);
        scene->staticWhenIdle = PlayStatePause_IsPaused(); // parado: so desenha quando o menu muda
        if (!scene->staticWhenIdle) {                       // Resume
            pauseShotOk = 0;
            PlayStateLua_Resume();
        }
        return;
    }

    if (PlayStateLua_SubstateFrozen()) {   // openCustomSubstate(nome, true): jogo parado, so o substate roda
        PlayStateAudio_Pause();
        PlayStateLua_SubstateUpdate(dt);
        return;
    }

    const char inDialogue = dialogueOn; // o Enter que fecha o dialogo nao abre a pausa
    if (PlayStateHealth_IsDead()) {
        const char wasRetrying = PlayStateDeath_Retrying();
        const PlayStateDeathAction action = PlayStateDeath_Update(dt, PlayStateAnimations_Bf());
        if (!wasRetrying && PlayStateDeath_Retrying()) PlayStateLua_GameOverConfirm(1);
        if (action == PLAYSTATE_DEATH_RESTART) {
            restarted = 1;
            PlayState_SetScene();
        }
        else if (action == PLAYSTATE_DEATH_LEAVE) {
            PlayStateLua_GameOverConfirm(0);
            LeaveGameplay(0);
        }
    }
    else if (dialogueOn) {
        const bool accept = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE);
        const bool back = IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE);
        const bool typing = !DialogueBox_TextDone();
        if (DialogueBox_Update(dt, accept, back)) {
            DialogueBox_End();
            dialogueOn = 0;
            if (dialogueLua) {
                dialogueLua = 0;
                PlayStateLua_DialogueDone();
            }
        } else if (accept && !back) {   // onSkipDialogue (texto completado) / onNextDialogue (proxima fala)
            if (typing) PlayStateLua_Dialogue(1, dialogueLine);
            else if (dialogueLine + 1 < dialogueFile.count) PlayStateLua_Dialogue(0, ++dialogueLine);
        }
    }
    else if (PlayStateLua_CountdownHeld()) {
        // onStartCountdown devolveu Function_Stop: so os scripts rodam (timers, startDialogue)
    }
    else if (PlayStateBeat_InCountdown()) {
        PlayStateBeat_Countdown(dt * PlayStateAudio_Speed()); // contagem no ritmo da musica
    }
    else if (UpdateSong()) {
        return;
    }

    if (!inDialogue && !PlayStateHealth_IsDead() && IsKeyPressed(KEY_ENTER) && PlayStateLua_Pause()) {
        OpenPause();
        scene->staticWhenIdle = true;
    }

    if (PlayStateHealth_IsDead()) {
        if (!luaDeadSent) PlayStateLua_GameOver();
        luaDeadSent = 1;
    } else {
        PlayStateLua_Update(dt);
    }
    PlayStateHealth_Update(dt);
    PlayStateCamera_Update(dt, stage.defaultCameraZoom);
    if (!PlayStateHealth_IsDead()) PlayStateLua_UpdatePost(dt);
}

/* ------------------------------------------------------------------ */
/* Draw                                                                */
/* ------------------------------------------------------------------ */

static void DrawWorld(float dt) {
    const char paused = PlayStatePause_IsPaused();
    if (!PlayStateEvents_WorldVisible()) {   // Set Property camGame.visible = false: so anima
        if (!paused) {
            PlayStateBeat_UpdateIdle(dt);
            PlayStateAnimations_Step();
        }
        return;
    }

    const char filtered = PlayStateLua_BeginWorldFilters();   // camGame.setFilters (runHaxeCode)
    PlayStateCamera_BeginGame();

    PlayStateExtraChars_Draw(EXTRA_SLOT_BEHIND_STAGE, NULL);
    PlayStateStage_DrawBack(&stage, paused);
    PlayStateLua_DrawWorld(0);

    if (!paused) {
        PlayStateBeat_UpdateIdle(dt);
        PlayStateAnimations_Step();
    }

    const int bnw = PlayStateEvents_BnwMode();   // BnW bg: tela solida atras dos personagens
    if (bnw != 0) {
        Render_StopCamera();
        DrawRectangle(0, 0, RayGame_CanvasWidth(), RayGame_CanvasHeight(), bnw == 1 ? WHITE : BLACK);
        PlayStateCamera_BeginGame();
    }

    PlayStateAnimations_Draw();

    PlayStateStage_DrawFront(&stage, paused);
    PlayStateLua_DrawWorld(3);
    PlayStateExtraChars_Draw(EXTRA_SLOT_FRONT, NULL);

    Render_StopCamera();
    if (filtered) PlayStateLua_EndWorldFilters();
}

/* Nome do jogador no Co-Op (vazio = "Player N"). */
static void CoopName(int slot, char* out, size_t size) {
    if (gameOptions.coopName[slot][0] != 0) (void)snprintf(out, size, "%s", gameOptions.coopName[slot]);
    else (void)snprintf(out, size, "Player %d", slot + 1);
}

static void DrawHud(float dt) {
    if (dialogueOn || PlayStateLua_CountdownHeld()) { // Psych: receptores so aparecem na contagem
        PlayStateHealth_Draw(PlayStateAnimations_Dad()->icon, PlayStateAnimations_Bf()->icon);
        PlayStateText_Draw(gameOptions.showScore, gameOptions.scorePosition);
        return;
    }
    PlayStateStrums_FollowChars();   // Onc scroll: receptores em cima/embaixo dos personagens
    PlayStateStrums_DrawBackdrop();
    PlayStateStrums_Draw();
    if (gameOptions.coopOn) {
        char name[2][COOP_NAME_MAX];
        CoopName(0, name[0], sizeof(name[0]));
        CoopName(1, name[1], sizeof(name[1]));
        const int bfSlot = PlayStatePlayerInput_SlotSideBf(0) ? 0 : 1;   // jogador 1 ou 2 no lado do BF
        PlayStateStrums_DrawSideNames(name[bfSlot], name[1 - bfSlot]);
    }
    PlayStateNoteSplash_Draw(dt);

    const PlayStateNoteView view = NoteView();
    PlayStateNoteSpawn_Draw(&view);
    PlayStateHoldCover_Draw(dt);
    PlayStateStrums_DrawKeyMonitor();

    PlayStateHealth_Draw(PlayStateAnimations_Dad()->icon, PlayStateAnimations_Bf()->icon);
    PlayStateText_Draw(gameOptions.showScore, gameOptions.scorePosition);

    if (PlayStateBeat_InCountdown())
        PlayStateIntro_Draw();

    PlayStateRatingPopups_Draw(dt);

    // Marca d'agua fixa: sem movimento, escala pulsante ou fade.
    if (gameOptions.botplay)
        PlayStateText_DrawBotplayMark();
}

// Menu de pausa com o tempo atual e total (Skip time). Por cima da foto, sem camera.
static void DrawPause(void) {
    if (pauseShotOk) {
        // Copia sem blend: a foto ja tem o alfa final da cena (com blend o fundo escureceria duas vezes).
        rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM);
        DrawTextureRec(pauseShot.texture, (Rectangle) {0.0f, 0.0f, SCREEN_W, -SCREEN_H}, (Vector2) {0.0f, 0.0f}, WHITE);
        EndBlendMode();
    }
    const double now = PlayStateBeat_Time();
    PlayStatePause_Draw(LeavesToEditor(1), now > 0.0 ? (float)now : 0.0f, PlayStateAudio_Length());
}

// Modo "so receptores" (F6 no chart editor): fundo preto, so receptores e notas. Sem HUD/personagens.
static void DrawReceptorsOnly(void) {
    ClearBackground(BLACK);
    PlayStateCamera_BeginHUD();
    PlayStateStrums_Draw();
    const PlayStateNoteView view = NoteView();
    PlayStateNoteSpawn_Draw(&view);
    Render_StopCamera();
}

// Cena sem o menu de pausa (tambem usada para a foto da pausa).
static void DrawScene(float dt) {
    if (testMode == PLAYSTATE_TEST_RECEPTORS) {
        DrawReceptorsOnly();
        return;
    }

    ClearBackground(BLACK); // Psych: cor de fundo da camera e preta

    DrawWorld(dt);
    PlayStateLua_DrawCams(1);   // addCamera(nome, 1)

    const char hudFiltered = PlayStateLua_BeginHudFilters();   // camHUD.setFilters
    PlayStateCamera_BeginHUD();
    PlayStateEvents_DrawLetterbox(); // barras antes do HUD: notas ficam visiveis
    if (PlayStateEvents_HudVisible()) {   // Set Property camHUD.visible
        PlayStateLua_DrawHud(0);
        DrawHud(dt);
        PlayStateLua_DrawHud(1);
    }
    Render_StopCamera();
    if (hudFiltered) PlayStateLua_EndHudFilters();
    PlayStateLua_DrawCams(2);
    PlayStateEvents_Draw(); // camOther: fades cobrem a tela (HUD incluso), sem zoom/giro do HUD
    PlayStateLua_DrawOther();
    PlayStateLua_DrawCams(3);
    PlayStateChartInfo_Draw(); // debug: por cima de tudo
    if (dialogueOn) {
        PlayStateCamera_BeginHUD();
        DialogueBox_Draw();
        Render_StopCamera();
    }
}

static void PlayState_Draw([[maybe_unused]] RayScene* scene) {
    if (PlayStateHealth_IsDead()) {
        Character* bf = PlayStateAnimations_Bf();
        ClearBackground(BLACK);

        PlayStateCamera_BeginGame();
        AnimatedObject_UpdateFrame(&bf->object);
        Render_DrawAnimatedObject(&bf->object);
        Render_StopCamera();
        return;
    }

    if (PlayStatePause_IsPaused()) {
        if (!pauseShotOk) DrawScene(0.0f); // sem foto: cena inteira parada
        DrawPause();
    }
    else
        DrawScene(RayGame_DeltaTime());

    if (testMode != PLAYSTATE_TEST_RECEPTORS)
        Transition_Draw(); // veu de entrada vindo da loading (no-op depois)
}

/* ------------------------------------------------------------------ */
/* API publica (declarada no header de cada cena)                              */
/* ------------------------------------------------------------------ */

void PlayState_SetSongDir(const char* dir) {
    PlayState_SetSongDirKeep(dir);
    returnToEditor = 0;
    returnToWeek = 0;
    diffSuf[0] = 0;
    overrideP2[0] = 0;
    PlayState_SetTestMode(PLAYSTATE_TEST_FULL);
}

void PlayState_SetTestMode(PlayStateTestMode mode) {
    testMode = mode;
    switch (mode) {
        case PLAYSTATE_TEST_INST:       PlayStateAudio_SetMix(PSA_MIX_INST); break;
        case PLAYSTATE_TEST_VOCALS:     PlayStateAudio_SetMix(PSA_MIX_VOCALS); break;
        case PLAYSTATE_TEST_BF_VOCALS:  PlayStateAudio_SetMix(PSA_MIX_BF); break;
        case PLAYSTATE_TEST_OPP_VOCALS: PlayStateAudio_SetMix(PSA_MIX_OPP); break;
        case PLAYSTATE_TEST_FULL:
        case PLAYSTATE_TEST_RECEPTORS:
        default:                        PlayStateAudio_SetMix(PSA_MIX_FULL); break;
    }
}

void PlayState_SetSongDirKeep(const char* dir) {
    strncpy(songDir, dir, sizeof(songDir) - 1);
    songDir[sizeof(songDir) - 1] = 0;
}

void PlayState_SetReturnEditor(char on) {
    returnToEditor = on;
}

void PlayState_SetReturnWeek(char on) {
    returnToWeek = on;
}

void PlayState_SetDiff(const char* diff) {
    if (diff != NULL)
        strncpy(diffSuf, diff, sizeof(diffSuf) - 1);
    else
        diffSuf[0] = 0;
    diffSuf[sizeof(diffSuf) - 1] = 0;
}

void PlayState_SetCharsOverride(const char* p2) {
    if (p2 != NULL)
        strncpy(overrideP2, p2, sizeof(overrideP2) - 1);
    else
        overrideP2[0] = 0;
    overrideP2[sizeof(overrideP2) - 1] = 0;
}

/* ------------------------------------------------------------------ */
/* Destroy e registro da cena                                          */
/* ------------------------------------------------------------------ */

static void PlayState_Destroy([[maybe_unused]] RayScene* scene) {
    PlayStateAudio_Unload();
    pauseShotOk = 0;
    if (dialogueOn) {
        DialogueBox_End();
        dialogueOn = 0;
    }
    if (restarted) return; // restart reaproveita tudo

    if (pauseShot.id != 0) UnloadRenderTexture(pauseShot);
    pauseShot = (RenderTexture2D) {0};

    // Sons comuns e ui continuam carregados (reuso na proxima musica); so garante que nada toca.
    PlayStateDeath_Stop();

    PlayStateLua_Unload();      // antes das notas/personagens: onDestroy ainda le o estado
    PlayStateNoteSpawn_Unload();
    PlayStateChartInfo_Unload();
    PlayStateEvents_Unload();
    Song_Free(&song);

    PlayStateAnimations_Unload();
    PlayStateExtraChars_Unload();

    PlayStateStage_Unload(&stage);
    PlayStateText_Unload();
}

static RayScene scene;
Scene_MakeSceneCode(
    scene,
    PlayState_SetScene,
    PlayState_Create,
    PlayState_Update,
    PlayState_Draw,
    PlayState_Destroy
)
