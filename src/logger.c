/*
 * logger.c - the logger (the producer-consumer problem).
 *
 * Every thread is a producer: it puts its messages into a buffer with 64
 * slots. One logger thread is the consumer: it takes the messages out in
 * order and prints them. So printing never slows down a sprinkler, and
 * lines from different threads never get mixed up.
 *
 *   log_empty  counting semaphore (64)  free slots: a producer waits when 0
 *   log_full   counting semaphore (0)   messages: the logger waits when 0
 *   log_mtx    mutex                    protects the buffer and its indexes
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "logger.h"

#define LOG_SLOTS 64

enum { EVENT, NOTE, STOP };      // EVENT lines are hidden by --quiet

typedef struct {
    int         kind;
    int         time;
    const char *code;            // colour code, or NULL
    char        text[LOG_LEN];
} Message;

static Message buffer[LOG_SLOTS];
static int head = 0;             // next slot to read
static int tail = 0;             // next slot to write
static pthread_mutex_t log_mtx;
static sem_t log_empty;
static sem_t log_full;
static FILE *log_file;           // only the logger thread writes to it

void logger_init(void)
{
    init_mutex(&log_mtx);
    init_sem(&log_empty, LOG_SLOTS);     // all slots are free
    init_sem(&log_full, 0);              // nothing to print yet

    log_file = fopen("output/watering_log.txt", "w");
    if (log_file == NULL) {
        perror("output/watering_log.txt");
        exit(1);
    }
}

void logger_destroy(void)
{
    pthread_mutex_destroy(&log_mtx);
    sem_destroy(&log_empty);
    sem_destroy(&log_full);
    fclose(log_file);
}

// Producer: put one message into the buffer.
static void put(int kind, int time, const char *code, const char *text)
{
    wait_sem(&log_empty);                // wait for a free slot

    lock(&log_mtx);
    buffer[tail].kind = kind;
    buffer[tail].time = time;
    buffer[tail].code = code;
    snprintf(buffer[tail].text, LOG_LEN, "%s", text);
    tail = (tail + 1) % LOG_SLOTS;
    unlock(&log_mtx);

    post_sem(&log_full);                 // one more message to print
}

void log_event(int time, const char *fmt, ...)
{
    char text[LOG_LEN];
    va_list args;

    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    put(EVENT, time, NULL, text);
}

void log_note(int time, const char *code, const char *fmt, ...)
{
    char text[LOG_LEN];
    va_list args;

    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    put(NOTE, time, code, text);
}

void log_stop(void)
{
    put(STOP, DAY_END, NULL, "__STOP__");
}

/* Consumer: the logger thread. */
void *logger_thread(void *arg)
{
    Message m;
    char t[8];
    (void)arg;

    while (1) {
        wait_sem(&log_full);             // sleep until there is a message

        lock(&log_mtx);
        m = buffer[head];
        head = (head + 1) % LOG_SLOTS;
        unlock(&log_mtx);

        post_sem(&log_empty);            // that slot is free again

        if (m.kind == STOP)              // main's last message
            break;

        hhmm(m.time, t);
        fprintf(log_file, "[%s] %s\n", t, m.text);

        if (m.kind == NOTE || !opt.quiet) {
            if (m.code != NULL)
                printf("%s[%s] %s%s\n", color(m.code), t, m.text, color(RESET));
            else
                printf("[%s] %s\n", t, m.text);
        }
    }
    fflush(stdout);
    return NULL;
}
