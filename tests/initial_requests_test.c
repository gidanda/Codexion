#include "codexion.h"
#include "coder_conditions.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct s_worker
{
	t_coder	*coder;
	int		entered;
	int		result;
	int		take;
}	t_worker;

static t_sim	*fixture(int count)
{
	t_config	config = {count, 1000, 0, 0, 0, 1, 0, SCHEDULER_EDF};
	t_sim		*sim = init_sim(&config);
	int			i;

	assert(sim);
	sim->start_time = 1000;
	sim->started = 1;
	sim->coders = malloc(count * sizeof(t_coder));
	assert(sim->coders);
	for (i = 0; i < count; i++)
		sim->coders[i] = (t_coder){.id = i + 1, .sim = sim,
			.left = &sim->dongles[i], .right = &sim->dongles[(i + 1) % count],
			.request = {i + 1, 0, 0}};
	init_test_coder_conditions(sim);
	return (sim);
}

static void	*worker_routine(void *arg)
{
	t_worker	*worker = arg;
	t_sim		*sim = worker->coder->sim;

	assert(pthread_mutex_lock(&sim->mutex) == 0);
	worker->entered = 1;
	assert(pthread_cond_broadcast(&sim->condition) == 0);
	if (worker->take)
	{
		assert(pthread_mutex_unlock(&sim->mutex) == 0);
		worker->result = take_dongles(worker->coder);
	}
	else
	{
		worker->result = register_coder_request(worker->coder);
		assert(pthread_mutex_unlock(&sim->mutex) == 0);
	}
	return (NULL);
}

static void	wait_entered(t_worker *worker)
{
	t_sim			*sim = worker->coder->sim;
	struct timespec	deadline;
	long long		now;

	assert(get_action_timing(1000, &now, &deadline));
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	while (!worker->entered)
		assert(pthread_cond_timedwait(&sim->condition, &sim->mutex,
				&deadline) == 0);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
}

static void	test_reverse_start(int count, const int *expected)
{
	t_sim		*sim = fixture(count);
	t_worker	workers[8];
	pthread_t	threads[8];
	int			i;

	for (i = count - 1; i >= 0; i--)
	{
		workers[i] = (t_worker){&sim->coders[i], 0, 0, 0};
		assert(pthread_create(&threads[i], NULL, worker_routine,
				&workers[i]) == 0);
	}
	for (i = 0; i < count; i++)
	{
		assert(pthread_join(threads[i], NULL) == 0);
		assert(workers[i].result);
		assert(sim->coders[i].initial_request_done);
	}
	for (i = 0; i < count; i++)
		assert(sim->coders[expected[i] - 1].request.arrival_order
			== (unsigned long long)i);
	assert(sim->initial_requests_registered == count);
	assert(sim->next_arrival_order == (unsigned long long)count);
	destroy_sim(sim);
}

static void	test_second_request_barrier(void)
{
	t_sim		*sim = fixture(2);
	t_coder		*first = &sim->coders[0];
	t_worker	worker = {first, 0, 0, 0};
	pthread_t	thread;

	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(register_coder_request(first));
	assert(lock_dongles(first));
	assert(remove_request_locked(first));
	assert(unlock_dongles(first));
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_create(&thread, NULL, worker_routine, &worker) == 0);
	wait_entered(&worker);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(sim->next_arrival_order == 1);
	assert(register_coder_request(&sim->coders[1]));
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_join(thread, NULL) == 0);
	assert(worker.result);
	assert(sim->coders[1].request.arrival_order == 1);
	assert(first->request.arrival_order == 2);
	destroy_sim(sim);
}

static void	test_stop_and_registration_failure(void)
{
	t_sim		*sim = fixture(4);
	t_worker	worker = {&sim->coders[1], 0, 0, 1};
	pthread_t	thread;

	assert(pthread_create(&thread, NULL, worker_routine, &worker) == 0);
	wait_entered(&worker);
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	stop_sim_locked(sim, 0);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_join(thread, NULL) == 0);
	assert(!worker.result && !sim->failed);
	assert(sim->next_arrival_order == 0);
	destroy_sim(sim);
	sim = fixture(4);
	sim->next_arrival_order = ULLONG_MAX;
	assert(!take_dongles(&sim->coders[0]));
	assert(sim->stopped && sim->failed);
	assert(sim->initial_requests_registered == 0);
	destroy_sim(sim);
}

int	main(void)
{
	const int	two[] = {1, 2};
	const int	three[] = {1, 3, 2};
	const int	four[] = {1, 3, 2, 4};
	const int	five[] = {1, 3, 5, 2, 4};
	const int	seven[] = {1, 3, 5, 7, 2, 4, 6};
	const int	eight[] = {1, 3, 5, 7, 2, 4, 6, 8};

	test_reverse_start(2, two);
	test_reverse_start(3, three);
	test_reverse_start(4, four);
	test_reverse_start(5, five);
	test_reverse_start(7, seven);
	test_reverse_start(8, eight);
	test_second_request_barrier();
	test_stop_and_registration_failure();
	puts("Initial order, second-request barrier and startup stop passed.");
	return (0);
}
