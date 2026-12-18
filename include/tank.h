/*
 * tank.h - the water tank and the tank monitor thread (low-water alerts).
 */
#ifndef TANK_H
#define TANK_H

#include "common.h"

// The water tank. Every field is protected by tank_mtx.
typedef struct {
    double    capacity;
    double    level;
    double    lowest;        // lowest level of the day ...       */
    int       lowest_time;   // ... and when it happened          */
    double    refilled;      // liters from the 14:00 refill      */
    double    harvested;     // liters from rain                  */
    double    used;          // liters given to the sprinklers    */
    TankState state;
    double    empty_need;    // request that did not fit (EMPTY)  */
    int       alerts;        // times the state got worse         */
} Tank;

extern Tank tank;
extern pthread_mutex_t tank_mtx;

void      tank_init(void);                      // also opens output/alerts.log
void      tank_destroy(void);
int       tank_take(double liters, int now);    // 1 = done, 0 = not enough water
double    tank_add(double liters, int now, int rain);   // returns liters added
TankState tank_state(void);
double    shortage_factor(TankState s);         // 1.0, 0.75, 0.6 or 0

void *tank_monitor_thread(void *arg);
void  tank_monitor_stop(void);                  // wake the monitor so it ends

#endif
