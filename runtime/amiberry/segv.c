/* LD_PRELOADed into Amiberry by the launcher: on a crash, print where it happened, a
 * backtrace and the program's mappings to stderr, then die as before. */
#define _GNU_SOURCE
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

static void crashed(int sig, siginfo_t *info, void *context)
{
    ucontext_t *uc = context;
    void *frames[64];
    char line[256], buffer[4096];
    int n = snprintf(line, sizeof(line), "segv: signal %d at address %p, rip %p\n", sig, info->si_addr,
                     (void *)uc->uc_mcontext.gregs[REG_RIP]);
    int fd;
    ssize_t got;

    write(2, line, (size_t)n);
    n = backtrace(frames, 64);
    backtrace_symbols_fd(frames, n, 2);
    fd = open("/proc/self/maps", O_RDONLY);
    while (fd >= 0 && (got = read(fd, buffer, sizeof(buffer))) > 0)
        write(2, buffer, (size_t)got);
    signal(sig, SIG_DFL);
    raise(sig);
}

__attribute__((constructor)) static void install(void)
{
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_sigaction = crashed;
    action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &action, 0);
    sigaction(SIGBUS, &action, 0);
}
