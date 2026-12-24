// Preloaded by test_launcher_result.py. Rank 0 stops mpirun for 4 seconds while
// it says goodbye. PMIx, a part of Open MPI, waits only 2 seconds, so mpirun
// reports a failure although every rank has finished its work. A busy computer
// does the same.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int PMIx_Finalize(const void* info, size_t count) {
  int (*real)(const void*, size_t) = dlsym(RTLD_NEXT, "PMIx_Finalize");
  if (real == NULL) {
    real = dlsym(dlopen("libpmix.so.2", RTLD_NOW), "PMIx_Finalize");
  }
  const char* rank = getenv("OMPI_COMM_WORLD_RANK");
  if (rank != NULL && strcmp(rank, "0") == 0) {
    const pid_t mpirun = getppid();
    kill(mpirun, SIGSTOP);
    if (fork() == 0) {
      setsid();
      close(1);
      close(2);
      sleep(4);
      kill(mpirun, SIGCONT);
      _exit(0);
    }
  }
  return real(info, count);
}
