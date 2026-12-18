/*
pump.c - the one water pump and the pump scheduler thread.

The pump is shared like a CPU: a section asks for it, waits in a queue,
and the scheduler picks who goes next.
fcfs      first come, first served
priority  lowest priority number first (Greenhouse 1 ... Herbs 4)
aging     score = (5 - priority) + dryness + minutes waited / 10
(waiting raises the score, so nobody waits forever)
When the tank is CRITICAL, the greenhouse and flowers go first.
pump_free      binary semaphore (1)    the pump is free
request_count  counting semaphore (0)  sections waiting in the queue
grant[i]       binary semaphore (0)    "section i, it is your turn"
queue_mtx      mutex                   protects the queue
 */
#include "garden.h"
#include "logger.h"
#include "pump.h"
#include "tank.h"

sem_t pump_free;
sem_t grant[NUM_SECTIONS];

static sem_t request_count;
static pthread_mutex_t queue_mtx;

// Sections waiting for the pump, in the order they asked (queue_mtx).
static int queue[NUM_SECTIONS];
static int asked_at[NUM_SECTIONS];
static int queue_length = 0;

void pump_init(void)
{
    int i;

    init_mutex(&queue_mtx);
    init_sem(&pump_free, 1);            // the pump starts free
    init_sem(&request_count, 0);        // nobody is waiting yet
    for (i = 0; i < NUM_SECTIONS; i++)
        init_sem(&grant[i], 0);         // no turns given yet
}

void pump_destroy(void)
{
    int i;

    pthread_mutex_destroy(&queue_mtx);
    sem_destroy(&pump_free);
    sem_destroy(&request_count);
    for (i = 0; i < NUM_SECTIONS; i++)
        sem_destroy(&grant[i]);
}

void pump_request(SectionId id, int now)
{
    lock(&queue_mtx);
    queue[queue_length] = id;
    asked_at[queue_length] = now;
    queue_length++;
    unlock(&queue_mtx);

    post_sem(&request_count);           // tell the scheduler someone is waiting
}

void pump_stop(void)
{
    // The scheduler wakes up, finds the queue empty and ends.
    post_sem(&request_count);
}

// Score of a waiting section: the highest score goes first.
static double score(int id, int asked, int now, double dryness)
{
    if (opt.policy == FCFS)
        return -asked;                                  // earliest first
    if (opt.policy == PRIORITY)
        return -SPEC[id].priority * 10000.0 - asked;    // priority, then earliest
    return (5 - SPEC[id].priority) + dryness + (now - asked) / 10.0;     // aging
}

// Position in the queue of the section that goes next. Caller holds queue_mtx.
static int choose(int now, double dryness[], int critical)
{
    int only_vip = 0;
    int best = -1;
    double best_score = 0;
    int k;

    // in a CRITICAL shortage the greenhouse and flowers go first
    if (critical) {
        for (k = 0; k < queue_length; k++) {
            if (queue[k] == GREENHOUSE || queue[k] == FLOWERS)
                only_vip = 1;
        }
    }

    for (k = 0; k < queue_length; k++) {
        int id = queue[k];
        double s;

        if (only_vip && id != GREENHOUSE && id != FLOWERS)
            continue;

        s = score(id, asked_at[k], now, dryness[id]);
        // the higher score wins; on a tie the lower section number wins
        if (best == -1 || s > best_score || (s == best_score && id < queue[best])) {
            best = k;
            best_score = s;
        }
    }
    return best;
}

void *pump_scheduler_thread(void *arg)
{
    (void)arg;

    while (1) {
        double dryness[NUM_SECTIONS];
        int now, critical, pos, id, waited, left, i;

        wait_sem(&pump_free);           // 1. wait until the pump is free
        wait_sem(&request_count);       // 2. wait until a section is waiting

        // read what the policies need from the garden
        lock(&garden_mtx);
        now = g.now;
        for (i = 0; i < NUM_SECTIONS; i++) {
            double d = 5.0 * (SPEC[i].threshold - g.s[i].moisture) / SPEC[i].threshold;
            dryness[i] = clampd(d, 0, 5);
        }
        unlock(&garden_mtx);
        critical = (tank_state() == TANK_CRITICAL);

        // 3. take the next section out of the queue
        lock(&queue_mtx);
        if (queue_length == 0) {        // only main's stop signal finds it empty
            unlock(&queue_mtx);
            break;
        }
        pos = choose(now, dryness, critical);
        id = queue[pos];
        waited = now - asked_at[pos];
        for (i = pos; i < queue_length - 1; i++) {
            queue[i] = queue[i + 1];
            asked_at[i] = asked_at[i + 1];
        }
        queue_length--;
        left = queue_length;
        unlock(&queue_mtx);

        log_event(now, "Pump       -> %-10s (%s, waited %d min, %d still waiting)",
                  SPEC[id].name, POLICY_NAME[opt.policy], waited, left);

        post_sem(&grant[id]);           // 4. tell that section it is its turn
    }
    return NULL;
}
