#include "codexion.h"
#include <stdlib.h>
#include <sys/time.h>

t_sim	*init_sim(const t_config *config)
{
	t_sim	*sim;

	sim = malloc(sizeof(t_sim));
	if (!sim)
		return (NULL);
	sim->config = *config;
	sim->coders = NULL;
	sim->dongles = NULL;
	sim->dongles_initialized = 0;
	sim->coder_conditions_initialized = 0;
	sim->started = 0;
	sim->stopped = 0;
	sim->failed = 0;
	sim->completed_coders = 0;
	sim->start_time = 0;
	sim->next_arrival_order = 0;
	sim->initial_requests_registered = 0;
	if (pthread_mutex_init(&sim->mutex, NULL) != 0)
	{
		free(sim);
		return (NULL);
	}
	if (pthread_cond_init(&sim->condition, NULL) != 0)
	{
		pthread_mutex_destroy(&sim->mutex);
		free(sim);
		return (NULL);
	}
	if (pthread_cond_init(&sim->initial_condition, NULL) != 0)
	{
		pthread_cond_destroy(&sim->condition);
		pthread_mutex_destroy(&sim->mutex);
		free(sim);
		return (NULL);
	}
	if (pthread_mutex_init(&sim->log_mutex, NULL) != 0)
	{
		pthread_cond_destroy(&sim->initial_condition);
		pthread_cond_destroy(&sim->condition);
		pthread_mutex_destroy(&sim->mutex);
		free(sim);
		return (NULL);
	}
	if (!init_dongles(sim))
	{
		destroy_sim(sim);
		return (NULL);
	}
	return (sim);
}

void	destroy_sim(t_sim *sim)
{
	int	i;

	i = 0;
	while (i < sim->coder_conditions_initialized)
	{
		pthread_cond_destroy(&sim->coders[i].resource_condition);
		i++;
	}
	pthread_cond_destroy(&sim->initial_condition);
	pthread_cond_destroy(&sim->condition);
	pthread_mutex_destroy(&sim->mutex);
	pthread_mutex_destroy(&sim->log_mutex);
	free(sim->coders);
	destroy_dongles(sim);
	free(sim);
}

int	wait_for_start(t_sim *sim)
{
	int	can_start;

	pthread_mutex_lock(&sim->mutex);
	//起こされた時に条件が変わっていないか確認するためのループ
	//開始も停止もされてない（まだ始まってないだけ）の時
	while (!sim->started && !sim->stopped)
	{
		if (pthread_cond_wait(&sim->condition, &sim->mutex) != 0)
		{
			stop_sim_locked(sim, 1);
		}
	}
	can_start = sim->started && !sim->stopped;
	pthread_mutex_unlock(&sim->mutex);
	return (can_start);
}

int	release_start(t_sim *sim, int abort_start)
{
	struct timeval	now;
	int				success;

	pthread_mutex_lock(&sim->mutex);
	if (abort_start || sim->stopped || gettimeofday(&now, NULL) != 0)
		stop_sim_locked(sim, 1);
	else
	{
		sim->start_time = (long long)now.tv_sec * 1000 + now.tv_usec / 1000;
		sim->started = 1;
	}
	success = !sim->stopped;
	pthread_cond_broadcast(&sim->condition);
	pthread_mutex_unlock(&sim->mutex);
	return (success);
}

/* Caller must hold sim->mutex. */
void	stop_sim_locked(t_sim *sim, int failed)
{
	int	i;

	sim->stopped = 1;
	if (failed)
		sim->failed = 1;
	pthread_cond_broadcast(&sim->condition);
	pthread_cond_broadcast(&sim->initial_condition);
	i = 0;
	while (i < sim->coder_conditions_initialized)
	{
		pthread_cond_broadcast(&sim->coders[i].resource_condition);
		i++;
	}
}
