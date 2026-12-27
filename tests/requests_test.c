#include "codexion.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static t_sim	*fixture(t_scheduler scheduler)
{
	t_config	config = {2, 500, 0, 0, 0, 1, 0, scheduler};
	t_sim		*sim;
	int			i;

	sim = init_sim(&config);
	assert(sim);
	sim->start_time = 1000;
	sim->started = 1;
	sim->coders = malloc(2 * sizeof(t_coder));
	assert(sim->coders);
	i = 0;
	while (i < 2)
	{
		sim->coders[i] = (t_coder){.id = i + 1, .sim = sim,
			.left = &sim->dongles[i], .right = &sim->dongles[1 - i],
			.request = {i + 1, 0, 0}};
		i++;
	}
	return (sim);
}

static int	attempt(t_coder *coder)
{
	int	result;

	assert(pthread_mutex_lock(&coder->sim->mutex) == 0);
	result = register_request(coder);
	assert(pthread_mutex_unlock(&coder->sim->mutex) == 0);
	return (result);
}

static void	assert_request(t_request *request, t_request expected)
{
	assert(request->coder_id == expected.coder_id);
	assert(request->arrival_order == expected.arrival_order);
	assert(request->deadline == expected.deadline);
}

static void	assert_unlocked(t_sim *sim)
{
	int	i;

	i = 0;
	while (i < 2)
	{
		assert(pthread_mutex_trylock(&sim->dongles[i].mutex) == 0);
		assert(pthread_mutex_unlock(&sim->dongles[i].mutex) == 0);
		assert(sim->dongles[i].holder_id == 0);
		i++;
	}
}

static void	test_registration(t_scheduler scheduler)
{
	t_sim		*sim = fixture(scheduler);
	t_coder		*a = &sim->coders[0];
	t_coder		*b = &sim->coders[1];
	t_request	*first;

	a->last_compile_start = 1200;
	assert(attempt(a));
	assert_request(&a->request, (t_request){1, 0, 1700});
	assert(sim->dongles[0].requests.items[0] == &a->request);
	assert(sim->dongles[1].requests.items[0] == &a->request);
	assert(!attempt(a));
	assert_request(&a->request, (t_request){1, 0, 1700});
	assert(sim->next_arrival_order == 1);
	assert(attempt(b));
	assert_request(&b->request, (t_request){2, 1, 1500});
	first = &a->request;
	if (scheduler == SCHEDULER_EDF)
		first = &b->request;
	assert(heap_peek(&sim->dongles[0].requests) == first);
	assert(heap_peek(&sim->dongles[1].requests) == first);
	assert(sim->next_arrival_order == 2);
	assert(!attempt(a));
	assert_request(&a->request, (t_request){1, 0, 1700});
	assert(heap_remove(&a->left->requests, &a->request));
	assert(!attempt(a));
	assert(a->left->requests.size == 1);
	assert(heap_peek(&a->left->requests) == &b->request);
	assert_request(&a->request, (t_request){1, 0, 1700});
	assert_unlocked(sim);
	destroy_sim(sim);
}

static void	test_rollback(void)
{
	t_sim		*sim = fixture(SCHEDULER_FIFO);
	t_coder		*a = &sim->coders[0];
	t_request	x = {3, 10, 100};
	t_request	y = {4, 11, 100};
	t_request	z = {5, 12, 100};

	assert(heap_push(&a->left->requests, &x, SCHEDULER_FIFO));
	assert(heap_push(&a->right->requests, &y, SCHEDULER_FIFO));
	assert(heap_push(&a->right->requests, &z, SCHEDULER_FIFO));
	assert(!attempt(a));
	assert_request(&a->request, (t_request){1, 0, 0});
	assert(sim->next_arrival_order == 0);
	assert(a->left->requests.size == 1);
	assert(heap_peek(&a->left->requests) == &x);
	assert(a->right->requests.size == 2);
	assert(a->right->requests.items[0] == &y);
	assert(a->right->requests.items[1] == &z);
	assert(heap_push(&a->left->requests, &y, SCHEDULER_FIFO));
	assert(!attempt(a));
	assert(a->left->requests.size == 2 && sim->next_arrival_order == 0);
	assert_request(&a->request, (t_request){1, 0, 0});
	assert_unlocked(sim);
	destroy_sim(sim);
}

static void	test_guards(void)
{
	t_sim		*sim = fixture(SCHEDULER_FIFO);
	t_coder		*a = &sim->coders[0];
	t_request	duplicate = {1, 99, 999};

	sim->stopped = 1;
	assert(!attempt(a));
	sim->stopped = 0;
	a->right = a->left;
	assert(!attempt(a));
	a->right = &sim->dongles[1];
	sim->config.scheduler = (t_scheduler)99;
	assert(!attempt(a));
	assert_request(&a->request, (t_request){1, 0, 0});
	assert(sim->next_arrival_order == 0);
	sim->config.scheduler = SCHEDULER_FIFO;
	assert(heap_push(&a->right->requests, &duplicate, SCHEDULER_FIFO));
	assert(!attempt(a));
	assert(a->left->requests.size == 0);
	assert_request(&a->request, (t_request){1, 0, 0});
	assert(heap_remove(&a->right->requests, &duplicate));
	sim->next_arrival_order = ULLONG_MAX - 1;
	assert(attempt(a));
	assert(a->request.arrival_order == ULLONG_MAX - 1);
	assert(sim->next_arrival_order == ULLONG_MAX);
	assert(!attempt(&sim->coders[1]));
	assert(sim->next_arrival_order == ULLONG_MAX);
	assert(sim->dongles[0].requests.size == 1);
	assert(sim->dongles[1].requests.size == 1);
	assert_unlocked(sim);
	destroy_sim(sim);
}

static void	*register_routine(void *arg)
{
	assert(attempt(arg));
	return (NULL);
}

static void	test_concurrent_registration(t_scheduler scheduler)
{
	t_sim		*sim = fixture(scheduler);
	pthread_t	threads[2];

	assert(pthread_create(&threads[0], NULL, register_routine,
			&sim->coders[0]) == 0);
	assert(pthread_create(&threads[1], NULL, register_routine,
			&sim->coders[1]) == 0);
	assert(pthread_join(threads[0], NULL) == 0);
	assert(pthread_join(threads[1], NULL) == 0);
	assert(sim->next_arrival_order == 2);
	assert(sim->coders[0].request.arrival_order
		!= sim->coders[1].request.arrival_order);
	assert(heap_peek(&sim->dongles[0].requests)
		== heap_peek(&sim->dongles[1].requests));
	assert(sim->dongles[0].requests.size == 2);
	assert(sim->dongles[1].requests.size == 2);
	assert_unlocked(sim);
	destroy_sim(sim);
}

static void	test_priority(t_scheduler scheduler)
{
	t_sim		*sim = fixture(scheduler);
	t_coder		*a = &sim->coders[0];
	t_request	other = {3, 0, 99};
	t_request	copy = {1, 1, 100};

	a->request = copy;
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(lock_dongles(a));
	assert(!request_has_priority(a));
	assert(heap_push(&a->left->requests, &a->request, scheduler));
	assert(!request_has_priority(a));
	assert(heap_remove(&a->left->requests, &a->request));
	assert(heap_push(&a->right->requests, &a->request, scheduler));
	assert(!request_has_priority(a));
	assert(heap_push(&a->left->requests, &a->request, scheduler));
	assert(request_has_priority(a));
	assert(heap_push(&a->left->requests, &other, scheduler));
	assert(!request_has_priority(a));
	assert(heap_remove(&a->left->requests, &other));
	assert(request_has_priority(a));
	assert(heap_push(&a->right->requests, &other, scheduler));
	assert(!request_has_priority(a));
	assert(heap_remove(&a->right->requests, &other));
	assert(request_has_priority(a));
	assert(heap_remove(&a->right->requests, &a->request));
	assert(heap_push(&a->right->requests, &copy, scheduler));
	assert(!request_has_priority(a));
	assert(heap_remove(&a->right->requests, &copy));
	assert(heap_remove(&a->left->requests, &a->request));
	assert(!request_has_priority(a));
	assert_request(&a->request, copy);
	assert(sim->next_arrival_order == 0);
	assert(unlock_dongles(a));
	a->right = a->left;
	assert(pthread_mutex_lock(&a->left->mutex) == 0);
	assert(heap_push(&a->left->requests, &a->request, scheduler));
	assert(!request_has_priority(a));
	assert(heap_remove(&a->left->requests, &a->request));
	assert(pthread_mutex_unlock(&a->left->mutex) == 0);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert_unlocked(sim);
	destroy_sim(sim);
}

static void	test_remove_pair(void)
{
	t_sim		*sim = fixture(SCHEDULER_FIFO);
	t_coder		*a = &sim->coders[0];
	t_coder		*b = &sim->coders[1];
	t_request	saved;

	assert(attempt(a));
	assert(attempt(b));
	saved = a->request;
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(lock_dongles(a));
	assert(remove_request_locked(a));
	assert(heap_peek(&a->left->requests) == &b->request);
	assert(heap_peek(&a->right->requests) == &b->request);
	assert(!remove_request_locked(a));
	assert_request(&a->request, saved);
	assert(remove_request_locked(b));
	assert(heap_push(&a->right->requests, &a->request, SCHEDULER_FIFO));
	assert(!remove_request_locked(a));
	assert(a->right->requests.size == 0);
	assert(heap_push(&a->left->requests, &a->request, SCHEDULER_FIFO));
	assert(!remove_request_locked(a));
	assert(a->left->requests.size == 0);
	assert(unlock_dongles(a));
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert_unlocked(sim);
	destroy_sim(sim);
}

int	main(void)
{
	test_registration(SCHEDULER_FIFO);
	test_registration(SCHEDULER_EDF);
	test_rollback();
	test_guards();
	test_concurrent_registration(SCHEDULER_FIFO);
	test_concurrent_registration(SCHEDULER_EDF);
	test_priority(SCHEDULER_FIFO);
	test_priority(SCHEDULER_EDF);
	test_remove_pair();
	puts("Registration, rollback, priority and pair removal checks passed.");
	return (0);
}
