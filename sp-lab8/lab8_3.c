#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum
{
    NUM_PHILOSOPHERS = 5,
    DEFAULT_MEALS = 3
};

static const long DEFAULT_THINK_MIN_MS = 100L;
static const long DEFAULT_THINK_MAX_MS = 350L;
static const long DEFAULT_EAT_MIN_MS = 100L;
static const long DEFAULT_EAT_MAX_MS = 350L;
static const long DEFAULT_TIMEOUT_MS = 2000L;
static const long POLL_STEP_MS = 5L;
static const long SYNC_HOLD_GAP_MS = 80L;

typedef struct
{
    int sync_start;
    int ordered_forks;
    int meals;
    long think_min_ms;
    long think_max_ms;
    long eat_min_ms;
    long eat_max_ms;
    long timeout_ms;
} Config;

typedef struct
{
    pthread_mutex_t mtx;
    pthread_cond_t cv;
    int arrived;
    int target;
} StartBarrier;

typedef struct
{
    Config cfg;
    pthread_mutex_t forks[NUM_PHILOSOPHERS];
    pthread_mutex_t log_state_mutex; /* Leaf lock: never acquire forks while holding this. */
    char fork_state[NUM_PHILOSOPHERS + 1];
    int forks_held[NUM_PHILOSOPHERS];
    int deadlock_events;
    int deadlock_active;
    int finished_count;
    int asleep_count;
    StartBarrier start_barrier;
} Simulation;

typedef struct
{
    int index;
    Simulation *sim;
} PhilosopherArg;

static void sleep_ms(long ms)
{
    if (ms <= 0L)
    {
        return;
    }

    struct timespec req;
    req.tv_sec = ms / 1000L;
    req.tv_nsec = (ms % 1000L) * 1000000L;

    struct timespec rem;
    while (nanosleep(&req, &rem) == -1 && errno == EINTR)
    {
        req = rem;
    }
}

static long monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static long random_range_ms(unsigned int *seed, long min_ms, long max_ms)
{
    if (max_ms <= min_ms)
    {
        return min_ms;
    }
    long span = max_ms - min_ms + 1L;
    return min_ms + (long)rand_r(seed) % span;
}

/* Portable POSIX barrier implemented via mutex + condition variable. */
static void start_barrier_wait(StartBarrier *b)
{
    pthread_mutex_lock(&b->mtx);
    b->arrived++;
    if (b->arrived >= b->target)
    {
        pthread_cond_broadcast(&b->cv);
    }
    else
    {
        while (b->arrived < b->target)
        {
            pthread_cond_wait(&b->cv, &b->mtx);
        }
    }
    pthread_mutex_unlock(&b->mtx);
}

/* Must be called while holding sim->log_state_mutex. */
static void log_event_locked(const Simulation *sim, const char *fmt, ...)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);

    struct tm local_tm;
    localtime_r(&ts.tv_sec, &local_tm);
    long ms = ts.tv_nsec / 1000000L;

    printf("%02d:%02d:%02d.%03ld ",
           local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec, ms);

    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);

    printf("\nСтан виделок %s\n", sim->fork_state);
    fflush(stdout);
}

/* Check whether all 5 philosophers simultaneously hold exactly 1 fork. */
static void check_deadlock_locked(Simulation *sim)
{
    for (int k = 0; k < NUM_PHILOSOPHERS; k++)
    {
        if (sim->forks_held[k] != 1)
        {
            return;
        }
    }

    if (!sim->deadlock_active)
    {
        sim->deadlock_active = 1;
        sim->deadlock_events++;
        printf("[УВАГА] Зафіксовано взаємне блокування (deadlock): усі 5 філософів тримають по 1 виделці (%s).\n",
               sim->fork_state);
        fflush(stdout);
    }
}

/*
 * Acquire fork_idx using trylock + bounded polling up to timeout_ms.
 * Returns 0 on success, -1 on timeout.
 */
static int try_acquire_fork(Simulation *sim, int phil_idx, int fork_idx,
                            const char *side_label, long timeout_ms)
{
    int phil_id = phil_idx + 1;
    int fork_id = fork_idx + 1;
    long deadline = monotonic_ms() + timeout_ms;
    int logged_busy = 0;

    for (;;)
    {
        int rc = pthread_mutex_trylock(&sim->forks[fork_idx]);
        if (rc == 0)
        {
            pthread_mutex_lock(&sim->log_state_mutex);
            sim->fork_state[fork_idx] = 'X';
            sim->forks_held[phil_idx]++;
            log_event_locked(sim, "Філософ %d узяв виделку %d (%s).",
                             phil_id, fork_id, side_label);
            check_deadlock_locked(sim);
            pthread_mutex_unlock(&sim->log_state_mutex);
            return 0;
        }

        if (rc != EBUSY)
        {
            fprintf(stderr, "Помилка pthread_mutex_trylock: %s\n", strerror(rc));
            return -1;
        }

        if (!logged_busy)
        {
            pthread_mutex_lock(&sim->log_state_mutex);
            log_event_locked(sim, "Філософ %d не зміг узяти виделку %d (%s), очікує.",
                             phil_id, fork_id, side_label);
            pthread_mutex_unlock(&sim->log_state_mutex);
            logged_busy = 1;
        }

        long now = monotonic_ms();
        long remaining = deadline - now;
        if (remaining <= 0L)
        {
            return -1;
        }

        long step = remaining < POLL_STEP_MS ? remaining : POLL_STEP_MS;
        sleep_ms(step);
    }
}

static void *philosopher_fn(void *arg)
{
    const PhilosopherArg *parg = (const PhilosopherArg *)arg;
    int idx = parg->index;
    int id = idx + 1;
    Simulation *sim = parg->sim;

    int left = idx;
    int right = (idx + 1) % NUM_PHILOSOPHERS;

    int first = left;
    int second = right;
    const char *first_side = "ліву";
    const char *second_side = "праву";

    if (sim->cfg.ordered_forks && right < left)
    {
        first = right;
        second = left;
        first_side = "праву";
        second_side = "ліву";
    }

    unsigned int seed = (unsigned int)time(NULL) ^
                        ((unsigned int)getpid() << 8) ^
                        (unsigned int)id;

    if (sim->cfg.sync_start)
    {
        start_barrier_wait(&sim->start_barrier);
    }

    for (int meal = 1; meal <= sim->cfg.meals; meal++)
    {
        if (!(sim->cfg.sync_start && meal == 1))
        {
            long think_ms = random_range_ms(&seed, sim->cfg.think_min_ms, sim->cfg.think_max_ms);
            pthread_mutex_lock(&sim->log_state_mutex);
            log_event_locked(sim, "Філософ %d почав думати (%ld мс).", id, think_ms);
            pthread_mutex_unlock(&sim->log_state_mutex);
            sleep_ms(think_ms);
        }

        if (try_acquire_fork(sim, idx, first, first_side, sim->cfg.timeout_ms) != 0)
        {
            pthread_mutex_lock(&sim->log_state_mutex);
            sim->asleep_count++;
            log_event_locked(sim, "Філософ %d не зміг узяти виделку %d (%s) за %ld мс і засинає.",
                             id, first + 1, first_side, sim->cfg.timeout_ms);
            pthread_mutex_unlock(&sim->log_state_mutex);
            return NULL;
        }

        if (sim->cfg.sync_start && meal == 1)
        {
            sleep_ms(SYNC_HOLD_GAP_MS);
        }

        if (try_acquire_fork(sim, idx, second, second_side, sim->cfg.timeout_ms) != 0)
        {
            pthread_mutex_lock(&sim->log_state_mutex);
            sim->fork_state[first] = 'O';
            sim->forks_held[idx] = 0;
            sim->deadlock_active = 0;
            sim->asleep_count++;
            log_event_locked(sim,
                             "Філософ %d не зміг ухопити обидві виделки за %ld мс, кладе виделку %d (%s) і засинає.",
                             id, sim->cfg.timeout_ms, first + 1, first_side);
            pthread_mutex_unlock(&sim->log_state_mutex);

            pthread_mutex_unlock(&sim->forks[first]);
            return NULL;
        }

        long eat_ms = random_range_ms(&seed, sim->cfg.eat_min_ms, sim->cfg.eat_max_ms);
        pthread_mutex_lock(&sim->log_state_mutex);
        log_event_locked(sim, "Філософ %d почав їсти (порція %d/%d, %ld мс).",
                         id, meal, sim->cfg.meals, eat_ms);
        pthread_mutex_unlock(&sim->log_state_mutex);

        sleep_ms(eat_ms);

        pthread_mutex_lock(&sim->log_state_mutex);
        sim->fork_state[first] = 'O';
        sim->fork_state[second] = 'O';
        sim->forks_held[idx] = 0;
        sim->deadlock_active = 0;
        log_event_locked(sim, "Філософ %d закінчив їсти (порція %d/%d) і поклав обидві виделки.",
                         id, meal, sim->cfg.meals);
        pthread_mutex_unlock(&sim->log_state_mutex);

        pthread_mutex_unlock(&sim->forks[second]);
        pthread_mutex_unlock(&sim->forks[first]);
    }

    pthread_mutex_lock(&sim->log_state_mutex);
    sim->finished_count++;
    log_event_locked(sim, "Філософ %d доїв усю лапшу і вийшов із-за столу.", id);
    pthread_mutex_unlock(&sim->log_state_mutex);

    return NULL;
}

static void print_usage(const char *prog_name)
{
    printf("Використання: %s [ПАРАМЕТРИ]\n"
           "\n"
           "Параметри:\n"
           "  --sync-start  Синхронний старт усіх філософів (відтворення deadlock)\n"
           "  --ordered     Ієрархічне захоплення виделок min -> max (запобігання deadlock)\n"
           "  -h, --help    Показати цю довідку\n",
           prog_name);
}

static int parse_args(int argc, char *argv[], Config *cfg, int *show_help)
{
    *show_help = 0;
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)
        {
            *show_help = 1;
            return 0;
        }
        if (strcmp(argv[i], "--sync-start") == 0)
        {
            cfg->sync_start = 1;
            continue;
        }
        if (strcmp(argv[i], "--ordered") == 0)
        {
            cfg->ordered_forks = 1;
            continue;
        }
        fprintf(stderr, "Невідомий параметр: %s\n", argv[i]);
        return -1;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    Config cfg = {
        .sync_start = 0,
        .ordered_forks = 0,
        .meals = DEFAULT_MEALS,
        .think_min_ms = DEFAULT_THINK_MIN_MS,
        .think_max_ms = DEFAULT_THINK_MAX_MS,
        .eat_min_ms = DEFAULT_EAT_MIN_MS,
        .eat_max_ms = DEFAULT_EAT_MAX_MS,
        .timeout_ms = DEFAULT_TIMEOUT_MS,
    };

    int show_help = 0;
    if (parse_args(argc, argv, &cfg, &show_help) != 0)
    {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }
    if (show_help)
    {
        print_usage(argv[0]);
        return EXIT_SUCCESS;
    }

    Simulation sim;
    memset(&sim, 0, sizeof(sim));
    sim.cfg = cfg;
    memset(sim.fork_state, 'O', NUM_PHILOSOPHERS);
    sim.fork_state[NUM_PHILOSOPHERS] = '\0';

    for (int i = 0; i < NUM_PHILOSOPHERS; i++)
    {
        if (pthread_mutex_init(&sim.forks[i], NULL) != 0)
        {
            fprintf(stderr, "Помилка ініціалізації м'ютекса виделки %d\n", i + 1);
            return EXIT_FAILURE;
        }
    }
    if (pthread_mutex_init(&sim.log_state_mutex, NULL) != 0)
    {
        fprintf(stderr, "Помилка ініціалізації м'ютекса логування\n");
        return EXIT_FAILURE;
    }

    pthread_mutex_init(&sim.start_barrier.mtx, NULL);
    pthread_cond_init(&sim.start_barrier.cv, NULL);
    sim.start_barrier.arrived = 0;
    sim.start_barrier.target = NUM_PHILOSOPHERS;

    pthread_t threads[NUM_PHILOSOPHERS];
    PhilosopherArg args[NUM_PHILOSOPHERS];

    for (int i = 0; i < NUM_PHILOSOPHERS; i++)
    {
        args[i].index = i;
        args[i].sim = &sim;
        int rc = pthread_create(&threads[i], NULL, philosopher_fn, &args[i]);
        if (rc != 0)
        {
            fprintf(stderr, "Помилка pthread_create (філософ %d): %s\n",
                    i + 1, strerror(rc));
            return EXIT_FAILURE;
        }
    }

    for (int i = 0; i < NUM_PHILOSOPHERS; i++)
    {
        pthread_join(threads[i], NULL);
    }

    for (int i = 0; i < NUM_PHILOSOPHERS; i++)
    {
        pthread_mutex_destroy(&sim.forks[i]);
    }
    pthread_mutex_destroy(&sim.log_state_mutex);
    pthread_mutex_destroy(&sim.start_barrier.mtx);
    pthread_cond_destroy(&sim.start_barrier.cv);

    printf("\n--- Підсумок симуляції ---\n");
    printf("Режим: %s | Старт: %s\n",
           cfg.ordered_forks ? "ієрархічне захоплення (min -> max)"
                             : "класичний (спочатку ліва, потім права)",
           cfg.sync_start ? "синхронний (--sync-start)" : "незалежний");
    printf("Завершили трапезу: %d/%d | Заснули через таймаут: %d/%d | Зафіксовано deadlock: %d\n",
           sim.finished_count, NUM_PHILOSOPHERS,
           sim.asleep_count, NUM_PHILOSOPHERS,
           sim.deadlock_events);

    return EXIT_SUCCESS;
}
