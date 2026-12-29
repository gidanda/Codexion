#include "codexion.h"
#include <stdio.h>

static void	log_dongles(t_coder *coder, long long now)
{
	pthread_mutex_lock(&coder->sim->log_mutex);
	printf("%lld %d has taken a dongle\n",
		now - coder->sim->start_time, coder->id);
	printf("%lld %d has taken a dongle\n",
		now - coder->sim->start_time, coder->id);
	pthread_mutex_unlock(&coder->sim->log_mutex);
}

/* Caller holds sim->mutex. No ownership is changed unless both are ready. */
static int	try_take_dongles(t_coder *coder, struct timespec *available_at,
		int *registered)
{
	struct timespec	current;
	long long		now;
	int				taken;

	if (!lock_dongles(coder))
		return (-1);
	taken = 0;
	available_at->tv_sec = 0;
	available_at->tv_nsec = 0;
	if (!get_action_timing(0, &now, &current))
		taken = -1;
	else if (request_has_priority(coder)
		&& !coder->left->holder_id && !coder->right->holder_id)
	{
		//利用可能時刻取得
		*available_at = coder->left->available_at;
		if (timespec_before(available_at, &coder->right->available_at))
			*available_at = coder->right->available_at;
		//時刻条件満たしてたら保持者id更新
		if (!timespec_before(&current, available_at))
		{
			taken = -1;
			if (remove_request_locked(coder))
			{
				*registered = 0;
				coder->left->holder_id = coder->id;
				coder->right->holder_id = coder->id;
				taken = 1;
				log_dongles(coder, now);
			}
		}
	}
	if (!unlock_dongles(coder))
	{
		stop_sim_locked(coder->sim, 1);
		if (taken != 1)
			return (-1);
	}
	return (taken);
}

int	take_dongles(t_coder *coder)
{
	struct timespec	available_at;
	const struct timespec	*deadline;
	int				taken;
	int				registered;

	pthread_mutex_lock(&coder->sim->mutex);
	coder->state = CODER_WAITING;
	taken = 0;
	registered = 0;
	if (!coder->sim->stopped && coder->left != coder->right)
	{
		registered = register_coder_request(coder);
		if (!registered && !coder->sim->stopped)
			stop_sim_locked(coder->sim, 1);
	}
	while (!coder->sim->stopped && !taken)
	{
		available_at.tv_sec = 0;
		available_at.tv_nsec = 0;
		if (registered)
		//taken=0:まだ取得できない、1:両方取得できた、-1:エラー
			taken = try_take_dongles(coder, &available_at, &registered);
		if (taken < 0)
			stop_sim_locked(coder->sim, 1);
		else if (!taken)
		{
			deadline = NULL;
			if (available_at.tv_sec || available_at.tv_nsec)
				deadline = &available_at;
			wait_condition_locked(coder->sim,
				&coder->resource_condition, deadline);
		}
	}
	if (registered)
	{
		if (!lock_dongles(coder))
			stop_sim_locked(coder->sim, 1);
		else
		{
			if (!remove_request_locked(coder))
				stop_sim_locked(coder->sim, 1);
			if (!unlock_dongles(coder))
				stop_sim_locked(coder->sim, 1);
		}
	}
	pthread_mutex_unlock(&coder->sim->mutex);
	return (taken == 1);
}

static int	clear_holders(t_coder *coder)
{
	struct timespec	deadline;
	long long		now;
	int				success;

	if (coder->left->holder_id != coder->id
		|| coder->right->holder_id != coder->id)
		return (0);
	success = get_action_timing(coder->sim->config.dongle_cooldown,
			&now, &deadline);
	coder->left->holder_id = 0;
	coder->right->holder_id = 0;
	if (success)
	{
		coder->left->available_at = deadline;
		coder->right->available_at = coder->left->available_at;
	}
	return (success);
}

/* Caller holds sim->mutex; only adjacent coders share these dongles. */
static int	notify_neighbors(t_coder *coder)
{
	t_sim	*sim;
	int		previous;
	int		next;
	int		success;

	sim = coder->sim;
	previous = coder->id - 2;
	if (previous < 0)
		previous = sim->config.number_of_coders - 1;
	next = coder->id % sim->config.number_of_coders;
	success = (pthread_cond_signal(
			&sim->coders[previous].resource_condition) == 0);
	if (next != previous && pthread_cond_signal(
			&sim->coders[next].resource_condition) != 0)
		success = 0;
	return (success);
}

int	release_dongles(t_coder *coder)
{
	int	success;

	pthread_mutex_lock(&coder->sim->mutex);
	success = 0;
	if (coder->left != coder->right && lock_dongles(coder))
	{
		success = clear_holders(coder);
		if (!unlock_dongles(coder))
			success = 0;
	}
	if (!success)
		stop_sim_locked(coder->sim, 1);
	else if (!notify_neighbors(coder))
	{
		success = 0;
		stop_sim_locked(coder->sim, 1);
	}
	pthread_mutex_unlock(&coder->sim->mutex);
	return (success);
}
