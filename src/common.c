/*
 * common.c - small helper functions used by all the threads.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common.h"

const char *const WEATHER_NAME[] = { "HOT_SUNNY", "CLEAR", "CLOUDY", "WINDY", "RAINY" };
const char *const TANK_NAME[]    = { "NORMAL", "LOW", "CRITICAL", "EMPTY" };
const char *const POLICY_NAME[]  = { "fcfs", "priority", "aging" };

// If a lock or semaphore call fails, something is badly wrong: stop.
void die(const char *what, int err)
{
    fprintf(stderr, "Error: %s failed: %s\n", what, strerror(err));
    exit(1);
}

void lock(pthread_mutex_t *m)
{
    int result = pthread_mutex_lock(m);
    if (result != 0)
        die("pthread_mutex_lock", result);
}

void unlock(pthread_mutex_t *m)
{
    int result = pthread_mutex_unlock(m);
    if (result != 0)
        die("pthread_mutex_unlock", result);
}

void wait_sem(sem_t *s)
{
    /* sem_wait can return early when a signal arrives (errno EINTR).
       Then we did not get the semaphore, so we simply wait again. */
    while (sem_wait(s) == -1) {
        if (errno != EINTR)
            die("sem_wait", errno);
    }
}

void post_sem(sem_t *s)
{
    if (sem_post(s) == -1)
        die("sem_post", errno);
}

void init_mutex(pthread_mutex_t *m)
{
    int result = pthread_mutex_init(m, NULL);
    if (result != 0)
        die("pthread_mutex_init", result);
}

void init_sem(sem_t *s, unsigned value)
{
    // the 0 means: shared between the threads of this program
    if (sem_init(s, 0, value) == -1)
        die("sem_init", errno);
}

void sim_sleep(double minutes)
{
    struct timespec t;
    double ms = minutes * opt.speed_ms;

    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)((ms - t.tv_sec * 1000.0) * 1000000.0);

    /* nanosleep blocks the thread, so the CPU is free while we wait.
       If a signal wakes us early, t holds the time that is left. */
    while (nanosleep(&t, &t) == -1 && errno == EINTR) {
    }
}

char *hhmm(int minute, char out[8])
{
    if (minute < 0)
        minute = 0;
    snprintf(out, 8, "%02d:%02d", (minute / 60) % 24, minute % 60);
    return out;
}

double clampd(double v, double lo, double hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

const char *color(const char *code)
{
    if (opt.color)
        return code;
    return "";      // no colours when the output goes to a file
}
