/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* Crash - tela de crash: no crash grava crash/crash-<data>.txt (excecao, endereco, pilha) e avisa.
   Windows: filtro de excecao (SEH) + SIGABRT, caixa de mensagem. POSIX: sinais (SEGV/BUS/FPE/ILL/ABRT)
   em pilha alternativa, pilha via execinfo quando existe, zenity no Linux.
   Custo zero fora do crash: so registra os handlers uma vez. */
#pragma once
#ifndef CORE_CRASH_H
#define CORE_CRASH_H

/* Chamar uma vez no comeco do main. */
void Crash_Install(void);

#endif
