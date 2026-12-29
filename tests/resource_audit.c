#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

/* This file is linked without substitutions; only product calls are audited. */
enum e_fault
{
	ALLOC, MUTEX_INIT, COND_INIT, CREATE, START_CLOCK, CLOCK, WAIT, TIMEDWAIT, SIGNAL,
	FAULT_COUNT
};

static const char	*names[] = {"malloc", "mutex_init", "cond_init", "create",
	"gettimeofday", "clock_gettime", "cond_wait", "cond_timedwait", "cond_signal"};
static pthread_mutex_t	guard = PTHREAD_MUTEX_INITIALIZER;
static int	fault = -1;
static int	fail_at;
static int	attempts[FAULT_COUNT];
static int	hit;
static void	*allocations[16];
static int	allocation_count;
static size_t	largest_allocation;
static pthread_mutex_t	*mutexes[256];
static int	mutex_count;
static int	mutex_destroyed;
static pthread_cond_t	*conditions[256];
static int	condition_count;
static int	condition_destroyed;
static pthread_t	threads[256];
static int	thread_joined[256];
static int	thread_count;
static int	join_count;
static int	final_seen;
static int	final_started;
static int	final_failed;
static int	final_completed;
static int	clean_dongles;

static int	fail(int kind)
{
	int	result;

	assert(pthread_mutex_lock(&guard) == 0);
	attempts[kind]++;
	result = kind == fault && attempts[kind] == fail_at;
	if (result)
		hit++;
	assert(pthread_mutex_unlock(&guard) == 0);
	return (result);
}

void	*audit_malloc(size_t size)
{
	void	*pointer;

	if (size > largest_allocation)
		largest_allocation = size;
	if (fail(ALLOC))
		return (NULL);
	/* Never rely on virtual-memory overcommit for the huge-count test. */
	assert(size <= 1024 * 1024);
	pointer = malloc(size);
	assert(pointer && allocation_count < 16);
	allocations[allocation_count++] = pointer;
	return (pointer);
}

void	audit_free(void *pointer)
{
	int	i;

	if (!pointer)
		return ;
	assert(join_count == thread_count);
	for (i = 0; i < allocation_count; i++)
		if (allocations[i] == pointer)
			break ;
	assert(i < allocation_count);
	allocations[i] = NULL;
	free(pointer);
}

int	audit_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
	int	result;

	if (fail(MUTEX_INIT))
		return (EAGAIN);
	result = pthread_mutex_init(mutex, attr);
	assert(result == 0 && mutex_count < 256);
	mutexes[mutex_count++] = mutex;
	return (result);
}

int	audit_mutex_destroy(pthread_mutex_t *mutex)
{
	int	i;

	assert(join_count == thread_count);
	for (i = 0; i < mutex_count; i++)
		if (mutexes[i] == mutex)
			break ;
	assert(i < mutex_count);
	assert(pthread_mutex_trylock(mutex) == 0);
	assert(pthread_mutex_unlock(mutex) == 0);
	assert(pthread_mutex_destroy(mutex) == 0);
	mutexes[i] = NULL;
	mutex_destroyed++;
	return (0);
}

int	audit_cond_init(pthread_cond_t *condition, const pthread_condattr_t *attr)
{
	int	result;

	if (fail(COND_INIT))
		return (EAGAIN);
	result = pthread_cond_init(condition, attr);
	assert(result == 0 && condition_count < 256);
	conditions[condition_count++] = condition;
	return (result);
}

int	audit_cond_destroy(pthread_cond_t *condition)
{
	int	i;

	assert(join_count == thread_count);
	for (i = 0; i < condition_count; i++)
		if (conditions[i] == condition)
			break ;
	assert(i < condition_count);
	assert(pthread_cond_destroy(condition) == 0);
	conditions[i] = NULL;
	condition_destroyed++;
	return (0);
}

int	audit_create(pthread_t *thread, const pthread_attr_t *attr,
		void *(*routine)(void *), void *arg)
{
	int	result;

	if (fail(CREATE))
		return (EAGAIN);
	result = pthread_create(thread, attr, routine, arg);
	assert(result == 0 && thread_count < 256);
	threads[thread_count++] = *thread;
	return (result);
}

int	audit_join(pthread_t thread, void **value)
{
	int	i;
	int	result;

	for (i = 0; i < thread_count; i++)
		if (pthread_equal(threads[i], thread))
			break ;
	assert(i < thread_count && !thread_joined[i]);
	result = pthread_join(thread, value);
	assert(result == 0);
	thread_joined[i] = 1;
	join_count++;
	return (result);
}

int	audit_gettimeofday(struct timeval *value, void *zone)
{
	if (fail(START_CLOCK))
		return (-1);
	return (gettimeofday(value, zone));
}

int	audit_clock_gettime(clockid_t clock, struct timespec *value)
{
	if (fail(CLOCK))
		return (-1);
	return (clock_gettime(clock, value));
}

int	audit_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	if (fail(WAIT))
		return (EINVAL);
	return (pthread_cond_wait(condition, mutex));
}

int audit_cond_signal(pthread_cond_t *condition)
{
    if (fail(SIGNAL))
        return EINVAL;
    return pthread_cond_signal(condition);
}

int	audit_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	if (fail(TIMEDWAIT))
		return (EINVAL);
	return (pthread_cond_timedwait(condition, mutex, deadline));
}

/* coders.c alone redirects destroy_sim here, after the join phase. */
void	audit_destroy_sim(t_sim *sim)
{
	int	i;

	assert(join_count == thread_count);
	final_seen++;
	final_started = sim->started;
	final_failed = sim->failed;
	final_completed = sim->completed_coders;
	if (thread_count)
	{
		assert(sim->stopped);
		assert(sim->completed_coders >= 0);
		assert(sim->completed_coders <= sim->config.number_of_coders);
		for (i = 0; i < sim->config.number_of_coders; i++)
		{
			assert(sim->dongles[i].holder_id == 0);
			assert(sim->dongles[i].requests.size == 0);
			assert(sim->dongles[i].requests.items[0] == NULL);
			assert(sim->dongles[i].requests.items[1] == NULL);
			assert(sim->coders[i].compile_count >= 0);
			assert(sim->coders[i].compile_count
				<= sim->config.number_of_compiles_required);
			assert(sim->coders[i].state == CODER_WAITING
				|| sim->coders[i].state == CODER_FINISHED);
		}
		clean_dongles = sim->config.number_of_coders;
	}
	destroy_sim(sim);
}

int	main(int argc, char **argv)
{
	t_config	config;
	int			result;
	int			i;

	assert(argc == 11);
	for (i = 0; i < FAULT_COUNT; i++)
		if (strcmp(argv[1], names[i]) == 0)
			fault = i;
	assert(fault >= 0 || strcmp(argv[1], "none") == 0);
	fail_at = atoi(argv[2]);
	assert(parse_config(argc - 2, argv + 2, &config));
	result = run_coders(&config);
	assert(result == !hit);
	assert(hit == (fault >= 0 && config.number_of_compiles_required != 0));
	assert(thread_count == join_count);
	assert(mutex_count == mutex_destroyed);
	assert(condition_count == condition_destroyed);
	for (i = 0; i < allocation_count; i++)
		assert(allocations[i] == NULL);
	fprintf(stderr, "{\"fault_hit\":%d,\"result\":%d,\"allocations\":%d,"
		"\"allocation_attempts\":%d,\"largest_allocation\":%zu,"
		"\"dongle_size\":%zu,\"coder_size\":%zu,\"time_size\":%zu,"
		"\"live_allocations\":0,\"mutexes\":%d,\"mutexes_destroyed\":%d,"
		"\"conditions\":%d,\"conditions_destroyed\":%d,"
		"\"threads\":%d,\"joined\":%d,"
		"\"final_seen\":%d,\"started\":%d,\"failed\":%d,"
		"\"completed\":%d,\"clean_dongles\":%d}\n", hit, result,
		allocation_count, attempts[ALLOC], largest_allocation,
		sizeof(t_dongle), sizeof(t_coder), sizeof(time_t), mutex_count,
		mutex_destroyed, condition_count, condition_destroyed,
		thread_count, join_count, final_seen, final_started,
		final_failed, final_completed, clean_dongles);
	assert(pthread_mutex_destroy(&guard) == 0);
	return (0);
}
