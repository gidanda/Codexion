#include "codexion.h"
#include "coder_conditions.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

typedef struct s_worker
{
	t_coder	*coder;
	int		result;
	int		*position;
	int		*order;
}	t_worker;

static t_sim	*fixture(t_scheduler scheduler, long long cooldown)
{
	t_config	config = {2, 1000, 0, 0, 0, 1, cooldown, scheduler};
	t_sim		*sim = init_sim(&config);
	struct timespec unused;
	int			i;

	assert(sim);
	assert(get_action_timing(0, &sim->start_time, &unused));
	sim->started = 1;
	sim->initial_requests_registered = 2;
	sim->coders = malloc(2 * sizeof(t_coder));
	assert(sim->coders);
	for (i = 0; i < 2; i++)
		sim->coders[i] = (t_coder){.id = i + 1, .sim = sim,
			.left = &sim->dongles[i], .right = &sim->dongles[1 - i],
			.request = {i + 1, 0, 0}, .initial_request_done = 1};
	init_test_coder_conditions(sim);
	return (sim);
}

static void	*worker_routine(void *arg)
{
	t_worker	*worker = arg;
	t_sim		*sim = worker->coder->sim;

	worker->result = take_dongles(worker->coder);
	if (worker->result && worker->order)
	{
		assert(pthread_mutex_lock(&sim->mutex) == 0);
		worker->order[(*worker->position)++] = worker->coder->id;
		assert(pthread_mutex_unlock(&sim->mutex) == 0);
		assert(release_dongles(worker->coder));
	}
	return (NULL);
}

static void	wait_for_queue(t_sim *sim, int size)
{
	int	ready;
	int	i;

	for (i = 0; i < 1000; i++)
	{
		assert(pthread_mutex_lock(&sim->mutex) == 0);
		ready = sim->dongles[0].requests.size == size
			&& sim->dongles[1].requests.size == size;
		assert(pthread_mutex_unlock(&sim->mutex) == 0);
		if (ready)
			return ;
		usleep(1000);
	}
	assert(0 && "request queue did not reach expected size");
}

static void	assert_empty(t_sim *sim)
{
	int	i;

	for (i = 0; i < 2; i++)
	{
		assert(sim->dongles[i].requests.size == 0);
		assert(sim->dongles[i].requests.items[0] == NULL);
		assert(sim->dongles[i].requests.items[1] == NULL);
	}
}

static void	test_order(t_scheduler scheduler, int first, int equal_deadline)
{
	t_sim		*sim = fixture(scheduler, 0);
	int			order[2] = {0, 0};
	int			position = 0;
	t_worker	workers[2] = {{&sim->coders[0], 0, &position, order},
		{&sim->coders[1], 0, &position, order}};
	pthread_t	threads[2];

	sim->coders[0].last_compile_start = sim->start_time;
	sim->coders[1].last_compile_start = sim->start_time - 100;
	if (equal_deadline)
		sim->coders[1].last_compile_start = sim->start_time;
	sim->dongles[0].holder_id = 99;
	sim->dongles[1].holder_id = 99;
	assert(pthread_create(&threads[0], NULL, worker_routine,
			&workers[first - 1]) == 0);
	wait_for_queue(sim, 1);
	assert(pthread_create(&threads[1], NULL, worker_routine,
			&workers[2 - first]) == 0);
	wait_for_queue(sim, 2);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(sim->next_arrival_order == 2);
	assert(lock_dongles(&sim->coders[0]));
	sim->dongles[0].holder_id = 0;
	sim->dongles[1].holder_id = 0;
	assert(unlock_dongles(&sim->coders[0]));
	assert(pthread_cond_signal(&sim->coders[0].resource_condition) == 0);
	assert(pthread_cond_signal(&sim->coders[1].resource_condition) == 0);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_join(threads[0], NULL) == 0);
	assert(pthread_join(threads[1], NULL) == 0);
	assert(workers[0].result && workers[1].result);
	assert(position == 2);
	if (scheduler == SCHEDULER_EDF && !equal_deadline)
		first = 2;
	assert(order[0] == first);
	assert(order[1] == 3 - first);
	assert(sim->next_arrival_order == 2 && !sim->failed);
	assert_empty(sim);
	assert(!sim->dongles[0].holder_id && !sim->dongles[1].holder_id);
	destroy_sim(sim);
}

static void	test_stop(int cooldown, int failed)
{
	t_sim		*sim = fixture(SCHEDULER_FIFO, cooldown);
	t_coder		*a = &sim->coders[0];
	t_worker	worker = {&sim->coders[1], 0, NULL, NULL};
	pthread_t	thread;

	assert(take_dongles(a));
	assert_empty(sim);
	if (cooldown)
		assert(release_dongles(a));
	assert(pthread_create(&thread, NULL, worker_routine, &worker) == 0);
	wait_for_queue(sim, 1);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(pthread_cond_signal(&sim->coders[0].resource_condition) == 0);
	assert(pthread_cond_signal(&sim->coders[1].resource_condition) == 0);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	usleep(2000);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(sim->next_arrival_order == 2);
	stop_sim_locked(sim, failed);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_join(thread, NULL) == 0);
	assert(!worker.result && sim->failed == failed);
	assert_empty(sim);
	if (!cooldown)
	{
		assert(sim->dongles[0].holder_id == a->id);
		assert(sim->dongles[1].holder_id == a->id);
		assert(release_dongles(a));
	}
	assert(!sim->dongles[0].holder_id && !sim->dongles[1].holder_id);
	destroy_sim(sim);
}

static void	test_reuse_and_cooldown(void)
{
	t_sim		*sim = fixture(SCHEDULER_EDF, 12);
	t_coder		*a = &sim->coders[0];
	struct timespec unused;
	struct timespec	available_at;
	long long	now;

	assert(take_dongles(a));
	assert_empty(sim);
	assert(release_dongles(a));
	available_at = a->left->available_at;
	assert(take_dongles(a));
	assert(get_action_timing(0, &now, &unused));
	assert(!timespec_before(&unused, &available_at));
	assert_empty(sim);
	assert(sim->next_arrival_order == 2);
	assert(release_dongles(a));
	sim->next_arrival_order = ULLONG_MAX;
	assert(!take_dongles(a));
	assert(sim->stopped && sim->failed);
	assert_empty(sim);
	destroy_sim(sim);
}

/* All resources are free, but arrival-ordered neighbours can block a pair. */
static void	test_head_blocking(void)
{
	t_config	config = {4, 1000, 20, 0, 0, 10, 0, SCHEDULER_EDF};
	t_sim		*sim = init_sim(&config);
	t_coder		*third;
	int			i;

	assert(sim);
	sim->start_time = 1000;
	sim->started = 1;
	sim->coders = malloc(4 * sizeof(t_coder));
	assert(sim->coders);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	for (i = 0; i < 4; i++)
	{
		sim->coders[i] = (t_coder){.id = i + 1, .sim = sim,
			.left = &sim->dongles[i], .right = &sim->dongles[(i + 1) % 4],
			.request = {i + 1, 0, 0}};
		assert(register_request(&sim->coders[i]));
	}
	third = &sim->coders[2];
	assert(lock_dongles(third));
	assert(!third->left->holder_id && !third->right->holder_id);
	assert(!request_has_priority(third));
	assert(heap_peek(&third->left->requests)->coder_id == 2);
	assert(heap_peek(&third->right->requests)->coder_id == 3);
	assert(unlock_dongles(third));
	for (i = 0; i < 4; i++)
	{
		assert(lock_dongles(&sim->coders[i]));
		assert(request_has_priority(&sim->coders[i]));
		assert(remove_request_locked(&sim->coders[i]));
		assert(unlock_dongles(&sim->coders[i]));
	}
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	destroy_sim(sim);
}

int	main(void)
{
	test_order(SCHEDULER_FIFO, 1, 0);
	test_order(SCHEDULER_FIFO, 2, 0);
	test_order(SCHEDULER_EDF, 1, 0);
	test_order(SCHEDULER_EDF, 2, 0);
	test_order(SCHEDULER_EDF, 1, 1);
	test_order(SCHEDULER_EDF, 2, 1);
	test_stop(0, 0);
	test_stop(10000, 0);
	test_stop(0, 1);
	test_stop(10000, 1);
	test_reuse_and_cooldown();
	test_head_blocking();
	puts("Live FIFO/EDF, acquisition removal, stop cleanup and cooldown passed.");
	return (0);
}
