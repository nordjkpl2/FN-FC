/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* Crash - ver headers/core/Crash.h. Nada aqui roda fora do crash. */
#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "core/Crash.h"
#include "core/Log.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CRASH_FRAMES 32

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static volatile LONG crashing;

/* "Modulo.exe+0x1234" (sem simbolos no release: o offset acha a funcao no .map/objdump). */
static void Where(DWORD64 addr, char* out, size_t cap) {
    HMODULE mod = NULL;
    char path[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(ULONG_PTR)addr, &mod) && mod != NULL)
        GetModuleFileNameA(mod, path, sizeof(path));
    const char* base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    if (mod != NULL)
        snprintf(out, cap, "%s+0x%llX", base, (unsigned long long)(addr - (DWORD64)(ULONG_PTR)mod));
    else
        snprintf(out, cap, "0x%llX", (unsigned long long)addr);
}

static const char* CodeName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "ACCESS_VIOLATION";
    case EXCEPTION_STACK_OVERFLOW: return "STACK_OVERFLOW";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "INT_DIVIDE_BY_ZERO";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "ILLEGAL_INSTRUCTION";
    case EXCEPTION_PRIV_INSTRUCTION: return "PRIV_INSTRUCTION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_IN_PAGE_ERROR: return "IN_PAGE_ERROR";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INVALID_OPERATION: return "FLT_INVALID_OPERATION";
    case 0xC0000374: return "HEAP_CORRUPTION";
    case 0xC0000409: return "STACK_BUFFER_OVERRUN";
    default: return "EXCEPTION";
    }
}

static HANDLE OpenCrashFile(char* path, size_t cap) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    CreateDirectoryA("crash", NULL);
    snprintf(path, cap, "crash\\crash-%04u-%02u-%02u_%02u-%02u-%02u.txt", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond);
    return CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void Put(HANDLE f, const char* s) {
    DWORD w;
    if (f != INVALID_HANDLE_VALUE) WriteFile(f, s, (DWORD)strlen(s), &w, NULL);
}

/* Grava o arquivo e mostra a caixa. what = 1a linha (excecao/sinal); frames = pilha ja capturada. */
static void Report(const char* what, const DWORD64* frames, int count) {
    char path[MAX_PATH], line[256], first[128] = "?";
    HANDLE f = OpenCrashFile(path, sizeof(path));
    Put(f, "Funkin'Cengine crash\r\n");
    Put(f, what);
    Put(f, "\r\nPilha:\r\n");
    for (int i = 0; i < count; i++) {
        char at[128];
        Where(frames[i], at, sizeof(at));
        if (i == 0) snprintf(first, sizeof(first), "%s", at);
        snprintf(line, sizeof(line), "  #%-2d %s\r\n", i, at);
        Put(f, line);
    }
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);

    char msg[768];
    snprintf(msg, sizeof(msg),
             "O jogo travou.\n\n%s\nem %s\n\nDetalhes salvos em:\n%s\n\nO log fica em assets\\logs.txt.",
             what, first, f != INVALID_HANDLE_VALUE ? path : "(nao foi possivel gravar)");
    MessageBoxA(NULL, msg, "Funkin'Cengine - Crash", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

/* Pilha do contexto da excecao (x64: .pdata do exe, sem dbghelp). */
static int Walk(const CONTEXT* start, DWORD64* frames) {
#if defined(_M_X64) || defined(__x86_64__)
    CONTEXT ctx = *start;
    int n = 0;
    while (n < CRASH_FRAMES && ctx.Rip != 0) {
        frames[n++] = ctx.Rip;
        DWORD64 image = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image, NULL);
        if (fn == NULL) {   /* funcao folha: endereco de retorno no topo da pilha */
            if (ctx.Rsp == 0 || IsBadReadPtr((const void*)(ULONG_PTR)ctx.Rsp, 8)) break;
            ctx.Rip = *(const DWORD64*)(ULONG_PTR)ctx.Rsp;
            ctx.Rsp += 8;
        } else {
            PVOID data = NULL;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, ctx.Rip, fn, &ctx, &data, &frame, NULL);
        }
    }
    return n;
#elif defined(_M_IX86) || defined(__i386__)
    frames[0] = start->Eip;
    return 1;
#else
    (void)start;
    (void)frames;
    return 0;
#endif
}

static LONG WINAPI OnException(EXCEPTION_POINTERS* info) {
    if (InterlockedExchange(&crashing, 1) != 0) return EXCEPTION_EXECUTE_HANDLER;   /* 2o crash: so sai */
    const EXCEPTION_RECORD* r = info->ExceptionRecord;
    char what[192];
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        const ULONG_PTR op = r->ExceptionInformation[0];
        snprintf(what, sizeof(what), "%s (0x%08lX) %s 0x%llX", CodeName(r->ExceptionCode),
                 (unsigned long)r->ExceptionCode, op == 0 ? "lendo" : op == 1 ? "escrevendo" : "executando",
                 (unsigned long long)r->ExceptionInformation[1]);
    } else {
        snprintf(what, sizeof(what), "%s (0x%08lX)", CodeName(r->ExceptionCode), (unsigned long)r->ExceptionCode);
    }
    DWORD64 frames[CRASH_FRAMES];
    int n = Walk(info->ContextRecord, frames);
    if (n == 0) {
        frames[0] = (DWORD64)(ULONG_PTR)r->ExceptionAddress;
        n = 1;
    }
    Report(what, frames, n);
    Log_CrashFlush();
    return EXCEPTION_EXECUTE_HANDLER;   /* encerra sem a janela do Windows Error Reporting */
}

/* abort() (Lua/libs): sem contexto de excecao, a pilha e a deste ponto. */
static void OnAbort(int sig) {
    (void)sig;
    if (InterlockedExchange(&crashing, 1) != 0) _exit(3);
    void* raw[CRASH_FRAMES];
    DWORD64 frames[CRASH_FRAMES];
    const int n = RtlCaptureStackBackTrace(1, CRASH_FRAMES, raw, NULL);
    for (int i = 0; i < n; i++) frames[i] = (DWORD64)(ULONG_PTR)raw[i];
    Report("abort() (SIGABRT)", frames, n);
    Log_CrashFlush();
    _exit(3);
}

void Crash_Install(void) {
    ULONG guarantee = 32 * 1024;   /* folga para o filtro rodar no STACK_OVERFLOW */
    SetThreadStackGuarantee(&guarantee);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(OnException);
    signal(SIGABRT, OnAbort);
}

#else /* POSIX */

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define CRASH_HAS_BACKTRACE 1
#endif

static char altStack[64 * 1024];   /* SIGSEGV por stack overflow precisa de outra pilha */
static volatile sig_atomic_t crashing;

/* So funcoes async-signal-safe: write e formatacao manual. */
static void PutS(int fd, const char* s) {
    size_t n = strlen(s);
    while (n > 0) {
        const ssize_t w = write(fd, s, n);
        if (w <= 0) return;
        s += w;
        n -= (size_t)w;
    }
}

static void PutHex(int fd, unsigned long long v) {
    char b[19] = "0x";
    int i = 18;
    b[i] = 0;
    do {
        b[--i] = "0123456789ABCDEF"[v & 15u];
        v >>= 4;
    } while (v != 0 && i > 2);
    PutS(fd, "0x");
    PutS(fd, b + i);
}

static void PutDec(int fd, unsigned long long v) {
    char b[24];
    int i = 23;
    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v != 0 && i > 0);
    PutS(fd, b + i);
}

static const char* SigName(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV (acesso invalido a memoria)";
    case SIGBUS: return "SIGBUS (erro de barramento)";
    case SIGFPE: return "SIGFPE (erro aritmetico)";
    case SIGILL: return "SIGILL (instrucao invalida)";
    case SIGABRT: return "SIGABRT (abort)";
    default: return "sinal";
    }
}

static void Write(int fd, int sig, const siginfo_t* si) {
    PutS(fd, "Funkin'Cengine crash\n");
    PutS(fd, SigName(sig));
    if (si != NULL && sig != SIGABRT) {
        PutS(fd, " em ");
        PutHex(fd, (unsigned long long)(uintptr_t)si->si_addr);
    }
    PutS(fd, "\n");
}

static void OnSignal(int sig, siginfo_t* si, void* uc) {
    (void)uc;
    if (crashing) _exit(128 + sig);
    crashing = 1;

    char path[64] = "crash/crash-";
    {
        char num[24];
        int i = 23;
        num[i] = 0;
        unsigned long long t = (unsigned long long)time(NULL);
        do {
            num[--i] = (char)('0' + t % 10u);
            t /= 10u;
        } while (t != 0 && i > 0);
        strcat(path, num + i);
        strcat(path, ".txt");
    }
    (void)mkdir("crash", 0755);
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    Write(2, sig, si);
    if (fd >= 0) {
        Write(fd, sig, si);
        PutS(fd, "Pilha:\n");
    }
#ifdef CRASH_HAS_BACKTRACE
    void* frames[CRASH_FRAMES];
    const int n = backtrace(frames, CRASH_FRAMES);
    if (fd >= 0) backtrace_symbols_fd(frames, n, fd);
    backtrace_symbols_fd(frames, n, 2);
#endif
    if (fd >= 0) close(fd);
    PutS(2, "Detalhes salvos em ");
    PutS(2, path);
    PutS(2, " (pid ");
    PutDec(2, (unsigned long long)getpid());
    PutS(2, ")\n");

#if defined(__linux__)
    /* Tela: zenity num processo filho (fork/exec sao seguros aqui). */
    const pid_t child = fork();
    if (child == 0) {
        execlp("zenity", "zenity", "--error", "--title=Funkin'Cengine - Crash",
               "--text=O jogo travou. Detalhes na pasta crash/ e em assets/logs.txt.", (char*)NULL);
        _exit(0);
    }
    if (child > 0) (void)waitpid(child, NULL, 0);
#endif
    raise(sig);   /* SA_RESETHAND: acao padrao (core dump / codigo de saida do sinal) */
}

void Crash_Install(void) {
    stack_t ss = {0};
    ss.ss_sp = altStack;
    ss.ss_size = sizeof(altStack);
    (void)sigaltstack(&ss, NULL);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = OnSignal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) (void)sigaction(sigs[i], &sa, NULL);
}

#endif
