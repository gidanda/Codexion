#include "codexion.h"
#include "coder_conditions.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

static t_sim *current;
static pthread_cond_t ready_condition = PTHREAD_COND_INITIALIZER;
static int signals[8];
static int broadcasts[10];
static int wakes[8];
static int ready;

/* Only dongle_access.c and simulation.c replace the notification APIs. */
int test_neighbor_signal(pthread_cond_t *condition)
{
    int i;

    for (i = 0; i < current->config.number_of_coders; i++)
        if (condition == &current->coders[i].resource_condition)
        {
            signals[i]++;
            return pthread_cond_signal(condition);
        }
    assert(0 && "resource signal used a shared condition");
    return EINVAL;
}

int test_stop_broadcast(pthread_cond_t *condition)
{
    int i;

    if (condition == &current->condition)
        i = 8;
    else if (condition == &current->initial_condition)
        i = 9;
    else
        for (i = 0; i < current->config.number_of_coders; i++)
            if (condition == &current->coders[i].resource_condition)
                break;
    assert(i == 8 || i == 9 || i < current->config.number_of_coders);
    broadcasts[i]++;
    return pthread_cond_broadcast(condition);
}

typedef struct s_waiter
{
    int index;
    pthread_cond_t *condition;
    int action;
} t_waiter;

static void *waiter(void *arg)
{
    t_waiter *item = arg;
    struct timespec deadline;
    long long now;

    assert(get_action_timing(60000, &now, &deadline));
    assert(pthread_mutex_lock(&current->mutex) == 0);
    ready++;
    assert(pthread_cond_broadcast(&ready_condition) == 0);
    if (item->action)
        assert(!wait_until_locked(current, &deadline));
    else
        while (!current->stopped)
        {
            assert(wait_condition_locked(current, item->condition, &deadline)
                == !current->stopped);
            wakes[item->index]++;
            assert(pthread_cond_broadcast(&ready_condition) == 0);
        }
    assert(pthread_mutex_unlock(&current->mutex) == 0);
    return NULL;
}

static void test_channels(int count, int releaser)
{
    t_config config = {count, 1000, 0, 0, 0, 1, 0, SCHEDULER_EDF};
    t_waiter items[8];
    pthread_t threads[8];
    struct timespec deadline;
    long long now;
    int previous = (releaser + count - 2) % count;
    int next = releaser % count;
    int i;

    current = init_sim(&config);
    assert(current);
    current->coders = calloc((size_t)count, sizeof(t_coder));
    assert(current->coders);
    init_test_coder_conditions(current);
    ready = 0;
    for (i = 0; i < 10; i++)
        broadcasts[i] = 0;
    for (i = 0; i < count + 3; i++)
    {
        signals[i] = 0;
        wakes[i] = 0;
        if (i < count)
        {
            current->coders[i].id = i + 1;
            current->coders[i].sim = current;
            current->coders[i].left = &current->dongles[i];
            current->coders[i].right = &current->dongles[(i + 1) % count];
            items[i] = (t_waiter){i, &current->coders[i].resource_condition, 0};
        }
        else
            items[i] = (t_waiter){i, &current->condition, i == count + 2};
        if (i == count)
            items[i].condition = &current->initial_condition;
        assert(pthread_create(&threads[i], NULL, waiter, &items[i]) == 0);
    }
    assert(get_action_timing(2000, &now, &deadline));
    assert(pthread_mutex_lock(&current->mutex) == 0);
    while (ready != count + 3)
        assert(pthread_cond_timedwait(&ready_condition, &current->mutex,
            &deadline) == 0);
    assert(pthread_mutex_unlock(&current->mutex) == 0);
    if (count > 1)
    {
        assert(pthread_mutex_lock(&current->mutex) == 0);
        current->coders[releaser - 1].left->holder_id = releaser;
        current->coders[releaser - 1].right->holder_id = releaser;
        assert(pthread_mutex_unlock(&current->mutex) == 0);
        assert(release_dongles(&current->coders[releaser - 1]));
    }
    assert(pthread_mutex_lock(&current->mutex) == 0);
    if (count > 1)
    {
        for (i = 0; i < count; i++)
            assert(signals[i] == (i == previous || i == next));
        while (!wakes[previous] || !wakes[next])
            assert(pthread_cond_timedwait(&ready_condition, &current->mutex,
                &deadline) == 0);
    }
    for (i = 0; i < 10; i++)
        assert(broadcasts[i] == 0);
    stop_sim_locked(current, 0);
    for (i = 0; i < count; i++)
        assert(broadcasts[i] == 1);
    assert(broadcasts[8] == 1 && broadcasts[9] == 1);
    assert(pthread_mutex_unlock(&current->mutex) == 0);
    for (i = 0; i < count + 3; i++)
        assert(pthread_join(threads[i], NULL) == 0);
    destroy_sim(current);
}

int main(void)
{
    test_channels(1, 1);
    test_channels(2, 1);
    test_channels(3, 2);
    test_channels(5, 1);
    test_channels(5, 5);
    assert(pthread_cond_destroy(&ready_condition) == 0);
    puts("Neighbor notification, ring boundaries, duplicate suppression and all-channel stop passed.");
    return 0;
}
