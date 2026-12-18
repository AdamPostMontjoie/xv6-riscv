#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/procstats.h"
#include "user/user.h"

#define NWORKER 2

static volatile uint64 value;
static int failures;

static void
cpu_work(int count)
{
  int i;

  for (i = 0; i < count; i++)
    value += (uint64)i * 17 + 3;
}

static void
cpu_for_ticks(uint duration)
{
  uint start = uptime();
  while ((uint)(uptime() - start) < duration)
    cpu_work(10000);
}

static void
print_stats(int pid, struct proc_stats *stats)
{
  printf("PID %d: CPU=%ld WAIT=%ld RESPONSE=%ld DISPATCHES=%ld\n"
         "  Queue ticks: Q0=%ld Q1=%ld Q2=%ld; demotions: Q0->Q1=%ld Q1->Q2=%ld\n"
         "  Resets=%ld; lower-priority ready at first run=%ld\n", pid,
         stats->running_time, stats->waiting_time, stats->response_time,
         stats->dispatches, stats->queue_ticks[0], stats->queue_ticks[1],
         stats->queue_ticks[2], stats->demotions[0], stats->demotions[1],
         stats->boosts, stats->lower_ready_at_first_run);
}

// Metric collection
static void
collect(int start, int children, int pids[], struct proc_stats stats[])
{
  struct proc_stats finished;
  uint64 turnaround = 0;
  uint64 response = 0;
  int i;
  int j;
  int pid;
  int elapsed;

  for (i = 0; i < children; i++) {
    pid = waitstats(&finished);
    if (pid < 0) {
      printf("waitstats failed\n");
      exit(1);
    }
    for (j = 0; j < children; j++) {
      if (pids[j] == pid)
        stats[j] = finished;
    }
    print_stats(pid, &finished);
    turnaround += finished.turnaround_time;
    response += finished.response_time;
  }

  elapsed = uptime() - start;
  if (elapsed == 0)
    elapsed = 1;
  printf("avg TURN %ld RESP %ld; throughput %d/100 ticks\n",
         turnaround / children, response / children, children * 100 / elapsed);
}

static void
report(char *name, int passed)
{
  printf("%s: %s\n", passed ? "PASS" : "FAIL", name);
  if (!passed)
    failures++;
}

// Run two CPU workers and check their queue usage and demotions.
static void
cpu_experiment(void)
{
  struct proc_stats stats[NWORKER];
  int pids[NWORKER];
  int i;
  int pid;
  int passed = 1;
  int start = uptime();

  printf("CPU workers\n");
  for (i = 0; i < NWORKER; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      cpu_for_ticks(35);
      exit(0);
    }
    pids[i] = pid;
  }
  collect(start, NWORKER, pids, stats);

  for (i = 0; i < NWORKER; i++) {
    if (stats[i].demotions[0] < 1 || stats[i].demotions[1] < 1 ||
        stats[i].queue_ticks[2] == 0 || stats[i].dispatches <= 1)
      passed = 0;
    if (stats[i].boosts == 0 &&
        (stats[i].queue_ticks[0] != 2 || stats[i].queue_ticks[1] != 4))
      passed = 0;
  }
  report("CPU demotion and progress", passed);
}

// Start a new Q0 job after older workers have been running.
static int
priority_experiment(void)
{
  struct proc_stats stats[NWORKER + 1];
  int pids[NWORKER + 1];
  int attempt;
  int i;
  int pid;
  int start;

  for (attempt = 0; attempt < 3; attempt++) {
    start = uptime();
    for (i = 0; i < NWORKER; i++) {
      pid = fork();
      if (pid < 0) {
        printf("fork failed\n");
        exit(1);
      }
      if (pid == 0) {
        cpu_for_ticks(40);
        exit(0);
      }
      pids[i] = pid;
    }

    pause(16);
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      cpu_for_ticks(1);
      exit(0);
    }
    pids[NWORKER] = pid;
    printf("Priority arrival %d, probe PID %d\n", attempt + 1, pid);
    collect(start, NWORKER + 1, pids, stats);

    if (stats[NWORKER].lower_ready_at_first_run > 0) {
      report("new job priority", 1);
      return 1;
    }
  }
  printf("INCONCLUSIVE: no lower-priority work at probe start\n");
  return 0;
}

// Run a CPU worker long enough to be boosted and demoted again.
static void
boost_experiment(void)
{
  struct proc_stats stats[1];
  int pids[1];
  int pid;
  int start = uptime();

  printf("Priority boost\n");
  pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    cpu_for_ticks(80);
    exit(0);
  }
  pids[0] = pid;
  collect(start, 1, pids, stats);
  report("boost and repeated demotion",
         stats[0].boosts >= 1 && stats[0].demotions[0] >= 2 &&
         stats[0].demotions[1] >= 2 && stats[0].queue_ticks[2] > 0);
}

int
main(void)
{
  int priority_covered;

  printf("Times: counter units; Q0/Q1/Q2: timer ticks\n");
  cpu_experiment();
  priority_covered = priority_experiment();
  boost_experiment();
  if (failures != 0) {
    printf("%d test(s) failed\n", failures);
    exit(1);
  }
  if (!priority_covered) {
    exit(2);
  }
  printf("All MLFQ tests passed\n");
  exit(0);
}
