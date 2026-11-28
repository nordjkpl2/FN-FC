/* // * Friday Night Funkin´ c engine (c) 2026 nordjkpl */
/* MemStat - RAM do processo. Windows: K32GetProcessMemoryInfo (kernel32, sem psapi.lib).
   macOS: task_info. Linux/POSIX: /proc/self/statm (atual) + getrusage (pico). */
#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#include "core/MemStat.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

bool MemStat_Read(size_t *current, size_t *peak)
{
    PROCESS_MEMORY_COUNTERS pmc;
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, (DWORD)sizeof(pmc)))
        return false;
    *current = pmc.WorkingSetSize;
    *peak = pmc.PeakWorkingSetSize;
    return true;
}

#elif defined(__APPLE__)
#include <mach/mach.h>

bool MemStat_Read(size_t *current, size_t *peak)
{
    mach_task_basic_info_data_t info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &count) != KERN_SUCCESS)
        return false;
    *current = (size_t)info.resident_size;
    *peak = (size_t)info.resident_size_max;
    return true;
}

#else
#include <fcntl.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

bool MemStat_Read(size_t *current, size_t *peak)
{
    /* statm: "total residente ..." em paginas. So o 2o campo interessa. */
    char buf[128];
    const int fd = open("/proc/self/statm", O_RDONLY);
    if (fd < 0) return false;
    const ssize_t n = read(fd, buf, sizeof(buf) - 1);
    (void)close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';

    char *end = NULL;
    (void)strtoull(buf, &end, 10);
    const unsigned long long pages = strtoull(end, NULL, 10);
    const long pageSize = sysconf(_SC_PAGESIZE);
    *current = (size_t)(pages * (unsigned long long)(pageSize > 0 ? pageSize : 4096));

    struct rusage ru;
    const size_t maxRss = getrusage(RUSAGE_SELF, &ru) == 0 ? (size_t)ru.ru_maxrss * 1024u : 0; /* Linux: KB */
    *peak = maxRss > *current ? maxRss : *current;
    return true;
}
#endif
