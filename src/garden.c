/*
 * garden.c - the five section threads and the watering rules.
 *
 * Every minute a section checks the rules. If it may water, it asks for
 * the pump and sleeps until the pump scheduler gives it a turn. Then it
 * checks the rules again (rain may have started while it was waiting),
 * waters, and gives the pump back.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "garden.h"
#include "logger.h"
#include "pump.h"
#include "tank.h"
#include "weather.h"

// name        per day  moisture  threshold  dry rate  liters  priority  indoor
const SectionSpec SPEC[NUM_SECTIONS] = {
    { "Flowers",      3,      55,       60,       6.0,      15,      2,       0 },
    { "Vegetables",   2,      60,       55,       5.0,      20,      3,       0 },
    { "Fruits",       2,      65,       50,       4.0,      25,      3,       0 },
    { "Herbs",        1,      50,       45,       3.5,       8,      4,       0 },
    { "Greenhouse",   0,      58,       60,       4.5,      12,      1,       1 },
};

Garden g;
pthread_mutex_t garden_mtx;

static const char *SKIP_NAME[] = { "missed (pump busy or too late)", "soil wet", "rain", "shortage" };

// The answers can_water() can give.
enum { YES, DAY_IS_OVER, ENOUGH_TODAY, WINDOW_SERVED, TOO_SOON,
       RAINING, SOIL_WET, TANK_TOO_LOW, TOO_LATE };

static const char *ANSWER_TEXT[] = {
    "yes", "the day is over", "enough waterings today", "this window is already done",
    "less than 60 min since the last watering", "it is raining", "the soil is wet",
    "the tank is too low", "it cannot finish by 22:00"
};

void garden_init(void)
{
    int i;

    init_mutex(&garden_mtx);
    g.now = DAY_START;
    for (i = 0; i < NUM_SECTIONS; i++) {
        g.s[i].moisture = SPEC[i].moisture;
        g.s[i].required = SPEC[i].per_day;     // greenhouse: set in weather_start()
        g.s[i].last_watered = -1;
        g.s[i].last_window = -1;
        g.s[i].waiting_since = -1;
    }
}

void garden_destroy(void)
{
    pthread_mutex_destroy(&garden_mtx);
}

void decide_greenhouse(char *msg, size_t len)
{
    Section *gh = &g.s[GREENHOUSE];
    int want;

    if (g.humidity < HUMIDITY_LIMIT)
        want = 2;
    else
        want = 1;

    if (want < gh->done)            // never fewer than already done
        want = gh->done;
    gh->required = want;

    snprintf(msg, len, "Greenhouse humidity %.0f%% -> %d watering(s) today", g.humidity, want);
}

/* The day is cut into n equal windows for n waterings, with one watering
   in each window. So the flowers do not get all 3 in the morning. */
static int window_of(int now, int n)
{
    int w;

    if (n <= 0)
        return 0;
    w = (now - DAY_START) * n / DAY_LENGTH;
    if (w >= n)
        w = n - 1;                  // 22:00 belongs to the last window
    return w;
}

// liters = base liters x weather x dryness x tank. Caller holds garden_mtx.
static double liters_for(int id, TankState state)
{
    double dryness = 0.5 + (SPEC[id].threshold - g.s[id].moisture) / SPEC[id].threshold;

    dryness = clampd(dryness, 0.5, 1.5);   // drier soil gets more water
    return SPEC[id].base_liters * water_factor(g.weather, SPEC[id].indoor)
           * dryness * shortage_factor(state);
}

// All the watering rules. Caller holds garden_mtx.
static int can_water(int id, double *liters)
{
    Section *s = &g.s[id];
    TankState state;

    if (g.day_over)
        return DAY_IS_OVER;
    if (s->done >= s->required)
        return ENOUGH_TODAY;
    if (window_of(g.now, s->required) <= s->last_window)
        return WINDOW_SERVED;
    if (s->last_watered >= 0 && g.now - s->last_watered < MIN_GAP)
        return TOO_SOON;
    if (!SPEC[id].indoor && g.weather == RAINY)
        return RAINING;
    if (s->moisture >= SPEC[id].threshold)
        return SOIL_WET;

    state = tank_state();           // garden_mtx then tank_mtx: the allowed order
    if (state == TANK_EMPTY)
        return TANK_TOO_LOW;
    if (state == TANK_CRITICAL && s->moisture >= CRITICAL_DRY)
        return TANK_TOO_LOW;

    *liters = liters_for(id, state);
    if (g.now + (int)ceil(*liters / FLOW_RATE) > DAY_END)
        return TOO_LATE;
    return YES;
}

static int skip_reason(int answer)
{
    if (answer == SOIL_WET)
        return SKIP_WET;
    if (answer == RAINING)
        return SKIP_RAIN;
    if (answer == TANK_TOO_LOW)
        return SKIP_SHORTAGE;
    return SKIP_MISSED;
}

/* A watering window has ended. If it had no watering, count it under the
   last reason we saw. Returns 1 if a message was written. Caller holds garden_mtx. */
static int close_window(int id, int window, char *msg)
{
    Section *s = &g.s[id];
    int why = s->last_skip;

    s->last_skip = SKIP_MISSED;     // the next window starts fresh
    if (s->last_window >= window || s->done >= s->required)
        return 0;                   // this window had its watering

    s->skipped[why]++;
    snprintf(msg, LOG_LEN, "%-10s window %d/%d ended without watering -> skipped: %s",
             SPEC[id].name, window + 1, s->required, SKIP_NAME[why]);
    return 1;
}

/* We have the pump: check again, take the water and run the sprinkler.
   The caller gives the pump back afterwards. */
static void water(int id)
{
    Section *s = &g.s[id];
    const char *name = SPEC[id].name;
    double liters = 0, before, after;
    int now, waited, answer, window, done, required;
    Weather weather;

    /* Check the rules again: while we waited, rain may have started,
       the tank may be empty, or the day may be over. */
    lock(&garden_mtx);
    now = g.now;
    waited = now - s->waiting_since;
    s->waiting_since = -1;
    s->grants++;
    s->total_wait += waited;
    if (waited > s->max_wait)
        s->max_wait = waited;
    answer = can_water(id, &liters);
    if (skip_reason(answer) != SKIP_MISSED)
        s->last_skip = skip_reason(answer);
    window = window_of(now, s->required);
    unlock(&garden_mtx);

    if (answer != YES) {
        log_event(now, "%-10s got the pump but will not water: %s", name, ANSWER_TEXT[answer]);
        return;
    }

    if (!tank_take(liters, now)) {
        lock(&garden_mtx);
        s->last_skip = SKIP_SHORTAGE;
        unlock(&garden_mtx);
        log_event(now, "%-10s not enough water in the tank for %.1f L", name, liters);
        return;
    }

    /* sprinkler ON */
    lock(&garden_mtx);
    g.active_sprinklers++;
    assert(g.active_sprinklers == 1);                                  // never two at once 
    assert(s->last_watered < 0 || g.now - s->last_watered >= MIN_GAP);  // the 1-hour rule 
    if (g.active_sprinklers > g.max_active)
        g.max_active = g.active_sprinklers;
    now = g.now;
    before = s->moisture;
    weather = g.weather;
    unlock(&garden_mtx);

    log_event(now, "%-10s sprinkler ON  %5.1f L for %.1f min (soil %.1f%%, %s, waited %d min)",
              name, liters, liters / FLOW_RATE, before, WEATHER_NAME[weather], waited);

    sim_sleep(liters / FLOW_RATE);          // the watering takes this long

    /* sprinkler OFF */
    lock(&garden_mtx);
    s->moisture += liters * ABSORB;
    if (s->moisture > 100)
        s->moisture = 100;
    s->done++;
    s->liters += liters;
    s->last_watered = g.now;                // the 1-hour gap starts now
    s->last_window = window;                // this window is done
    s->last_skip = SKIP_MISSED;
    g.pump_busy += liters / FLOW_RATE;
    g.active_sprinklers--;
    now = g.now;
    after = s->moisture;
    done = s->done;
    required = s->required;
    unlock(&garden_mtx);

    log_event(now, "%-10s sprinkler OFF soil now %.1f%% | done %d/%d", name, after, done, required);
}

void *section_thread(void *arg)
{
    int id = *(int *)arg;
    Section *s = &g.s[id];
    char note1[LOG_LEN], note2[LOG_LEN], ask[LOG_LEN];
    int n, window;

    lock(&garden_mtx);
    n = s->required;
    window = window_of(g.now, n);
    unlock(&garden_mtx);

    while (1) {
        int now, day_over, answer;
        int has_note1 = 0, has_note2 = 0;
        double liters = 0;

        lock(&garden_mtx);
        now = g.now;
        day_over = g.day_over;

        if (s->required != n) {
            // the greenhouse count changed at 12:00 (still the first window)
            n = s->required;
            window = window_of(now, n);
        } else if (window_of(now, n) != window) {
            // a watering window has ended
            has_note1 = close_window(id, window, note1);
            window = window_of(now, n);
        }
        if (day_over)                       // 22:00 ends the last window
            has_note2 = close_window(id, window, note2);

        if (day_over)
            answer = DAY_IS_OVER;
        else
            answer = can_water(id, &liters);

        if (answer == YES) {
            s->waiting_since = now;
            snprintf(ask, sizeof(ask),
                     "%-10s asks for the pump (soil %.1f%% < %.0f%%, window %d/%d, about %.1f L)",
                     SPEC[id].name, s->moisture, SPEC[id].threshold, window + 1, n, liters);
        } else if (skip_reason(answer) != SKIP_MISSED) {
            s->last_skip = skip_reason(answer);   // keep the reason until the window ends
        }
        unlock(&garden_mtx);

        // print only after unlocking: printing can wait for a free log slot
        if (has_note1)
            log_event(now, "%s", note1);
        if (has_note2)
            log_event(now, "%s", note2);
        if (day_over)
            break;

        if (answer == YES) {
            log_event(now, "%s", ask);
            pump_request(id, now);          // join the queue for the pump
            wait_sem(&grant[id]);           // sleep until it is our turn
            water(id);                      // we have the pump now
            post_sem(&pump_free);           // always give the pump back
        }

        sim_sleep(1);                       // check again next minute
    }
    return NULL;
}
