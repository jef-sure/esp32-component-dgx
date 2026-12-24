/*
 * One task allocates blocks, another frees them, so both want the same lock
 * of the heap of the computer, and the tick switches them anywhere. The
 * variable CASE names who allocates and the priorities:
 *   prio    malloc() of the program, the task that frees is of a higher priority;
 *   libc    strdup(), a malloc() inside the C library, priorities as in prio;
 *   equal   strdup(), both tasks of one priority.
 * The program ends with 0 when both have gone on to the end, with 1 when one
 * has stopped; when the ticks have stopped it does not end, and check.sh ends it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SLOTS   64
#define PERIODS 8

static void *volatile    slot[SLOTS];
static volatile unsigned made, freed;
static char              text[6000]; /* over what a thread keeps for itself without the lock */
static bool              by_libc, higher;

static void maker(void *arg)
{
    for (unsigned i = 0;; ++i) {
        void *p = by_libc ? strdup(text) : malloc(sizeof(text));
        free(__atomic_exchange_n(&slot[i % SLOTS], p, __ATOMIC_ACQ_REL));
        ++made;
    }
}

static void taker(void *arg)
{
    for (unsigned i = 0;; ++i) {
        void *p = __atomic_exchange_n(&slot[i % SLOTS], NULL, __ATOMIC_ACQ_REL);
        if (p) free(p), ++freed;
        if (higher && i % SLOTS == 0) vTaskDelay(1);
    }
}

void app_main(void)
{
    const char *name = getenv("CASE");
    if (!name) exit(2);
    memset(text, 'x', sizeof(text) - 1);
    by_libc = strcmp(name, "prio") != 0;
    higher  = strcmp(name, "equal") != 0;
    vTaskPrioritySet(NULL, 10);
    xTaskCreate(maker, "maker", 8192, NULL, 2, NULL);
    xTaskCreate(taker, "taker", 8192, NULL, higher ? 3 : 2, NULL);
    int ok = 1;
    for (int i = 0; i < PERIODS; ++i) {
        const unsigned m = made, f = freed;
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (made == m || freed == f) ok = 0;
    }
    printf("%s: %u made, %u freed: %s\n", name, made, freed, ok ? "ok" : "a task has stopped");
    fflush(stdout);
    _Exit(!ok);
}
