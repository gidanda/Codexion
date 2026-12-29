#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* All experiment state is test-only and initialized before worker creation. */
typedef struct s_wait_counts
{
	unsigned long long	calls;
	unsigned long long	zero_returns;
	unsigned long long	timeouts;
	unsigned long long	timed_zero_before_stop;
}	t_wait_counts;

static t_sim	*experiment_sim;
static pthread_cond_t	resource_condition;
static int	split;
static int	resource_initialized;
static t_wait_counts	control_counts;
static t_wait_counts	resource_counts;
static unsigned long long	control_notifications;
static unsigned long long	resource_notifications;
static unsigned long long	omitted_compile;
static unsigned long long	omitted_grant;
static long long	burnout_print_ns;

t_sim	*experiment_init_sim(const t_config *config)
{
	const char	*mode;

	mode = getenv("CODEXION_CONDITIONS");
	split = mode && strcmp(mode, "two") == 0;
	experiment_sim = init_sim(config);
	if (experiment_sim && split)
	{
		if (pthread_cond_init(&resource_condition, NULL) != 0)
		{
			destroy_sim(experiment_sim);
			experiment_sim = NULL;
		}
		else
			resource_initialized = 1;
	}
	return (experiment_sim);
}

/* Each caller holds sim->mutex, which also protects these counters. */
static int	wait_channel(int resource, const struct timespec *deadline)
{
	pthread_cond_t	*condition;
	t_wait_counts	*counts;
	int	result;

	condition = &experiment_sim->condition;
	counts = &control_counts;
	if (resource)
	{
		counts = &resource_counts;
		if (split)
			condition = &resource_condition;
	}
	counts->calls++;
	if (deadline)
		result = pthread_cond_timedwait(condition, &experiment_sim->mutex, deadline);
	else
		result = pthread_cond_wait(condition, &experiment_sim->mutex);
	counts->zero_returns += result == 0;
	counts->timeouts += result == ETIMEDOUT;
	if (deadline && result == 0 && !experiment_sim->stopped)
		counts->timed_zero_before_stop++;
	return (result);
}

int	experiment_control_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	assert(condition == &experiment_sim->condition);
	assert(mutex == &experiment_sim->mutex);
	return (wait_channel(0, NULL));
}

int	experiment_control_timedwait(pthread_cond_t *condition,
		pthread_mutex_t *mutex, const struct timespec *deadline)
{
	assert(condition == &experiment_sim->condition);
	assert(mutex == &experiment_sim->mutex);
	return (wait_channel(0, deadline));
}

int	experiment_resource_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	assert(condition == &experiment_sim->condition);
	assert(mutex == &experiment_sim->mutex);
	return (wait_channel(1, NULL));
}

int	experiment_resource_wait_change_locked(t_sim *sim,
		const struct timespec *deadline)
{
	int	result;

	assert(sim == experiment_sim);
	result = wait_channel(1, deadline);
	if (result != 0 && result != ETIMEDOUT)
		stop_sim_locked(sim, 1);
	return (!sim->stopped);
}

int	experiment_resource_broadcast(pthread_cond_t *condition)
{
	assert(condition == &experiment_sim->condition);
	resource_notifications++;
	if (split)
		return (pthread_cond_broadcast(&resource_condition));
	return (pthread_cond_broadcast(condition));
}

int	experiment_control_broadcast(pthread_cond_t *condition)
{
	int	result;
	int	resource_result;

	assert(condition == &experiment_sim->condition);
	control_notifications++;
	result = pthread_cond_broadcast(condition);
	if (split && experiment_sim->stopped)
	{
		resource_notifications++;
		resource_result = pthread_cond_broadcast(&resource_condition);
		if (!result)
			result = resource_result;
	}
	return (result);
}

int	experiment_quiet_compile(pthread_cond_t *condition)
{
	assert(condition == &experiment_sim->condition);
	omitted_compile++;
	return (0);
}

int	experiment_quiet_request(pthread_cond_t *condition)
{
	assert(condition == &experiment_sim->condition);
	if (experiment_sim->stopped)
		return (experiment_resource_broadcast(condition));
	omitted_grant++;
	return (0);
}

int	experiment_burnout_printf(const char *format, ...)
{
	va_list	args;
	long long	elapsed;
	int	coder;
	int	result;
	struct timespec	now;

	va_start(args, format);
	elapsed = va_arg(args, long long);
	coder = va_arg(args, int);
	va_end(args);
	result = printf(format, elapsed, coder);
	assert(clock_gettime(CLOCK_REALTIME, &now) == 0);
	burnout_print_ns = (long long)now.tv_sec * 1000000000 + now.tv_nsec;
	return (result);
}

void	experiment_destroy_sim(t_sim *sim)
{
	assert(sim == experiment_sim);
	if (resource_initialized)
	{
		assert(pthread_cond_destroy(&resource_condition) == 0);
		resource_initialized = 0;
	}
	fprintf(stderr, "{\"kind\":\"conditions\",\"count\":%d,\"start_ms\":%lld,"
		"\"burnout_print_ns\":%lld,\"control_waits\":%llu,\"resource_waits\":%llu,"
		"\"control_zero\":%llu,\"resource_zero\":%llu,"
		"\"control_timed_zero_before_stop\":%llu,\"control_timeouts\":%llu,"
		"\"resource_timeouts\":%llu,\"control_notifications\":%llu,"
		"\"resource_notifications\":%llu,\"omitted_compile\":%llu,"
		"\"omitted_grant\":%llu}\n", split ? 2 : 1, sim->start_time,
		burnout_print_ns, control_counts.calls, resource_counts.calls,
		control_counts.zero_returns, resource_counts.zero_returns,
		control_counts.timed_zero_before_stop, control_counts.timeouts,
		resource_counts.timeouts, control_notifications,
		resource_notifications, omitted_compile, omitted_grant);
	destroy_sim(sim);
	experiment_sim = NULL;
}
