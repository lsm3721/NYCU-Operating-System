// sched_demo_314581019.c
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <pthread.h>
#include <sched.h>
#include <errno.h>
#include <time.h>
#include <sys/types.h>
#include <sys/syscall.h>

typedef enum {POL_NORMAL, POL_FIFO} policy_t;

typedef struct {
    int id;
    policy_t pol;
    int prio; // -1 for normal
    double tbusy;
    pthread_barrier_t *barrier;
} thread_arg_t;

static long timespec_to_ns(const struct timespec *ts) {
    return (long)ts->tv_sec * 1000000000L + ts->tv_nsec;
}

void busy_wait_cpu_time(double seconds) {
    struct timespec start, now;
    long elapsed_ns = 0;
    long target_ns = (long)(seconds * 1e9);
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &start) != 0) {
        perror("clock_gettime");
        return;
    }
    while (elapsed_ns < target_ns) {
        for (volatile int i = 0; i < 1000; ++i) { asm(""); }
        if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0) {
            perror("clock_gettime");
            return;
        }
        elapsed_ns = timespec_to_ns(&now) - timespec_to_ns(&start);
    }
}

void *thread_func(void *arg0) {
    thread_arg_t *arg = (thread_arg_t*)arg0;
    pthread_barrier_wait(arg->barrier);

    for (int i = 0; i < 3; ++i) {
        printf("Thread %d is running\n", arg->id);
        fflush(stdout);
        busy_wait_cpu_time(arg->tbusy);
    }
    return NULL;
}

int main(int argc, char **argv) {
    int opt;
    int nthreads = 1;
    double tbusy = 0.5;
    char *s_policies = NULL;
    char *s_priorities = NULL;

    while ((opt = getopt(argc, argv, "n:t:s:p:")) != -1) {
        switch (opt) {
            case 'n': nthreads = atoi(optarg); break;
            case 't': tbusy = atof(optarg); break;
            case 's': s_policies = strdup(optarg); break;
            case 'p': s_priorities = strdup(optarg); break;
            default:
                fprintf(stderr, "Usage: %s -n <num> -t <time> -s <policies> -p <priorities>\n", argv[0]);
                exit(EXIT_FAILURE);
        }
    }
    if (!s_policies || !s_priorities) {
        fprintf(stderr, "Missing -s or -p\n");
        exit(EXIT_FAILURE);
    }

    policy_t *pols = calloc(nthreads, sizeof(policy_t));
    int *prios = calloc(nthreads, sizeof(int));

    char *tok;
    int idx = 0;
    tok = strtok(s_policies, ",");
    while (tok && idx < nthreads) {
        if (strcasecmp(tok, "NORMAL") == 0) pols[idx] = POL_NORMAL;
        else if (strcasecmp(tok, "FIFO") == 0) pols[idx] = POL_FIFO;
        else { fprintf(stderr, "Unknown policy '%s'\n", tok); exit(1); }
        ++idx;
        tok = strtok(NULL, ",");
    }
    if (idx != nthreads) { fprintf(stderr, "Number of policies != n\n"); exit(1); }

    idx = 0;
    tok = strtok(s_priorities, ",");
    while (tok && idx < nthreads) {
        prios[idx] = atoi(tok);
        ++idx;
        tok = strtok(NULL, ",");
    }
    if (idx != nthreads) { fprintf(stderr, "Number of priorities != n\n"); exit(1); }

    // bind process to CPU 0
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(0, &cpuset);
    if (sched_setaffinity(0, sizeof(cpu_set_t), &cpuset) != 0) {
        perror("sched_setaffinity");
    }

    pthread_t *tids = calloc(nthreads, sizeof(pthread_t));
    thread_arg_t *targs = calloc(nthreads, sizeof(thread_arg_t));
    pthread_barrier_t barrier;
    pthread_barrier_init(&barrier, NULL, nthreads);

    for (int i = 0; i < nthreads; ++i) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);

        if (pols[i] == POL_FIFO) {
            struct sched_param sp;
            sp.sched_priority = prios[i] >= 1 ? prios[i] : 1;
            pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
            pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
            pthread_attr_setschedparam(&attr, &sp);
        }

        targs[i].id = i;
        targs[i].pol = pols[i];
        targs[i].prio = prios[i];
        targs[i].tbusy = tbusy;
        targs[i].barrier = &barrier;

        int rc = pthread_create(&tids[i], &attr, thread_func, &targs[i]);
        if (rc != 0) {
            fprintf(stderr, "pthread_create %d failed: %s\n", i, strerror(rc));
            exit(1);
        }
        pthread_attr_destroy(&attr);
    }

    for (int i = 0; i < nthreads; ++i)
        pthread_join(tids[i], NULL);

    pthread_barrier_destroy(&barrier);
    free(tids);
    free(targs);
    free(pols);
    free(prios);
    return 0;
}
