/*
 * garden.h - the garden: the five sections and their watering rules, plus
 * the clock and sensor threads that change the time and the soil.
 */
#ifndef GARDEN_H
#define GARDEN_H

#include <stddef.h>
#include "common.h"

// Fixed settings of one section.
typedef struct {
    const char *name;
    int    per_day;       // waterings a day (greenhouse: 0 = humidity decides)
    double moisture;      // soil moisture at 06:00, %
    double threshold;     // water only when moisture is BELOW this
    double dry_rate;      // % moisture lost per hour on a clear day
    double base_liters;   // liters for one normal watering
    int    priority;      // 1 = most important (for the pump)
    int    indoor;        // 1 = greenhouse, rain does not reach it
} SectionSpec;

extern const SectionSpec SPEC[NUM_SECTIONS];

// Why a watering window ended without a watering.
typedef enum { SKIP_MISSED, SKIP_WET, SKIP_RAIN, SKIP_SHORTAGE } Skip;

// Changing data of one section.
typedef struct {
    double moisture;      /* soil moisture, %*/
    int    required;      /* waterings needed today*/
    int    done;          /* waterings done today*/
    int    last_watered;  /* minute the last watering ended, -1*/
    int    last_window;   /* last watering window served, -1*/
    int    waiting_since; /* minute it asked for the pump, -1*/
    Skip   last_skip;     /* last reason it could not water*/
    int    skipped[4];    /* lost windows, counted by Skip reason */
    double liters;        /* water used today*/
    int    grants;        /* times it got the pump*/
    int    total_wait;    /* minutes waited for the pump*/
    int    max_wait;
} Section;

// The whole garden. Every field is protected by garden_mtx.
typedef struct {
    int     now;                // current minute (360 = 06:00)
    int     day_over;           // set by the clock at 22:00
    Weather weather;
    double  humidity;           // greenhouse humidity, %
    int     active_sprinklers;  // sprinklers running now
    int     max_active;         // most at once: must stay 1
    double  pump_busy;          // minutes the pump has run
    Section s[NUM_SECTIONS];
} Garden;

extern Garden g;
extern pthread_mutex_t garden_mtx;

void garden_init(void);
void garden_destroy(void);

/* Greenhouse rule: humidity below 50% -> 2 waterings, otherwise 1, but
 * never fewer than already done. The caller must hold garden_mtx. */
void decide_greenhouse(char *msg, size_t len);

void *section_thread(void *arg);    //arg = the section number 
void *sensor_thread(void *arg);
void *clock_thread(void *arg);

#endif
