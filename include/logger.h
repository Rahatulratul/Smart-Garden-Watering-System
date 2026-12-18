/*
 * logger.h - every thread sends its messages to one logger thread.
 *
 * Do not call these while holding a mutex: when the buffer is full the
 * caller has to wait for a free slot.
 */
#ifndef LOGGER_H
#define LOGGER_H

void logger_init(void);           // also opens output/watering_log.txt
void logger_destroy(void);

void log_event(int time, const char *fmt, ...);                  // hidden by --quiet
void log_note(int time, const char *code, const char *fmt, ...); // always shown
void log_stop(void);              // last message: the logger thread ends

void *logger_thread(void *arg);

#endif
