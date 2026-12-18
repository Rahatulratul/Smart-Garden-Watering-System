/*
sensor.c - the sensor hub thread.

Every minute it updates the soil moisture of all five sections: the
soil dries (faster on a hot day), and rain makes the outdoor soil
wetter and fills the tank.
 */
#include "garden.h"
#include "tank.h"
#include "weather.h"

void *sensor_thread(void *arg)
{
    int last = DAY_START;
    (void)arg;

    while (1) {
        int now, minutes, raining, i;

        sim_sleep(1);

        lock(&garden_mtx);
        if (g.day_over) {
            unlock(&garden_mtx);
            break;
        }
        now = g.now;
        minutes = now - last;           // usually 1; more if this thread was late
        last = now;
        raining = (g.weather == RAINY);

        for (i = 0; i < NUM_SECTIONS; i++) {
            double change;

            if (raining && !SPEC[i].indoor)
                change = RAIN_SOIL_GAIN / 60.0 * minutes;
            else
                change = -SPEC[i].dry_rate / 60.0 * dry_factor(g.weather, SPEC[i].indoor) * minutes;

            g.s[i].moisture = clampd(g.s[i].moisture + change, 0, 100);
        }
        unlock(&garden_mtx);

        // rain also fills the tank (after unlocking: one lock at a time)
        if (raining && minutes > 0)
            tank_add(RAIN_HARVEST * minutes, now, 1);
    }
    return NULL;
}
