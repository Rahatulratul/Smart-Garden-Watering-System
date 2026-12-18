/*
weather.c - the weather thread.

The weather changes how much water a watering needs and how fast the
soil dries, and rain stops the outdoor watering. The weather also sets
the greenhouse humidity, which decides if the greenhouse needs 1 or 2
waterings today.

weather random   every 2 hours a new weather is picked at random from an array (different on every run)
weather demo     clear, hot, windy, cloudy, rain, clear in one day
weather rainy    rain from 10:00 to 16:00
weather hot      hot and sunny all day
 */
#include <stdlib.h>
#include <string.h>

#include "garden.h"
#include "logger.h"
#include "weather.h"

// Weather effects, in the order HOT_SUNNY, CLEAR, CLOUDY, WINDY, RAINY
static const double WATER_OUTDOOR[5] = { 1.30, 1.00, 0.80, 1.15, 0.00 };
static const double WATER_INDOOR[5]  = { 1.30, 1.00, 0.80, 1.00, 0.80 };
static const double DRY_OUTDOOR[5]   = { 1.8, 1.0, 0.6, 1.3, 0.0 };  // rain wets instead
static const double DRY_INDOOR[5]    = { 1.8, 1.0, 0.6, 1.0, 0.5 };
static const double HUMIDITY_MIN[5]  = { 30, 40, 55, 35, 70 };
static const double HUMIDITY_MAX[5]  = { 40, 55, 65, 50, 85 };

/* Random weather is picked from this array. A weather that appears more
   times is more likely: CLEAR 3 of 10, HOT 2, CLOUDY 2, WINDY 1, RAINY 2. */
#define WEATHER_CHOICES 10
static const Weather WEATHER_LIST[WEATHER_CHOICES] = {
    CLEAR, CLEAR, CLEAR,
    HOT_SUNNY, HOT_SUNNY,
    CLOUDY, CLOUDY,
    WINDY,
    RAINY, RAINY
};

// Fixed weather days: { time, weather }, ending with time -1.
typedef struct {
    int     time;
    Weather weather;
} Step;

static const Step DEMO_DAY[] = {
    { 6 * 60, CLEAR }, { 8 * 60, HOT_SUNNY }, { 12 * 60, WINDY }, { 14 * 60, CLOUDY },
    { 15 * 60, RAINY }, { 18 * 60, CLOUDY }, { 20 * 60, CLEAR }, { -1, CLEAR }
};
static const Step RAINY_DAY[] = {
    { 6 * 60, CLOUDY }, { 10 * 60, RAINY }, { 16 * 60, CLEAR }, { -1, CLEAR }
};
static const Step HOT_DAY[] = {
    { 6 * 60, HOT_SUNNY }, { -1, CLEAR }
};

//Only the weather thread uses these (and weather_start before it).
static const Step *script = NULL;       // NULL = random weather 
static int next_step = 0;

double water_factor(Weather w, int indoor)
{
    if (indoor)
        return WATER_INDOOR[w];
    return WATER_OUTDOOR[w];
}

double dry_factor(Weather w, int indoor)
{
    if (indoor)
        return DRY_INDOOR[w];
    return DRY_OUTDOOR[w];
}

static const Step *find_script(const char *name)
{
    if (strcmp(name, "demo") == 0)
        return DEMO_DAY;
    if (strcmp(name, "rainy") == 0)
        return RAINY_DAY;
    if (strcmp(name, "hot") == 0)
        return HOT_DAY;
    return NULL;
}

int weather_name_ok(const char *name)
{
    return strcmp(name, "random") == 0 || find_script(name) != NULL;
}

// A random number from 0 up to (not including) 1.
static double random_number(void)
{
    return rand() / ((double)RAND_MAX + 1.0);
}

// Pick one weather from the array at random.
static Weather random_weather(void)
{
    int index = rand() % WEATHER_CHOICES;
    return WEATHER_LIST[index];
}

static double random_humidity(Weather w)
{
    double h = HUMIDITY_MIN[w] + random_number() * (HUMIDITY_MAX[w] - HUMIDITY_MIN[w]);

    h = h + (random_number() - 0.5) * 4;    // a little noise, +-2%
    return clampd(h, 0, 100);
}

void weather_start(void)
{
    Weather w = CLEAR;
    double humidity;
    char msg[LOG_LEN];

    srand(opt.seed);        // the seed is the time by default, so every run is different
    script = find_script(opt.weather);

    if (script != NULL) {
        while (script[next_step].time >= 0 && script[next_step].time <= DAY_START) {
            w = script[next_step].weather;
            next_step++;
        }
    } else {
        w = random_weather();
    }
    humidity = random_humidity(w);

    lock(&garden_mtx);
    g.weather = w;
    g.humidity = humidity;
    decide_greenhouse(msg, sizeof(msg));
    unlock(&garden_mtx);

    log_note(DAY_START, BOLD, "Day starts: weather %s, greenhouse humidity %.0f%%",
             WEATHER_NAME[w], humidity);
    log_event(DAY_START, "%s", msg);
}

void *weather_thread(void *arg)
{
    int next_change = DAY_START + 120;      // random weather changes every 2 hours
    int checked_noon = 0;
    char msg[LOG_LEN];
    (void)arg;

    while (1) {
        int now, day_over, changed = 0;
        Weather old_weather, new_weather;

        sim_sleep(1);

        lock(&garden_mtx);
        now = g.now;
        day_over = g.day_over;
        old_weather = g.weather;
        unlock(&garden_mtx);

        if (day_over)
            break;

        // work out the new weather
        new_weather = old_weather;
        if (script != NULL) {
            while (script[next_step].time >= 0 && script[next_step].time <= now) {
                new_weather = script[next_step].weather;
                next_step++;
                changed = 1;
            }
        } else if (now >= next_change) {
            new_weather = random_weather();
            next_change += 120;
            changed = 1;
        }

        if (changed) {
            double humidity = random_humidity(new_weather);

            lock(&garden_mtx);
            g.weather = new_weather;
            g.humidity = humidity;
            unlock(&garden_mtx);

            if (new_weather == RAINY)
                log_event(now, "Weather    %s -> RAINY, greenhouse humidity %.0f%% "
                          "(outdoor watering stops, rain fills the tank)",
                          WEATHER_NAME[old_weather], humidity);
            else
                log_event(now, "Weather    %s -> %s, greenhouse humidity %.0f%%",
                          WEATHER_NAME[old_weather], WEATHER_NAME[new_weather], humidity);
        }

        // the greenhouse count is checked again at 12:00
        if (!checked_noon && now >= 12 * 60) {
            checked_noon = 1;
            lock(&garden_mtx);
            decide_greenhouse(msg, sizeof(msg));
            unlock(&garden_mtx);
            log_event(now, "%s (12:00 check)", msg);
        }
    }
    return NULL;
}
