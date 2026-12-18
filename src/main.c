/*
 * main.c - Smart Garden Watering System
 *
 * "I saw a girl with a golden heart, and by the way, she is my mother."
 *
 * Reads the options, starts the 11 threads, waits for them to finish,
 * prints the report and cleans up.
 */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "common.h"
#include "garden.h"
#include "logger.h"
#include "pump.h"
#include "stats.h"
#include "tank.h"
#include "weather.h"

Options opt;

static void print_help(const char *program)
{
    printf("Usage: %s [options]\n", program);
    printf("  --speed MS       real milliseconds per simulated minute (1-1000, default 25)\n");
    printf("  --seed N         the same seed gives the same weather\n");
    printf("  --policy NAME    pump policy: fcfs, priority or aging (default aging)\n");
    printf("  --tank LITERS    tank size (default 100)\n");
    printf("  --weather NAME   random (default), demo, rainy or hot\n");
    printf("  -q, --quiet      show only the hourly lines, alerts and the report\n");
    printf("  -h, --help       show this help\n");
}

static int bad_value(const char *name, const char *value, const char *expected)
{
    fprintf(stderr, "Error: wrong value '%s' for %s (expected %s)\n", value, name, expected);
    return -1;
}

// Returns 0 to run, 1 after --help, -1 if an option is wrong.
static int read_options(int argc, char *argv[])
{
    int i;

    opt.speed_ms = 25;
    opt.seed = (unsigned)time(NULL);
    opt.policy = AGING;
    opt.tank_liters = TANK_LITERS;
    opt.weather = "random";
    opt.color = isatty(1);

    for (i = 1; i < argc; i++) {
        const char *name = argv[i];
        const char *value = "";
        char *end;

        if (i + 1 < argc)
            value = argv[i + 1];

        if (strcmp(name, "-h") == 0 || strcmp(name, "--help") == 0) {
            print_help(argv[0]);
            return 1;
        }
        if (strcmp(name, "-q") == 0 || strcmp(name, "--quiet") == 0) {
            opt.quiet = 1;
            continue;
        }

        if (strcmp(name, "--speed") == 0) {
            long n = strtol(value, &end, 10);
            if (end == value || *end != '\0' || n < 1 || n > 1000)
                return bad_value(name, value, "1 to 1000");
            opt.speed_ms = (int)n;
        } else if (strcmp(name, "--seed") == 0) {
            unsigned long n = strtoul(value, &end, 10);
            if (end == value || *end != '\0' || value[0] == '-' || n > UINT_MAX)
                return bad_value(name, value, "a whole number");
            opt.seed = (unsigned)n;
            opt.seed_fixed = 1;
        } else if (strcmp(name, "--policy") == 0) {
            if (strcmp(value, "fcfs") == 0)
                opt.policy = FCFS;
            else if (strcmp(value, "priority") == 0)
                opt.policy = PRIORITY;
            else if (strcmp(value, "aging") == 0)
                opt.policy = AGING;
            else
                return bad_value(name, value, "fcfs, priority or aging");
        } else if (strcmp(name, "--tank") == 0) {
            double liters = strtod(value, &end);
            if (end == value || *end != '\0' || liters < 1 || liters > 100000)
                return bad_value(name, value, "liters from 1 to 100000");
            opt.tank_liters = liters;
        } else if (strcmp(name, "--weather") == 0) {
            if (!weather_name_ok(value))
                return bad_value(name, value, "random, demo, rainy or hot");
            opt.weather = value;
        } else {
            fprintf(stderr, "Error: unknown option '%s' (try --help)\n", name);
            return -1;
        }
        i++;        // skip the value we just used
    }
    return 0;
}

static void print_banner(void)
{
    printf("========================================================================\n");
    printf("%s%s   SMART GARDEN WATERING SYSTEM  -  one simulated day (06:00-22:00)%s\n",
           color(BOLD), color(GREEN), color(RESET));
    printf("   C  |  POSIX threads  |  POSIX semaphores  |  mutex locks\n");
    printf("------------------------------------------------------------------------\n");
    printf("%s%s   \"I saw a girl with a golden heart, and by the way, she is my mother.\"%s\n",
           color(BOLD), color(YELLOW), color(RESET));
    printf("========================================================================\n");

    printf("Policy %s | Weather %s | Seed %u", POLICY_NAME[opt.policy], opt.weather, opt.seed);
    if (!opt.seed_fixed)
        printf(" (use --seed %u to repeat this day)", opt.seed);
    printf("\nTank %.0f L, refill +%.0f L at 14:00 | %d ms per minute (day takes ~%.0f s)\n\n",
           opt.tank_liters, REFILL_LITERS, opt.speed_ms, DAY_LENGTH * opt.speed_ms / 1000.0);
}

static void start_thread(pthread_t *thread, void *(*function)(void *), void *arg)
{
    int result = pthread_create(thread, NULL, function, arg);
    if (result != 0)
        die("pthread_create", result);
}

static void join_thread(pthread_t thread)
{
    int result = pthread_join(thread, NULL);
    if (result != 0)
        die("pthread_join", result);
}

int main(int argc, char *argv[])
{
    pthread_t logger_id, monitor_id, scheduler_id, clock_id, sensor_id, weather_id;
    pthread_t section_id[NUM_SECTIONS];
    int number[NUM_SECTIONS];
    int i, result;

    result = read_options(argc, argv);
    if (result == 1)
        return 0;                       //help was shown 
    if (result == -1)
        return 1;                       //wrong option

    if (mkdir("output", 0755) == -1 && errno != EEXIST) {
        perror("output");
        return 1;
    }

    print_banner();
    fflush(stdout);                     // from now on only the logger prints

    //create the mutexes and semaphores, and set up 06:00
    garden_init();
    tank_init();
    pump_init();
    logger_init();
    weather_start();

    // start the 11 threads
    start_thread(&logger_id, logger_thread, NULL);
    start_thread(&monitor_id, tank_monitor_thread, NULL);
    start_thread(&scheduler_id, pump_scheduler_thread, NULL);
    start_thread(&clock_id, clock_thread, NULL);
    start_thread(&sensor_id, sensor_thread, NULL);
    start_thread(&weather_id, weather_thread, NULL);
    for (i = 0; i < NUM_SECTIONS; i++) {
        number[i] = i;
        start_thread(&section_id[i], section_thread, &number[i]);
    }

    // wait for the threads, in this order
    join_thread(clock_id);              // the clock ends at 22:00
    join_thread(sensor_id);
    join_thread(weather_id);
    for (i = 0; i < NUM_SECTIONS; i++)
        join_thread(section_id[i]);

    pump_stop();                        // nobody needs the pump any more
    join_thread(scheduler_id);
    tank_monitor_stop();                // the tank will not change any more
    join_thread(monitor_id);
    log_stop();                         // the logger prints what is left, then ends
    join_thread(logger_id);

    // only main is left, so the report needs no locks
    print_report();
    write_csv();
    logger_destroy();
    pump_destroy();
    tank_destroy();
    garden_destroy();
    return 0;
}
