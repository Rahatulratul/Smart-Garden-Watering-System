/*
tank.c - the water tank and the low-water alerts.

NORMAL    above 40%    normal watering
LOW       20% - 40%    save water: 75% of the normal amount
CRITICAL  5% - 20%     only very dry soil (below 25%), 60% of the amount
EMPTY     below 5%, or not enough for a watering: no watering

Coming back up, the tank is NORMAL again only above 45%, so the alert
does not switch on and off all the time around 40%.

Every state change is saved in a small list and alert_sem is posted.
The tank monitor thread sleeps on alert_sem and prints one alert for
each change.
 */
#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "logger.h"
#include "tank.h"

#define MAX_CHANGES 16

typedef struct {
    int       time;
    TankState from, to;
    double    level;
    double    percent;
} Change;

Tank tank;
pthread_mutex_t tank_mtx;

// State changes the monitor has not printed yet (also protected by tank_mtx).
static Change changes[MAX_CHANGES];
static int first = 0;
static int count = 0;
static sem_t alert_sem;             //counting: number of changes waiting 
static FILE *alert_file;            //only the monitor thread writes to it

void tank_init(void)
{
    init_mutex(&tank_mtx);
    init_sem(&alert_sem, 0);        // no alerts yet

    tank.capacity = opt.tank_liters;
    tank.level = opt.tank_liters;   // the tank starts full
    tank.lowest = opt.tank_liters;
    tank.lowest_time = DAY_START;
    tank.state = TANK_NORMAL;

    alert_file = fopen("output/alerts.log", "w");
    if (alert_file == NULL) {
        perror("output/alerts.log");
        exit(1);
    }
}

void tank_destroy(void)
{
    pthread_mutex_destroy(&tank_mtx);
    sem_destroy(&alert_sem);
    fclose(alert_file);
}

// Which state the tank should be in. Caller holds tank_mtx.
static TankState state_for(double level)
{
    double percent = 100.0 * level / tank.capacity;

    if (tank.state == TANK_EMPTY && level < tank.empty_need)
        return TANK_EMPTY;          // still not enough for the watering that failed
    if (percent < 5)
        return TANK_EMPTY;
    if (percent < 20)
        return TANK_CRITICAL;
    if (percent <= 40)
        return TANK_LOW;
    if (tank.state == TANK_NORMAL || percent > 45)
        return TANK_NORMAL;
    return TANK_LOW;                // between 40% and 45% on the way up
}

/* Change the state and save the change for the monitor.
   Caller holds tank_mtx. Returns 1 if alert_sem must be posted. */
static int set_state(TankState new_state, int now)
{
    Change *c;

    if (new_state == tank.state)
        return 0;
    if (new_state > tank.state)
        tank.alerts++;              // the tank got worse
    if (new_state != TANK_EMPTY)
        tank.empty_need = 0;

    if (count == MAX_CHANGES) {     // list full (the monitor is far behind) {
        tank.state = new_state;
        return 0;
    }
    c = &changes[(first + count) % MAX_CHANGES];
    c->time = now;
    c->from = tank.state;
    c->to = new_state;
    c->level = tank.level;
    c->percent = 100.0 * tank.level / tank.capacity;
    count++;

    tank.state = new_state;
    return 1;
}

int tank_take(double liters, int now)
{
    int ok, wake;

    lock(&tank_mtx);
    if (tank.state != TANK_EMPTY && liters <= tank.level) {
        ok = 1;
        tank.level -= liters;
        tank.used += liters;
        if (tank.level < tank.lowest) {
            tank.lowest = tank.level;
            tank.lowest_time = now;
        }
        wake = set_state(state_for(tank.level), now);
    } else {
        ok = 0;                     // not enough water: the tank counts as EMPTY
        if (tank.state != TANK_EMPTY)
            tank.empty_need = liters;
        wake = set_state(TANK_EMPTY, now);
    }
    unlock(&tank_mtx);

    if (wake)
        post_sem(&alert_sem);       // wake the monitor (no lock held)
    return ok;
}

double tank_add(double liters, int now, int rain)
{
    double space, added;
    int wake;

    lock(&tank_mtx);
    space = tank.capacity - tank.level;
    added = liters;
    if (added > space)
        added = space;              // the tank cannot overflow
    tank.level += added;
    if (rain)
        tank.harvested += added;
    else
        tank.refilled += added;
    wake = set_state(state_for(tank.level), now);
    unlock(&tank_mtx);

    if (wake)
        post_sem(&alert_sem);
    return added;
}

TankState tank_state(void)
{
    TankState state;

    lock(&tank_mtx);
    state = tank.state;
    unlock(&tank_mtx);
    return state;
}

double shortage_factor(TankState s)
{
    if (s == TANK_LOW)
        return 0.75;
    if (s == TANK_CRITICAL)
        return 0.6;
    if (s == TANK_EMPTY)
        return 0.0;
    return 1.0;
}

static void print_alert(Change *c)
{
    char t[8];

    if (c->to < c->from) {
        const char *code = YELLOW;      // better, but still low
        if (c->to == TANK_NORMAL)
            code = GREEN;               // back to normal
        log_note(c->time, code, ">>> Tank better again: %s -> %s, %.0f%% (%.1f L)",
                 TANK_NAME[c->from], TANK_NAME[c->to], c->percent, c->level);
    } else if (c->to == TANK_LOW)
        log_note(c->time, YELLOW, "*** LOW WATER: tank %.0f%% (%.1f L) - saving water (x0.75) ***",
                 c->percent, c->level);
    else if (c->to == TANK_CRITICAL)
        log_note(c->time, RED, "*** CRITICAL: tank %.0f%% (%.1f L) - only very dry soil gets water ***",
                 c->percent, c->level);
    else
        log_note(c->time, RED, "*** TANK EMPTY: %.1f L left - no watering until refill or rain ***",
                 c->level);

    fprintf(alert_file, "[%s] %-8s -> %-8s %6.1f L (%3.0f%%)\n",
            hhmm(c->time, t), TANK_NAME[c->from], TANK_NAME[c->to], c->level, c->percent);
}

void *tank_monitor_thread(void *arg)
{
    Change c;
    (void)arg;

    while (1) {
        wait_sem(&alert_sem);           // sleep until the tank state changes

        lock(&tank_mtx);
        if (count == 0) {               // no change: this is main's stop signal
            unlock(&tank_mtx);
            break;
        }
        c = changes[first];
        first = (first + 1) % MAX_CHANGES;
        count--;
        unlock(&tank_mtx);

        print_alert(&c);                // print without holding the lock
    }
    return NULL;
}

void tank_monitor_stop(void)
{
    post_sem(&alert_sem);
}
