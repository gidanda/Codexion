#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

t_sim	*experiment_init_sim(const t_config *config);
void	experiment_destroy_sim(t_sim *sim);
int	experiment_control_broadcast(pthread_cond_t *condition);
int	experiment_resource_broadcast(pthread_cond_t *condition);
int	experiment_resource_wait_change_locked(t_sim *sim, const struct timespec *deadline);

enum e_variant { BASE, NEIGHBOR, JOINED };
enum e_phase { OTHER, COMPILE, DEBUG, REFACTOR, TAKE, RELEASE };

typedef struct s_metrics
{
	unsigned long long	calls;
	unsigned long long	total_ns;
	long long	max_ns;
	unsigned long long	over_1ms;
	unsigned long long	over_10ms;
	unsigned long long	compile_calls;
	long long	compile_max_ns;
	unsigned long long	resource_waits;
	unsigned long long	grants;
	unsigned long long	starts;
	unsigned long long	handoff_total_ns;
	long long	handoff_max_ns;
	unsigned long long	rejected;
	long long	rejected_max_ns;
	unsigned long long	retained;
	unsigned long long	skipped;
}	t_metrics;

static t_sim	*simulation;
static int	variant;
static pthread_cond_t	coder_conditions[128];
static int	coder_conditions_initialized;
static t_metrics	metrics[129];
static unsigned long long	target_signals;
static unsigned long long	release_broadcasts;
static _Thread_local int	coder_id;
static _Thread_local int	phase;
static _Thread_local int	inside_take;
static _Thread_local int	retained;
static _Thread_local int	skip_compile_lock;
static _Thread_local int	accepted;
static _Thread_local long long	grant_time;

static long long	mono_ns(void)
{
	struct timespec	now;

	assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
	return ((long long)now.tv_sec * 1000000000 + now.tv_nsec);
}

static t_metrics	*local_metrics(void)
{
	return (&metrics[coder_id < 0 ? 0 : coder_id]);
}

void	bench_set_coder(int id)
{
	coder_id = id;
}

static void	destroy_extra(void)
{
	while (coder_conditions_initialized)
		assert(pthread_cond_destroy(&coder_conditions[--coder_conditions_initialized]) == 0);
}

t_sim	*bench_init_sim(const t_config *config)
{
	const char	*mode = getenv("CODEXION_ALTERNATIVE");

	assert(mode);
	variant = BASE;
	if (strcmp(mode, "neighbor") == 0)
		variant = NEIGHBOR;
	else if (strcmp(mode, "joined") == 0)
		variant = JOINED;
	else
		assert(strcmp(mode, "base") == 0);
	simulation = experiment_init_sim(config);
	if (simulation && variant == NEIGHBOR)
	{
		assert(config->number_of_coders <= 128);
		while (coder_conditions_initialized < config->number_of_coders)
		{
			if (pthread_cond_init(&coder_conditions[coder_conditions_initialized], NULL) != 0)
			{
				destroy_extra();
				experiment_destroy_sim(simulation);
				simulation = NULL;
				return (NULL);
			}
			coder_conditions_initialized++;
		}
	}
	return (simulation);
}

void	bench_run_actions(t_coder *coder)
{
	coder_id = coder->id;
	run_actions(coder);
	assert(!retained && !skip_compile_lock);
	coder_id = 0;
}

void	*bench_monitor_routine(void *arg)
{
	void	*result;

	coder_id = -1;
	result = monitor_routine(arg);
	coder_id = 0;
	return (result);
}

int	bench_mutex_lock(pthread_mutex_t *mutex)
{
	long long	begin;
	long long	elapsed;
	t_metrics	*item;
	int	result;

	if (!simulation || mutex != &simulation->mutex || !coder_id)
		return (pthread_mutex_lock(mutex));
	item = local_metrics();
	if (variant == JOINED && skip_compile_lock)
	{
		assert(retained && phase == COMPILE);
		skip_compile_lock = 0;
		retained = 0;
		item->skipped++;
		return (0);
	}
	begin = mono_ns();
	result = pthread_mutex_lock(mutex);
	elapsed = mono_ns() - begin;
	item->calls++;
	item->total_ns += elapsed;
	if (elapsed > item->max_ns)
		item->max_ns = elapsed;
	item->over_1ms += elapsed > 1000000;
	item->over_10ms += elapsed > 10000000;
	if (phase == COMPILE)
	{
		item->compile_calls++;
		if (elapsed > item->compile_max_ns)
			item->compile_max_ns = elapsed;
	}
	return (result);
}

int	bench_mutex_unlock(pthread_mutex_t *mutex)
{
	t_coder	*coder;

	if (variant == JOINED && inside_take && coder_id > 0 && mutex == &simulation->mutex)
	{
		coder = &simulation->coders[coder_id - 1];
		if (coder->left->holder_id == coder_id && coder->right->holder_id == coder_id)
		{
			assert(!retained);
			retained = 1;
			local_metrics()->retained++;
			return (0);
		}
	}
	return (pthread_mutex_unlock(mutex));
}

int	bench_take_dongles(t_coder *coder)
{
	int	result;

	phase = TAKE;
	inside_take = 1;
	result = take_dongles(coder);
	inside_take = 0;
	if (variant == JOINED)
		assert(retained == (result == 1));
	phase = OTHER;
	return (result);
}

int	bench_perform_action(t_coder *coder, t_coder_state state, long long duration)
{
	int	result;
	long long	elapsed;

	phase = (int)state;
	accepted = 0;
	if (variant == JOINED && state == CODER_COMPILING)
	{
		assert(retained);
		skip_compile_lock = 1;
	}
	result = perform_action(coder, state, duration);
	assert(!retained && !skip_compile_lock);
	if (state == CODER_COMPILING && !accepted && grant_time)
	{
		elapsed = mono_ns() - grant_time;
		local_metrics()->rejected++;
		if (elapsed > local_metrics()->rejected_max_ns)
			local_metrics()->rejected_max_ns = elapsed;
	}
	phase = OTHER;
	return (result);
}

int	bench_release_dongles(t_coder *coder)
{
	int	result;

	phase = RELEASE;
	result = release_dongles(coder);
	grant_time = 0;
	phase = OTHER;
	return (result);
}

static int	before(const t_request *a, const t_request *b, t_scheduler scheduler)
{
	if (scheduler == SCHEDULER_EDF && a->deadline != b->deadline)
		return (a->deadline < b->deadline);
	if (a->arrival_order != b->arrival_order)
		return (a->arrival_order < b->arrival_order);
	return (a->coder_id < b->coder_id);
}

int	bench_remove_request_locked(t_coder *coder)
{
	t_heap	*heaps[2] = {&coder->left->requests, &coder->right->requests};
	int	grant = !coder->sim->stopped;
	int	i;
	int	j;
	int	result;

	if (grant)
	{
		assert(!coder->left->holder_id && !coder->right->holder_id);
		for (i = 0; i < 2; i++)
		{
			assert(heap_peek(heaps[i]) == &coder->request);
			for (j = 0; j < heaps[i]->size; j++)
				assert(!before(heaps[i]->items[j], &coder->request, coder->sim->config.scheduler));
		}
	}
	result = remove_request_locked(coder);
	if (result && grant)
	{
		grant_time = mono_ns();
		local_metrics()->grants++;
	}
	return (result);
}

int	bench_can_compile_locked(t_coder *coder, long long now)
{
	int	result;
	long long	elapsed;

	result = can_compile_locked(coder, now);
	if (result)
	{
		assert(grant_time);
		accepted = 1;
		elapsed = mono_ns() - grant_time;
		local_metrics()->starts++;
		local_metrics()->handoff_total_ns += elapsed;
		if (elapsed > local_metrics()->handoff_max_ns)
			local_metrics()->handoff_max_ns = elapsed;
	}
	return (result);
}

int	bench_resource_wait_change_locked(t_sim *sim, const struct timespec *deadline)
{
	int	result;

	if (coder_id > 0)
		local_metrics()->resource_waits++;
	if (variant != NEIGHBOR)
		return (experiment_resource_wait_change_locked(sim, deadline));
	assert(coder_id > 0 && coder_id <= sim->config.number_of_coders);
	if (deadline)
		result = pthread_cond_timedwait(&coder_conditions[coder_id - 1], &sim->mutex, deadline);
	else
		result = pthread_cond_wait(&coder_conditions[coder_id - 1], &sim->mutex);
	if (result != 0 && result != ETIMEDOUT)
		stop_sim_locked(sim, 1);
	return (!sim->stopped);
}

int	bench_resource_broadcast(pthread_cond_t *condition)
{
	int	left;
	int	right;
	int	result;
	int	other;

	if (variant != NEIGHBOR)
	{
		release_broadcasts++;
		return (experiment_resource_broadcast(condition));
	}
	assert(coder_id > 0);
	left = (coder_id + simulation->config.number_of_coders - 2) % simulation->config.number_of_coders;
	right = coder_id % simulation->config.number_of_coders;
	target_signals++;
	result = pthread_cond_signal(&coder_conditions[left]);
	if (right != left)
	{
		target_signals++;
		other = pthread_cond_signal(&coder_conditions[right]);
		if (!result)
			result = other;
	}
	return (result);
}

int	bench_control_broadcast(pthread_cond_t *condition)
{
	int	result;
	int	other;
	int	i;

	result = experiment_control_broadcast(condition);
	if (variant == NEIGHBOR && simulation->stopped)
		for (i = 0; i < coder_conditions_initialized; i++)
		{
			other = pthread_cond_broadcast(&coder_conditions[i]);
			if (!result)
				result = other;
		}
	return (result);
}

void	bench_destroy_sim(t_sim *sim)
{
	int	i;
	t_metrics	*m;

	fprintf(stderr, "{\"kind\":\"alternative\",\"variant\":%d,"
		"\"target_signals\":%llu,\"release_broadcasts\":%llu}\n",
		variant, target_signals, release_broadcasts);
	for (i = 0; i <= sim->config.number_of_coders; i++)
	{
		m = &metrics[i];
		fprintf(stderr, "{\"kind\":\"mutex_stats\",\"coder\":%d,\"calls\":%llu,"
			"\"total_ns\":%llu,\"max_ns\":%lld,\"over_1ms\":%llu,\"over_10ms\":%llu,"
			"\"compile_calls\":%llu,\"compile_max_ns\":%lld,\"resource_waits\":%llu,"
			"\"grants\":%llu,\"starts\":%llu,\"handoff_total_ns\":%llu,"
			"\"handoff_max_ns\":%lld,\"rejected\":%llu,\"rejected_max_ns\":%lld,"
			"\"retained\":%llu,\"skipped\":%llu}\n", i, m->calls, m->total_ns,
			m->max_ns, m->over_1ms, m->over_10ms, m->compile_calls, m->compile_max_ns,
			m->resource_waits, m->grants, m->starts, m->handoff_total_ns,
			m->handoff_max_ns, m->rejected, m->rejected_max_ns, m->retained, m->skipped);
	}
	destroy_extra();
	experiment_destroy_sim(sim);
	simulation = NULL;
}
