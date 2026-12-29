#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

t_sim	*experiment_init_sim(const t_config *config);
void	experiment_destroy_sim(t_sim *sim);
int	experiment_burnout_printf(const char *format, ...);

enum e_phase
{
	BETWEEN, TAKE, COMPILE, AFTER_COMPILE, RELEASE, AFTER_RELEASE,
	DEBUG, AFTER_DEBUG, REFACTOR, AFTER_REFACTOR, AFTER_TAKE, MONITOR, EXITING
};
enum e_event
{
	ENTER, LEAVE, ACTION_START, SIM_LOCK, OTHER_LOCK, HELD,
	CONTROL_WAIT, RESOURCE_WAIT, COMPILE_ACCEPT, REGISTER_ENTER, REGISTER_LEAVE
};

typedef struct s_event
{
	long long	mono;
	long long	real;
	long long	duration;
	long long	argument;
	int	kind;
	int	phase;
	int	cycle;
	int	result;
}	t_event;

typedef struct s_slot
{
	t_event	events[512];
	unsigned int	count;
	long long	max_lock;
	long long	max_held;
	long long	control_ns;
	long long	resource_ns;
}	t_slot;

typedef struct s_logical
{
	long long	mono;
	long long	real;
	long long	deadline;
	unsigned long long	arrival;
	int	kind;
	int	coder;
}	t_logical;

static const char	*phase_names[] = {"between", "take", "compile", "after_compile",
	"release", "after_release", "debug", "after_debug", "refactor", "after_refactor",
	"after_take", "monitor", "exiting"};
static const char	*event_names[] = {"enter", "leave", "action_start", "sim_lock",
	"other_lock", "held", "control_wait", "resource_wait", "compile_accept",
	"register_enter", "register_leave"};
static const char	*logical_names[] = {"request", "grant", "cancel", "release"};
static t_sim	*simulation;
static t_slot	slots[129];
static t_logical	logical[65536];
static unsigned int	logical_count;
static int	victim;
static long long	burn_time;
static _Thread_local t_slot	*slot;
static _Thread_local int	phase;
static _Thread_local int	cycle;
static _Thread_local long long	held_since;

static long long	now_ns(clockid_t clock)
{
	struct timespec	now;

	assert(clock_gettime(clock, &now) == 0);
	return ((long long)now.tv_sec * 1000000000 + now.tv_nsec);
}

static void	event(int kind, long long duration, long long argument, int result)
{
	t_event	*item;

	if (!slot)
		return ;
	item = &slot->events[slot->count++ % 512];
	*item = (t_event){now_ns(CLOCK_MONOTONIC), now_ns(CLOCK_REALTIME),
		duration, argument, kind, phase, cycle, result};
}

/* Logical events are serialized by the product's sim->mutex. */
static void	logical_event(int kind, t_coder *coder)
{
	assert(logical_count < 65536);
	logical[logical_count++] = (t_logical){now_ns(CLOCK_MONOTONIC),
		now_ns(CLOCK_REALTIME), coder->request.deadline,
		coder->request.arrival_order, kind, coder->id};
}

static void	close_hold(void)
{
#ifdef PHASE_LOCKS_ONLY
	held_since = 0;
#else
	long long	duration;

	if (!slot || !held_since)
		return ;
	duration = now_ns(CLOCK_MONOTONIC) - held_since;
	if (duration > slot->max_held)
		slot->max_held = duration;
	if (duration >= 100000)
		event(HELD, duration, 0, 0);
	held_since = 0;
#endif
}

t_sim	*phase_init_sim(const t_config *config)
{
	simulation = experiment_init_sim(config);
	assert(!simulation || config->number_of_coders <= 128);
	return (simulation);
}

void	phase_run_actions(t_coder *coder)
{
	slot = &slots[coder->id];
	phase = BETWEEN;
	run_actions(coder);
	phase = EXITING;
	slot = NULL;
}

void	*phase_monitor_routine(void *arg)
{
	void	*result;

	slot = &slots[0];
	phase = MONITOR;
	result = monitor_routine(arg);
	slot = NULL;
	return (result);
}

int	phase_mutex_lock(pthread_mutex_t *mutex)
{
	long long	begin;
	long long	duration;
	int	result;

	if (!slot)
		return (pthread_mutex_lock(mutex));
	begin = now_ns(CLOCK_MONOTONIC);
	result = pthread_mutex_lock(mutex);
	duration = now_ns(CLOCK_MONOTONIC) - begin;
	if (mutex == &simulation->mutex)
	{
		if (duration > slot->max_lock)
			slot->max_lock = duration;
		if (!result)
			held_since = now_ns(CLOCK_MONOTONIC);
	}
	if (duration >= 100000)
		event(mutex == &simulation->mutex ? SIM_LOCK : OTHER_LOCK,
			duration, 0, result);
	return (result);
}

int	phase_mutex_unlock(pthread_mutex_t *mutex)
{
	if (simulation && mutex == &simulation->mutex)
		close_hold();
	return (pthread_mutex_unlock(mutex));
}

static int	condition_wait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	long long	begin;
	long long	duration;
	long long	target = 0;
	int	result;
	int	resource = condition != &simulation->condition;

	close_hold();
	begin = now_ns(CLOCK_MONOTONIC);
	if (deadline)
	{
		target = (long long)deadline->tv_sec * 1000000000 + deadline->tv_nsec;
		result = pthread_cond_timedwait(condition, mutex, deadline);
	}
	else
		result = pthread_cond_wait(condition, mutex);
	duration = now_ns(CLOCK_MONOTONIC) - begin;
	if (slot)
	{
		held_since = now_ns(CLOCK_MONOTONIC);
		if (resource)
			slot->resource_ns += duration;
		else
			slot->control_ns += duration;
		if (!resource || duration >= 1000000)
			event(resource ? RESOURCE_WAIT : CONTROL_WAIT, duration, target, result);
	}
	return (result);
}

int	phase_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	return (condition_wait(condition, mutex, NULL));
}

int	phase_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	return (condition_wait(condition, mutex, deadline));
}

int	phase_take_dongles(t_coder *coder)
{
	int	result;

	phase = TAKE;
	cycle++;
	event(ENTER, 0, 0, 0);
	result = take_dongles(coder);
	event(LEAVE, 0, 0, result);
	phase = AFTER_TAKE;
	return (result);
}

int	phase_perform_action(t_coder *coder, t_coder_state state, long long duration)
{
	int	result;

	phase = COMPILE;
	if (state == CODER_DEBUGGING)
		phase = DEBUG;
	if (state == CODER_REFACTORING)
		phase = REFACTOR;
	event(ENTER, 0, duration, 0);
	result = perform_action(coder, state, duration);
	event(LEAVE, 0, duration, result);
	if (phase == COMPILE)
		phase = AFTER_COMPILE;
	else if (phase == DEBUG)
		phase = AFTER_DEBUG;
	else
		phase = AFTER_REFACTOR;
	return (result);
}

int	phase_release_dongles(t_coder *coder)
{
	int	result;

	phase = RELEASE;
	event(ENTER, 0, 0, 0);
	result = release_dongles(coder);
	event(LEAVE, 0, 0, result);
	phase = AFTER_RELEASE;
	return (result);
}

int	phase_register_request(t_coder *coder)
{
	int	result;

	result = register_request(coder);
	if (result)
		logical_event(0, coder);
	return (result);
}

int	phase_register_coder_request(t_coder *coder)
{
	int	result;

	event(REGISTER_ENTER, 0, coder->sim->initial_requests_registered,
		coder->initial_request_done);
	result = register_coder_request(coder);
	event(REGISTER_LEAVE, 0, coder->sim->initial_requests_registered, result);
	return (result);
}

int	phase_remove_request_locked(t_coder *coder)
{
	int	cancel = coder->sim->stopped;
	int	result;

	result = remove_request_locked(coder);
	if (result)
		logical_event(cancel ? 2 : 1, coder);
	return (result);
}

int	phase_action_timing(long long duration, long long *now,
		struct timespec *deadline)
{
	int	result;

	result = get_action_timing(duration, now, deadline);
	if (result)
		event(ACTION_START, duration * 1000000,
			(long long)deadline->tv_sec * 1000000000 + deadline->tv_nsec, 0);
	return (result);
}

int	phase_can_compile_locked(t_coder *coder, long long now)
{
	int	result;

	result = can_compile_locked(coder, now);
	if (result)
		event(COMPILE_ACCEPT, 0, now, 1);
	return (result);
}

int	phase_dongle_timing(long long duration, long long *now,
		struct timespec *deadline)
{
	int	result;

	result = get_action_timing(duration, now, deadline);
	if (result && phase == RELEASE && slot)
		logical_event(3, &simulation->coders[slot - slots - 1]);
	return (result);
}

int	phase_burnout_printf(const char *format, ...)
{
	va_list	args;
	long long	elapsed;
	int	coder;

	va_start(args, format);
	elapsed = va_arg(args, long long);
	coder = va_arg(args, int);
	va_end(args);
	victim = coder;
	burn_time = now_ns(CLOCK_MONOTONIC);
	return (experiment_burnout_printf(format, elapsed, coder));
}

void	phase_destroy_sim(t_sim *sim)
{
	unsigned int	i;
	unsigned int	j;
	t_event	*item;
	t_logical	*change;

	fprintf(stderr, "{\"kind\":\"phase_summary\",\"victim\":%d,"
		"\"burn_mono\":%lld,\"start_ms\":%lld,\"logical_count\":%u}\n",
		victim, burn_time, sim->start_time, logical_count);
	for (i = 0; i <= (unsigned int)sim->config.number_of_coders; i++)
	{
		fprintf(stderr, "{\"kind\":\"phase_stats\",\"coder\":%u,"
			"\"max_lock_ns\":%lld,\"max_held_ns\":%lld,"
			"\"control_ns\":%lld,\"resource_ns\":%lld}\n", i,
			slots[i].max_lock, slots[i].max_held, slots[i].control_ns, slots[i].resource_ns);
		if (!victim)
			continue ;
		j = slots[i].count > 512 ? slots[i].count - 512 : 0;
		for (; j < slots[i].count; j++)
		{
			item = &slots[i].events[j % 512];
			fprintf(stderr, "{\"kind\":\"phase\",\"coder\":%u,\"event\":\"%s\","
				"\"phase\":\"%s\",\"cycle\":%d,\"mono\":%lld,\"real\":%lld,"
				"\"duration\":%lld,\"argument\":%lld,\"result\":%d}\n", i,
				event_names[item->kind], phase_names[item->phase], item->cycle,
				item->mono, item->real, item->duration, item->argument, item->result);
		}
	}
	if (victim)
		for (i = 0; i < logical_count; i++)
		{
			change = &logical[i];
			fprintf(stderr, "{\"kind\":\"logical\",\"event\":\"%s\",\"coder\":%d,"
				"\"mono\":%lld,\"real\":%lld,\"deadline\":%lld,\"arrival\":%llu}\n",
				logical_names[change->kind], change->coder, change->mono, change->real,
				change->deadline, change->arrival);
		}
	experiment_destroy_sim(sim);
	simulation = NULL;
}
