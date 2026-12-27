#include "codexion.h"
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>

/* Test-only: one simulation per process, at most 128 coders. */
static long long	released_ns[128];
static long long	released_realtime_ns[128];
static long long	minimum_action_slack[3];
static long long	maximum_action_slack[3];
static int			actions[3];
static int			cooldown_samples;
static long long	minimum_cooldown_slack = LLONG_MAX;
static long long	minimum_cooldown_ms_slack = LLONG_MAX;
static long long	minimum_deadline_slack = LLONG_MAX;
static long long	burnout_print_ns;
static _Thread_local t_coder	*releasing;
static _Thread_local t_coder	*taking;
static _Thread_local long long	take_ns;
static _Thread_local long long	take_realtime_ns;

static long long	clock_ns(clockid_t clock)
{
	struct timespec	now;

	if (clock_gettime(clock, &now) != 0)
		return (-1);
	return ((long long)now.tv_sec * 1000000000 + now.tv_nsec);
}

t_sim	*timing_init_sim(const t_config *config)
{
	int	i;

	for (i = 0; i < 3; i++)
		minimum_action_slack[i] = LLONG_MAX;
	return (init_sim(config));
}

int	timing_perform_action(t_coder *coder, t_coder_state state, long long duration)
{
	long long	start;
	long long	slack;
	int			result;
	int			index;

	start = clock_ns(CLOCK_MONOTONIC);
	result = perform_action(coder, state, duration);
	slack = clock_ns(CLOCK_MONOTONIC) - start - duration * 1000000;
	if (result)
	{
		pthread_mutex_lock(&coder->sim->mutex);
		index = state - CODER_COMPILING;
		actions[index]++;
		if (slack < minimum_action_slack[index])
			minimum_action_slack[index] = slack;
		if (slack > maximum_action_slack[index])
			maximum_action_slack[index] = slack;
		pthread_mutex_unlock(&coder->sim->mutex);
	}
	return (result);
}

int	timing_get_action_timing(long long duration, long long *now,
		struct timespec *deadline)
{
	int	result;

	result = get_action_timing(duration, now, deadline);
	if (result && releasing)
	{
		released_ns[releasing->left->id] = clock_ns(CLOCK_MONOTONIC);
		released_ns[releasing->right->id] = released_ns[releasing->left->id];
		released_realtime_ns[releasing->left->id]
			= (long long)deadline->tv_sec * 1000000000 + deadline->tv_nsec
			- duration * 1000000;
		released_realtime_ns[releasing->right->id]
			= released_realtime_ns[releasing->left->id];
	}
	if (result && taking)
	{
		take_ns = clock_ns(CLOCK_MONOTONIC);
		take_realtime_ns = (long long)deadline->tv_sec * 1000000000
			+ deadline->tv_nsec;
	}
	return (result);
}

static void	measure_cooldown(t_coder *coder, t_dongle *dongle)
{
	long long	slack;
	long long	ms_slack;
	long long	deadline_slack;

	if (!released_ns[dongle->id])
		return ;
	slack = take_ns - released_ns[dongle->id]
		- coder->sim->config.dongle_cooldown * 1000000;
	deadline_slack = take_realtime_ns - released_realtime_ns[dongle->id]
		- coder->sim->config.dongle_cooldown * 1000000;
	ms_slack = (take_realtime_ns
			- (long long)dongle->available_at.tv_sec * 1000000000
			- dongle->available_at.tv_nsec) / 1000000;
	if (slack < minimum_cooldown_slack)
		minimum_cooldown_slack = slack;
	if (ms_slack < minimum_cooldown_ms_slack)
		minimum_cooldown_ms_slack = ms_slack;
	if (deadline_slack < minimum_deadline_slack)
		minimum_deadline_slack = deadline_slack;
	cooldown_samples++;
}

int	timing_take_dongles(t_coder *coder)
{
	int	result;

	taking = coder;
	result = take_dongles(coder);
	taking = NULL;
	if (result)
	{
		pthread_mutex_lock(&coder->sim->mutex);
		measure_cooldown(coder, coder->left);
		measure_cooldown(coder, coder->right);
		pthread_mutex_unlock(&coder->sim->mutex);
	}
	return (result);
}

int	timing_release_dongles(t_coder *coder)
{
	int	result;

	releasing = coder;
	result = release_dongles(coder);
	releasing = NULL;
	return (result);
}

int	timing_burnout_printf(const char *format, ...)
{
	va_list		args;
	long long	elapsed;
	int			coder;
	int			result;

	va_start(args, format);
	elapsed = va_arg(args, long long);
	coder = va_arg(args, int);
	va_end(args);
	result = printf(format, elapsed, coder);
	burnout_print_ns = clock_ns(CLOCK_REALTIME);
	return (result);
}

void	timing_destroy_sim(t_sim *sim)
{
	int	i;

	for (i = 0; i < 3; i++)
		if (!actions[i])
			minimum_action_slack[i] = 0;
	if (!cooldown_samples)
	{
		minimum_cooldown_slack = 0;
		minimum_cooldown_ms_slack = 0;
		minimum_deadline_slack = 0;
	}
	fprintf(stderr, "{\"start_ms\":%lld,\"actions\":[%d,%d,%d],"
		"\"action_min_ns\":[%lld,%lld,%lld],\"action_max_ns\":[%lld,%lld,%lld],"
		"\"cooldown_samples\":%d,\"cooldown_min_ns\":%lld,"
		"\"cooldown_min_ms\":%lld,\"cooldown_deadline_min_ns\":%lld,"
		"\"burnout_print_ns\":%lld}\n",
		sim->start_time, actions[0], actions[1], actions[2],
		minimum_action_slack[0], minimum_action_slack[1], minimum_action_slack[2],
		maximum_action_slack[0], maximum_action_slack[1], maximum_action_slack[2],
		cooldown_samples, minimum_cooldown_slack, minimum_cooldown_ms_slack,
		minimum_deadline_slack,
		burnout_print_ns);
	destroy_sim(sim);
}
