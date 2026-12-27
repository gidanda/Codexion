#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Test-only observation; the native mode retains the real condition wait. */
typedef struct s_hold
{
	long long	begin;
	long long	end;
	int			monitor;
}	t_hold;

typedef struct s_wait
{
	long long	begin_mono;
	long long	begin_real;
	long long	end_mono;
	long long	end_real;
	long long	deadline_real;
	long long	wake_real;
	long long	relock_ns;
	int			result;
}	t_wait;

static t_sim			*simulation;
static int				split_mode;
static pthread_mutex_t	private_mutex;
static pthread_cond_t	private_condition;
static t_hold			holds[65536];
static atomic_int		hold_count;
static t_wait			waits[1024];
static int				wait_count;
static long long		burn_begin;
static long long		burn_end;
static long long		burn_due;
static _Thread_local int		is_monitor;
static _Thread_local long long	held_since;
static _Thread_local int		condition_result;

static long long	now_ns(clockid_t clock)
{
	struct timespec	now;

	assert(clock_gettime(clock, &now) == 0);
	return ((long long)now.tv_sec * 1000000000 + now.tv_nsec);
}

static void	record_hold(void)
{
	int	index;

	if (!held_since)
		return ;
	index = atomic_fetch_add_explicit(&hold_count, 1, memory_order_relaxed);
	assert(index < 65536);
	holds[index] = (t_hold){held_since, now_ns(CLOCK_MONOTONIC), is_monitor};
	held_since = 0;
}

t_sim	*probe_init_sim(const t_config *config)
{
	const char	*mode = getenv("CODEXION_WAIT_PROBE_MODE");

	split_mode = mode && strcmp(mode, "split") == 0;
	assert(pthread_mutex_init(&private_mutex, NULL) == 0);
	assert(pthread_cond_init(&private_condition, NULL) == 0);
	simulation = init_sim(config);
	return (simulation);
}

void	*probe_monitor_routine(void *arg)
{
	void	*result;

	is_monitor = 1;
	result = monitor_routine(arg);
	is_monitor = 0;
	return (result);
}

int	probe_mutex_lock(pthread_mutex_t *mutex)
{
	int	result;

	result = pthread_mutex_lock(mutex);
	if (!result && simulation && mutex == &simulation->mutex)
		held_since = now_ns(CLOCK_MONOTONIC);
	return (result);
}

int	probe_mutex_unlock(pthread_mutex_t *mutex)
{
	if (simulation && mutex == &simulation->mutex)
		record_hold();
	return (pthread_mutex_unlock(mutex));
}

int	probe_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	int	result;
	int	tracked = simulation && mutex == &simulation->mutex;

	if (tracked)
		record_hold();
	result = pthread_cond_wait(condition, mutex);
	if (tracked)
		held_since = now_ns(CLOCK_MONOTONIC);
	condition_result = result;
	return (result);
}

int	probe_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	int	result;
	int	tracked = simulation && mutex == &simulation->mutex;

	if (tracked)
		record_hold();
	result = pthread_cond_timedwait(condition, mutex, deadline);
	if (tracked)
		held_since = now_ns(CLOCK_MONOTONIC);
	condition_result = result;
	return (result);
}

int	probe_cond_broadcast(pthread_cond_t *condition)
{
	int	result;

	result = pthread_cond_broadcast(condition);
	if (split_mode && simulation && condition == &simulation->condition)
	{
		assert(pthread_mutex_lock(&private_mutex) == 0);
		assert(pthread_cond_broadcast(&private_condition) == 0);
		assert(pthread_mutex_unlock(&private_mutex) == 0);
	}
	return (result);
}

/* This diagnostic mode separates the timeout return from sim acquisition. */
static int	split_wait(t_sim *sim, const struct timespec *deadline, t_wait *sample)
{
	long long	lock_begin;
	int			result;

	assert(pthread_mutex_lock(&private_mutex) == 0);
	assert(probe_mutex_unlock(&sim->mutex) == 0);
	result = pthread_cond_timedwait(&private_condition, &private_mutex, deadline);
	sample->wake_real = now_ns(CLOCK_REALTIME);
	assert(pthread_mutex_unlock(&private_mutex) == 0);
	lock_begin = now_ns(CLOCK_MONOTONIC);
	assert(probe_mutex_lock(&sim->mutex) == 0);
	sample->relock_ns = now_ns(CLOCK_MONOTONIC) - lock_begin;
	if (result != 0 && result != ETIMEDOUT)
		stop_sim_locked(sim, 1);
	sample->result = result;
	return (!sim->stopped);
}

int	probe_monitor_wait(t_sim *sim, const struct timespec *deadline)
{
	t_wait	*sample;
	int		result;

	assert(is_monitor && deadline && wait_count < 1024);
	sample = &waits[wait_count++];
	sample->begin_real = now_ns(CLOCK_REALTIME);
	sample->begin_mono = now_ns(CLOCK_MONOTONIC);
	sample->deadline_real = (long long)deadline->tv_sec * 1000000000
		+ deadline->tv_nsec;
	if (split_mode)
		result = split_wait(sim, deadline, sample);
	else
	{
		result = wait_dongle_change_locked(sim, deadline);
		sample->result = condition_result;
	}
	sample->end_mono = now_ns(CLOCK_MONOTONIC);
	sample->end_real = now_ns(CLOCK_REALTIME);
	return (result);
}

int	probe_burnout_printf(const char *format, ...)
{
	va_list		args;
	long long	elapsed;
	int			coder;
	int			result;

	va_start(args, format);
	elapsed = va_arg(args, long long);
	coder = va_arg(args, int);
	va_end(args);
	burn_due = (coder_deadline(&simulation->coders[coder - 1]) + 1) * 1000000;
	burn_begin = now_ns(CLOCK_REALTIME);
	result = printf(format, elapsed, coder);
	burn_end = now_ns(CLOCK_REALTIME);
	return (result);
}

static long long	other_hold_overlap(const t_wait *sample)
{
	long long	begin;
	long long	end;
	long long	total = 0;
	long long	deadline;
	int			i;

	deadline = sample->end_mono + sample->deadline_real - sample->end_real;
	for (i = 0; i < atomic_load(&hold_count); i++)
	{
		if (holds[i].monitor)
			continue ;
		begin = holds[i].begin;
		end = holds[i].end;
		if (begin < deadline)
			begin = deadline;
		if (end > sample->end_mono)
			end = sample->end_mono;
		if (end > begin)
			total += end - begin;
	}
	return (total);
}

void	probe_destroy_sim(t_sim *sim)
{
	int	i;

	fprintf(stderr, "{\"kind\":\"summary\",\"mode\":\"%s\","
		"\"start_ms\":%lld,\"burn_due_ns\":%lld,\"burn_begin_ns\":%lld,"
		"\"burn_end_ns\":%lld,\"holds\":%d}\n",
		split_mode ? "split" : "native", sim->start_time, burn_due, burn_begin,
		burn_end, atomic_load(&hold_count));
	for (i = 0; i < wait_count; i++)
		fprintf(stderr, "{\"kind\":\"wait\",\"begin_real\":%lld,"
			"\"end_real\":%lld,\"deadline_real\":%lld,\"wake_real\":%lld,"
			"\"relock_ns\":%lld,\"other_hold_ns\":%lld,\"result\":%d}\n",
			waits[i].begin_real, waits[i].end_real, waits[i].deadline_real,
			waits[i].wake_real, waits[i].relock_ns, other_hold_overlap(&waits[i]),
			waits[i].result);
	assert(pthread_cond_destroy(&private_condition) == 0);
	assert(pthread_mutex_destroy(&private_mutex) == 0);
	destroy_sim(sim);
	simulation = NULL;
}
