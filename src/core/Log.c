/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
#include "core/Log.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdatomic.h>

#if defined(_WIN32) || defined(_WIN64)
  #include <windows.h>
  #include <io.h>     /* _write */
#else
  #include <sched.h>    /* sched_yield (POSIX) */
  #include <sys/stat.h> /* mkdir (POSIX) */
  #include <unistd.h>   /* write (POSIX) */
#endif

// Trava simples (spin) para o log poder ser usado por threads de fundo.
// Todas as funcoes publicas travam; as internas (Emit, WriteToFile) nao.
static atomic_flag logBusy;

static void LogLock(void) {
    while(atomic_flag_test_and_set_explicit(&logBusy, memory_order_acquire)) {
#if defined(_WIN32) || defined(_WIN64)
        SwitchToThread();
#else
        sched_yield();
#endif
    }
}

static void LogUnlock(void) {
    atomic_flag_clear_explicit(&logBusy, memory_order_release);
}

static FILE* logFile = NULL;
static int fileInitAttempted = 0;

// Garante que a pasta assets exista e abre assets/logs.txt
static void EnsureLogFileOpen(void) {
    if (fileInitAttempted) return;
    fileInitAttempted = 1;

#if defined(_WIN32) || defined(_WIN64)
    CreateDirectoryA("assets", NULL);
#else
    mkdir("assets", 0755);
#endif


    logFile = fopen("assets/logs.txt", "a");
    if (logFile) {
    }
}

/* flush so só em mensagens de erro/fatal: Info e Warn sao frequentes e nao precisam de syscall por linha. */
static void WriteToFile(const char* buf, size_t len, int flush) {
    EnsureLogFileOpen();
    if (logFile) {
        fwrite(buf, 1, len, logFile);
        if (flush) fflush(logFile);
    }
}

static void RawWrite(int fd, const char* s, size_t n) {
    while(n > 0) {
#if defined(_WIN32) || defined(_WIN64)
        int w = _write(fd, s, (unsigned)n);
#else
        long w = (long)write(fd, s, n);
#endif
        if(w <= 0) break;
        s += (size_t)w;
        n -= (size_t)w;
    }
}

static void Emit(int fd, const char* msg, int flush) {
    if(msg == NULL) {
        RawWrite(fd, "\n", 1);
        WriteToFile("\n", 1, flush);
        return;
    }
    size_t len = strlen(msg);
    if(len + 1 < 512) {
        char tmp[512];
        memcpy(tmp, msg, len);
        tmp[len] = '\n';
        RawWrite(fd, tmp, len + 1);
        WriteToFile(tmp, len + 1, flush);
    } else {
        RawWrite(fd, msg, len);
        RawWrite(fd, "\n", 1);
        WriteToFile(msg, len, flush);
        WriteToFile("\n", 1, flush);
    }
}

static void ShowFatalPopup(const char* msg) {
#if defined(_WIN32) || defined(_WIN64)
    MessageBoxA(NULL, msg != NULL ? msg : "Erro desconhecido fatal.", "FNF C Engine - Erro Fatal", MB_OK | MB_ICONERROR);
#else
    if (system("which zenity > /dev/null 2>&1") == 0) {
        char cmd[1024];
        (void)snprintf(cmd, sizeof(cmd), "zenity --error --text=\"%s\" --title=\"FNF C Engine - Erro Fatal\"", msg ? msg : "Erro fatal");
        (void)system(cmd);
    }
#endif
}

void Log_Info(const char* msg)  { LogLock(); Emit(STDOUT_FILENO, msg, 0); LogUnlock(); }

[[noreturn]] void Log_Fatal(const char* msg) {
    LogLock(); // nao destrava: o processo vai sair
    Emit(STDERR_FILENO, msg, 1);
    ShowFatalPopup(msg);
    if (logFile) {
        fclose(logFile);
        logFile = NULL;
    }
    exit(1);
}

static char warnText[LOG_WARN_MAX][LOG_WARN_LEN];
static int warnTotal = 0;

void Log_WarnF(const char* fmt, ...) {
    char text[LOG_WARN_LEN * 2];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);

    char line[LOG_WARN_LEN * 2 + 8];
    snprintf(line, sizeof(line), "[WARN] %s", text);
    LogLock();
    Emit(STDERR_FILENO, line, 0);

    if (warnTotal < LOG_WARN_MAX) {
        memcpy(warnText[warnTotal], text, LOG_WARN_LEN - 1);
        warnText[warnTotal][LOG_WARN_LEN - 1] = '\0';
    }
    warnTotal++;
    LogUnlock();
}

void Log_CrashFlush(void) {
    if (logFile) fflush(logFile);
}

void Log_WarnClear(void) { LogLock(); warnTotal = 0; LogUnlock(); }
int Log_WarnCount(void) { LogLock(); int n = warnTotal; LogUnlock(); return n; }
const char* Log_WarnAt(int index) {
    if (index < 0 || index >= warnTotal || index >= LOG_WARN_MAX) return "";
    return warnText[index];
}

[[noreturn]] void Log_FatalF(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Log_Fatal(buf);
}