/*
 * clock.c - the clock thread.
 *
 * It moves the time from 06:00 to 22:00, one minute per tick, refills the
 * tank at 14:00 and prints a status line every hour. At 22:00 it sets
 * day_over, and then the other threads stop.
 */
#include "garden.h"
#include "logger.h"
#include "stats.h"
#include "tank.h"

void *clock_thread(void *arg)
{
    int minute;
    (void)arg;

    for (minute = DAY_START + 1; minute <= DAY_END; minute++) {
        sim_sleep(1);

        lock(&garden_mtx);
        g.now = minute;
        if (minute == DAY_END)
            g.day_over = 1;
        unlock(&garden_mtx);

        if (minute == REFILL_TIME) {
            double added = tank_add(REFILL_LITERS, minute, 0);
            log_event(minute, "Tank       refill +%.1f L", added);
        }
        if (minute % 60 == 0)
            hourly_snapshot(minute);
    }

    log_note(DAY_END, BOLD, "22:00 - the day is over");
    return NULL;
}
