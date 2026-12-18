/*
stats.c - water usage statistics.

hourly_snapshot() runs while the threads are working, so it locks.
print_report() and write_csv() run after all threads have finished,
so they need no locks.
 */
#include <stdio.h>
#include <string.h>

#include "garden.h"
#include "logger.h"
#include "stats.h"
#include "tank.h"

void hourly_snapshot(int now)
{
    char waiting[80] = "";
    double used = 0, busy, level, percent;
    Weather weather;
    TankState state;
    int i;

    lock(&garden_mtx);
    weather = g.weather;
    busy = g.pump_busy;
    for (i = 0; i < NUM_SECTIONS; i++) {
        used += g.s[i].liters;
        if (g.s[i].waiting_since >= 0) {
            if (waiting[0] != '\0')
                strcat(waiting, ", ");
            strcat(waiting, SPEC[i].name);
        }
    }
    unlock(&garden_mtx);

    lock(&tank_mtx);
    level = tank.level;
    percent = 100.0 * tank.level / tank.capacity;
    state = tank.state;
    unlock(&tank_mtx);

    if (waiting[0] == '\0')
        strcpy(waiting, "-");

    log_note(now, CYAN, "Weather %-9s | Tank %3.0f%% (%5.1f L) %-8s | Used %6.1f L | Pump busy %4.1f%% | Waiting: %s",
             WEATHER_NAME[weather], percent, level, TANK_NAME[state], used,
             100.0 * busy / (now - DAY_START), waiting);
}

void print_report(void)
{
    double total = 0, fixed = 0, average;
    int total_wait = 0, grants = 0, required = 0, done = 0;
    int wet = 0, rain = 0, shortage = 0, missed = 0;
    int order[NUM_SECTIONS];
    int i, j, bars;
    char t[8];

    printf("\n%s===================== END OF DAY REPORT (22:00) =====================%s\n",
           color(BOLD), color(RESET));
    printf("%-10s %4s %4s %4s %4s %5s %4s %8s %9s %9s\n",
           "Section", "Req", "Done", "Wet", "Rain", "Short", "Miss", "Liters", "AvgWait", "MaxWait");

    for (i = 0; i < NUM_SECTIONS; i++) {
        Section *s = &g.s[i];

        average = 0;
        if (s->grants > 0)
            average = (double)s->total_wait / s->grants;

        printf("%-10s %4d %4d %4d %4d %5d %4d %8.1f %5.1f min %5d min\n",
               SPEC[i].name, s->required, s->done, s->skipped[SKIP_WET], s->skipped[SKIP_RAIN],
               s->skipped[SKIP_SHORTAGE], s->skipped[SKIP_MISSED], s->liters, average, s->max_wait);

        total += s->liters;
        fixed += s->required * SPEC[i].base_liters;
        total_wait += s->total_wait;
        grants += s->grants;
        required += s->required;
        done += s->done;
        wet += s->skipped[SKIP_WET];
        rain += s->skipped[SKIP_RAIN];
        shortage += s->skipped[SKIP_SHORTAGE];
        missed += s->skipped[SKIP_MISSED];
    }
    printf("---------------------------------------------------------------------------\n");
    printf("%-10s %4d %4d %4d %4d %5d %4d %8.1f\n\n",
           "Total", required, done, wet, rain, shortage, missed, total);

    average = 0;
    if (grants > 0)
        average = (double)total_wait / grants;

    printf("Water used   : %.1f L (a fixed schedule would use %.1f L, saved %.1f%%)\n",
           total, fixed, 100.0 * (fixed - total) / fixed);
    printf("Tank         : start %.1f + refill %.1f + rain %.1f - used %.1f = end %.1f L\n",
           tank.capacity, tank.refilled, tank.harvested, tank.used, tank.level);
    printf("Lowest level : %.0f%% (%.1f L) at %s, alerts: %d\n",
           100.0 * tank.lowest / tank.capacity, tank.lowest, hhmm(tank.lowest_time, t), tank.alerts);
    printf("Pump         : busy %.1f of %d min (%.1f%%), policy %s, average wait %.2f min\n",
           g.pump_busy, DAY_LENGTH, 100.0 * g.pump_busy / DAY_LENGTH,
           POLICY_NAME[opt.policy], average);
    if (g.max_active <= 1)
        printf("Safety       : max sprinklers at once = %d (OK)\n", g.max_active);
    else
        printf("Safety       : max sprinklers at once = %d (RULE BROKEN)\n", g.max_active);

    // bar chart of liters per section, biggest first (simple bubble sort)
    for (i = 0; i < NUM_SECTIONS; i++)
        order[i] = i;
    for (i = 0; i < NUM_SECTIONS - 1; i++) {
        for (j = 0; j < NUM_SECTIONS - 1 - i; j++) {
            if (g.s[order[j]].liters < g.s[order[j + 1]].liters) {
                int tmp = order[j];
                order[j] = order[j + 1];
                order[j + 1] = tmp;
            }
        }
    }

    printf("\n%sLiters per section%s\n", color(BOLD), color(RESET));
    for (i = 0; i < NUM_SECTIONS; i++) {
        Section *s = &g.s[order[i]];

        bars = 0;
        if (g.s[order[0]].liters > 0)
            bars = (int)(40 * s->liters / g.s[order[0]].liters + 0.5);

        printf("%-10s ", SPEC[order[i]].name);
        for (j = 0; j < bars; j++)
            putchar('#');
        printf(" %.1f\n", s->liters);
    }
    printf("\nFiles: output/watering_log.txt, output/alerts.log, output/report.csv\n");
}

void write_csv(void)
{
    FILE *f = fopen("output/report.csv", "w");
    int i;

    if (f == NULL) {
        perror("output/report.csv");
        return;
    }

    fprintf(f, "section,required,done,skipped_wet,skipped_rain,skipped_shortage,liters,avg_wait,max_wait,missed\n");
    for (i = 0; i < NUM_SECTIONS; i++) {
        Section *s = &g.s[i];
        double average = 0;

        if (s->grants > 0)
            average = (double)s->total_wait / s->grants;

        fprintf(f, "%s,%d,%d,%d,%d,%d,%.2f,%.2f,%d,%d\n",
                SPEC[i].name, s->required, s->done, s->skipped[SKIP_WET], s->skipped[SKIP_RAIN],
                s->skipped[SKIP_SHORTAGE], s->liters, average, s->max_wait, s->skipped[SKIP_MISSED]);
    }
    fclose(f);
}
