/*
 * pump.h - the one water pump and the pump scheduler thread.
 */
#ifndef PUMP_H
#define PUMP_H

#include "common.h"

extern sem_t pump_free;              // binary (1): the pump is free
extern sem_t grant[NUM_SECTIONS];    // binary (0): "section i, your turn"

void pump_init(void);
void pump_destroy(void);
void pump_request(SectionId id, int now);   // join the waiting queue
void pump_stop(void);                       // wake the scheduler so it ends

void *pump_scheduler_thread(void *arg);

#endif
