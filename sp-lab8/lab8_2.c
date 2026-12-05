#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum
{
    NUM_WORKERS = 3,
    LINES_PER_WORKER = 3
};

static const long WORKER_STEP_MS = 250L;
static const unsigned int INF_THREAD_DELAY_SEC = 1u;
static const unsigned int MAIN_PAUSE_SEC = 2u;

typedef struct
{
    int id;
    const char *message;
    int line_count;
} WorkerArgs;

/* Sleep for ms milliseconds, resuming on EINTR. */
static void sleep_ms(long ms)
{
    struct timespec req;
    req.tv_sec = ms / 1000L;
    req.tv_nsec = (ms % 1000L) * 1000000L;

    struct timespec rem;
    while (nanosleep(&req, &rem) == -1 && errno == EINTR)
    {
        req = rem;
    }
}

/* Print assigned lines with thread ID and exit cleanly. */
static void *worker_thread_fn(void *arg)
{
    const WorkerArgs *data = (const WorkerArgs *)arg;

    for (int i = 1; i <= data->line_count; i++)
    {
        printf("Потік %d: %s (рядок %d)\n", data->id, data->message, i);
        fflush(stdout);
        sleep_ms(WORKER_STEP_MS);
    }

    return NULL;
}

/* Run infinite loop with periodic delay; cancellation happens cleanly at sleep(). */
static void *infinite_thread_fn(void *arg)
{
    unsigned int delay_sec = *(const unsigned int *)arg;

    pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL);
    pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, NULL);

    for (;;)
    {
        int old_state = PTHREAD_CANCEL_ENABLE;
        pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old_state);
        printf("Потік 4 працює і робить затримку...\n");
        fflush(stdout);
        pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, &old_state);

        sleep(delay_sec);
    }

    return NULL;
}

int main(void)
{
    const WorkerArgs worker_args[NUM_WORKERS] = {
        {1, "Перше текстове повідомлення", LINES_PER_WORKER},
        {2, "Друге текстове повідомлення", LINES_PER_WORKER},
        {3, "Третє текстове повідомлення", LINES_PER_WORKER},
    };

    pthread_t workers[NUM_WORKERS];
    int created_workers = 0;

    for (int i = 0; i < NUM_WORKERS; i++)
    {
        int rc = pthread_create(&workers[i], NULL, worker_thread_fn,
                                (void *)&worker_args[i]);
        if (rc != 0)
        {
            fprintf(stderr, "Помилка pthread_create (потік %d): %s\n",
                    i + 1, strerror(rc));
            for (int j = 0; j < created_workers; j++)
            {
                pthread_join(workers[j], NULL);
            }
            return EXIT_FAILURE;
        }
        created_workers++;
    }

    unsigned int inf_delay = INF_THREAD_DELAY_SEC;
    pthread_t inf_thread;
    int rc = pthread_create(&inf_thread, NULL, infinite_thread_fn, &inf_delay);
    if (rc != 0)
    {
        fprintf(stderr, "Помилка pthread_create (потік 4): %s\n", strerror(rc));
        for (int j = 0; j < created_workers; j++)
        {
            pthread_join(workers[j], NULL);
        }
        return EXIT_FAILURE;
    }

    sleep(MAIN_PAUSE_SEC);

    printf("\n[Головний потік]: Минуло %u секунди. Примусове скасування 4-го потоку (pthread_cancel)...\n",
           MAIN_PAUSE_SEC);
    fflush(stdout);

    rc = pthread_cancel(inf_thread);
    if (rc != 0)
    {
        fprintf(stderr, "Помилка pthread_cancel: %s\n", strerror(rc));
    }

    for (int i = 0; i < NUM_WORKERS; i++)
    {
        rc = pthread_join(workers[i], NULL);
        if (rc != 0)
        {
            fprintf(stderr, "Помилка pthread_join (потік %d): %s\n",
                    i + 1, strerror(rc));
            return EXIT_FAILURE;
        }
    }

    void *cancel_status = NULL;
    rc = pthread_join(inf_thread, &cancel_status);
    if (rc != 0)
    {
        fprintf(stderr, "Помилка pthread_join (потік 4): %s\n", strerror(rc));
        return EXIT_FAILURE;
    }

    printf("\n--- Результат перевірки статусу 4-го потоку ---\n");
    if (cancel_status == PTHREAD_CANCELED)
    {
        printf("[УСПІХ]: Статус 4-го потоку дорівнює PTHREAD_CANCELED.\n");
        return EXIT_SUCCESS;
    }

    printf("[ПОМИЛКА]: Статус 4-го потоку НЕ дорівнює PTHREAD_CANCELED.\n");
    return EXIT_FAILURE;
}
