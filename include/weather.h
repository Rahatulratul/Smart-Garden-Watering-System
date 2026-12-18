/*
 * weather.h - the weather thread and the weather effects.
 */
#ifndef WEATHER_H
#define WEATHER_H

#include "common.h"

double water_factor(Weather w, int indoor);   // how much water a watering needs
double dry_factor(Weather w, int indoor);     // how fast the soil dries
int    weather_name_ok(const char *name);     // random, demo, rainy or hot

void  weather_start(void);                    // the 06:00 weather (before the threads)
void *weather_thread(void *arg);

#endif
