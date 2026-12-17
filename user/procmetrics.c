#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/procstats.h"
#include "user/user.h"

#define NCHILD 10
#define LONG_WORK 600000000
#define SHORT_WORK 30000000
#define NBURST 12
#define ARRIVAL_DELAY 8

static volatile uint64 value;

static void
cpu_work(int count)
{
  int i;

  for (i = 0; i < count; i++)
    value += (uint64)i * 17 + 3;
}

static void
print_stats(int pid, char *role, struct proc_stats *stats)
{
  printf("%d %s %ld %ld %ld %ld %ld %ld\n", pid, role, stats->running_time,
         stats->waiting_time, stats->sleeping_time, stats->response_time,
         stats->turnaround_time, stats->dispatches);
}

static void
collect(int children, int pids[], char *roles[], struct proc_stats stats[])
{
  struct proc_stats finished;
  uint64 turnaround = 0;
  uint64 response = 0;
  uint64 waiting = 0;
  uint64 start = (uint64)-1;
  uint64 end = 0;
  int i;
  int j;
  int pid;

  for (i = 0; i < children; i++) {
    pid = waitstats(&finished);
    if (pid < 0) {
      printf("waitstats failed\n");
      exit(1);
    }

    for (j = 0; j < children; j++) {
      if (pids[j] == pid) {
        stats[j] = finished;
        break;
      }
    }
    if (j == children) {
      printf("unexpected child PID %d\n", pid);
      exit(1);
    }

    // record the earliest child arrival and latest child termination.
    if (finished.arrival_time < start)
      start = finished.arrival_time;
    if (finished.termination_time > end)
      end = finished.termination_time;
  }

  // print all workers in creation order after every child has finished.
  printf("PID ROLE CPU WAIT SLEEP RESP TURN DISP\n");
  for (i = 0; i < children; i++) {
    print_stats(pids[i], roles[i], &stats[i]);
    turnaround += stats[i].turnaround_time;
    response += stats[i].response_time;
    waiting += stats[i].waiting_time;
  }

  // print averages and the interval from the first arrival to the last exit.
  printf("average turnaround %ld\n", turnaround / children);
  printf("average response %ld\n", response / children);
  printf("average ready wait %ld\n", waiting / children);
  printf("batch duration %ld counter increments\n", end - start);
  printf("completed jobs %d\n", children);
}

static void
cpu_experiment(void)
{
  int i;
  int pid;
  int pids[NCHILD];
  struct proc_stats stats[NCHILD];
  char *roles[NCHILD] = {"cpu", "cpu", "cpu", "cpu", "cpu",
                        "cpu", "cpu", "cpu", "cpu", "cpu"};

  printf("CPU-bound experiment\n");

  // fork long workers
  for (i = 0; i < NCHILD; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      cpu_work(LONG_WORK);
      exit(0);
    }
    pids[i] = pid;
  }
  collect(NCHILD, pids, roles, stats);
}

static void
mixed_experiment(void)
{
  int i;
  int j;
  int pid;
  int pids[NCHILD];
  struct proc_stats stats[NCHILD];
  char *roles[NCHILD] = {"cpu", "cpu", "cpu", "cpu", "cpu",
                        "cpu", "cpu", "cpu", "cpu", "sleep"};

  printf("CPU and sleeping experiment\n");

  // fork nine long CPU workers and one worker that pauses between bursts.
  for (i = 0; i < NCHILD; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      if (i == NCHILD - 1) {
        // run twelve equal bursts, with a one-tick pause between bursts.
        for (j = 0; j < NBURST; j++) {
          cpu_work(LONG_WORK / NBURST);
          if (j < NBURST - 1)
            pause(1);
        }
      } else {
        cpu_work(LONG_WORK);
      }
      exit(0);
    }
    pids[i] = pid;
  }
  collect(NCHILD, pids, roles, stats);
}

static void
arrival_experiment(void)
{
  int i;
  int pid;
  int unfinished = 0;
  int pids[NCHILD];
  struct proc_stats stats[NCHILD];
  char *roles[NCHILD] = {"cpu", "cpu", "cpu", "cpu", "cpu",
                        "cpu", "cpu", "cpu", "cpu", "short"};

  printf("Late short-job experiment\n");
  // create 9 long workers
  for (i = 0; i < NCHILD - 1; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      cpu_work(LONG_WORK);
      exit(0);
    }
    pids[i] = pid;
  }
  pause(ARRIVAL_DELAY);

  // fork short worker
  pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    cpu_work(SHORT_WORK);
    exit(0);
  }
  pids[NCHILD - 1] = pid;
  collect(NCHILD, pids, roles, stats);
  for (i = 0; i < NCHILD - 1; i++) {
    if (stats[i].termination_time > stats[NCHILD - 1].arrival_time)
      unfinished++;
  }
  printf("long workers unfinished at short arrival %d/%d\n", unfinished,
         NCHILD - 1);
}

int
main(int argc, char *argv[])
{
  printf("process metric units are RISC-V time counter increments\n");
  printf("long work %d; short work %d; bursts %d; arrival delay %d ticks\n",
         LONG_WORK, SHORT_WORK, NBURST, ARRIVAL_DELAY);
    
  if (argc == 1) {
    cpu_experiment();
    mixed_experiment();
    arrival_experiment();
  } else if (argc == 2 && strcmp(argv[1], "cpu") == 0) {
    cpu_experiment();
  } else if (argc == 2 && strcmp(argv[1], "mixed") == 0) {
    mixed_experiment();
  } else if (argc == 2 && strcmp(argv[1], "arrival") == 0) {
    arrival_experiment();
  } else {
    printf("usage: procmetrics [cpu|mixed|arrival]\n");
    exit(1);
  }

  exit(0);
}
