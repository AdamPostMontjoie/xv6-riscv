#include "kernel/types.h"
#include "kernel/procstats.h"
#include "user/user.h"

#define WORKERS 3

static volatile uint64 work;

static void
run(int mixed)
{
  int gate[2], pids[WORKERS], i, pid;
  uint64 smallest = (uint64)-1, largest = 0;
  struct proc_stats stats;
  char token = 'x';
  int end = uptime() + 30;

  // Hold the workers here until all three have been forked.
  pipe(gate);
  for (i = 0; i < WORKERS; i++) {
    pid = fork();
    if (pid == 0) {
      close(gate[1]);
      read(gate[0], &token, 1);
      close(gate[0]);
      while (uptime() < end) {
        for (int j = 0; j < 100000; j++)
          work += j;
        if (mixed && i == WORKERS - 1)
          pause(1);
      }
      exit(0);
    }
    pids[i] = pid;
  }
  close(gate[0]);
  for (i = 0; i < WORKERS; i++)
    write(gate[1], &token, 1);
  close(gate[1]);

  printf("%s\n", mixed ? "CPU and periodic sleeper" : "Equal CPU workers");
  printf("PID ROLE CPU WAIT SLEEP RESP TURN DISP\n");
  for (i = 0; i < WORKERS; i++) {
    pid = waitstats(&stats);
    if (pid < 0) {
      printf("waitstats failed\n");
      exit(1);
    }
    int sleeper = mixed && pid == pids[WORKERS - 1];
    printf("%d %s %ld %ld %ld %ld %ld %ld\n", pid,
           sleeper ? "sleep" : "cpu", stats.running_time,
           stats.waiting_time, stats.sleeping_time, stats.response_time,
           stats.turnaround_time, stats.dispatches);
    if (!sleeper) {
      if (stats.running_time < smallest)
        smallest = stats.running_time;
      if (stats.running_time > largest)
        largest = stats.running_time;
    }
  }
  printf("CPU workers min/max share: %ld%%\n", smallest * 100 / largest);
}

int
main(void)
{
  printf("CFS test: 1 CPU, times in RISC-V time counter increments\n");
  run(0);
  run(1);
  exit(0);
}
