/*
 * common.h - settings, types and helper functions used by every file.
 */
#ifndef COMMON_H
#define COMMON_H

#include <pthread.h>
#include <semaphore.h>

/* Time is counted in minutes since midnight. */
#define DAY_START   (6 * 60)                /* 06:00 */
#define DAY_END     (22 * 60)               /* 22:00 */
#define DAY_LENGTH  (DAY_END - DAY_START)   /* 960 minutes */
#define MIN_GAP     60                      /* minutes between two waterings */

/* Garden and water settings */
#define NUM_SECTIONS    5
#define TANK_LITERS     100.0       /* default tank size (--tank)            */
#define REFILL_TIME     (14 * 60)   /* the tank is refilled at 14:00 ...     */
#define REFILL_LITERS   40.0        /* ... with 40 liters                    */
#define FLOW_RATE       8.0         /* pump flow: liters per minute          */
#define ABSORB          2.5         /* % soil moisture gained per liter      */
#define CRITICAL_DRY    25.0        /* CRITICAL tank: only soil below this % */
#define RAIN_SOIL_GAIN  4.0         /* % per hour rain adds to outdoor soil  */
#define RAIN_HARVEST    2.0         /* liters per minute rain adds to tank   */
#define HUMIDITY_LIMIT  50.0        /* greenhouse below this -> 2 waterings  */
#define LOG_LEN         160         /* longest log message                   */

/* Terminal colours */
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define CYAN    "\033[36m"
#define BOLD    "\033[1m"
#define RESET   "\033[0m"

typedef enum { FLOWERS, VEGETABLES, FRUITS, HERBS, GREENHOUSE } SectionId;
typedef enum { HOT_SUNNY, CLEAR, CLOUDY, WINDY, RAINY } Weather;
typedef enum { TANK_NORMAL, TANK_LOW, TANK_CRITICAL, TANK_EMPTY } TankState;
typedef enum { FCFS, PRIORITY, AGING } Policy;

extern const char *const WEATHER_NAME[];
extern const char *const TANK_NAME[];
extern const char *const POLICY_NAME[];

/* Command-line options. main() fills them in before any thread starts and
 * nobody changes them later, so threads can read them without a lock. */
typedef struct {
    int         speed_ms;     /* real milliseconds per simulated minute */
    unsigned    seed;         /* random seed for the weather            */
    int         seed_fixed;   /* 1 = the seed was given with --seed     */
    Policy      policy;       /* pump scheduling policy                 */
    double      tank_liters;  /* tank size                              */
    const char *weather;      /* random, demo, rainy or hot             */
    int         quiet;        /* 1 = hide the everyday events           */
    int         color;        /* 1 = the output is a terminal           */
} Options;

extern Options opt;

// Helpers (common.c). They stop the program if a call fails.
void   die(const char *what, int err);
void   lock(pthread_mutex_t *m);
void   unlock(pthread_mutex_t *m);
void   wait_sem(sem_t *s);              // sem_wait, tried again after a signal
void   post_sem(sem_t *s);
void   init_mutex(pthread_mutex_t *m);
void   init_sem(sem_t *s, unsigned value);
void   sim_sleep(double minutes);       // sleep for some simulated minutes
char  *hhmm(int minute, char out[8]);   // 390 -> "06:30"
double clampd(double v, double lo, double hi);
const char *color(const char *code);    // the colour, or "" if not a terminal

#endif
