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
static int	try_take_dongles(t_coder *coder, long long *available_at)
{
	struct timespec	unused;
	long long		now;
	int				taken;

	if (!lock_dongles(coder))
		return (-1);
	taken = 0;
	*available_at = 0;
	if (!get_action_timing(0, &now, &unused))
		taken = -1;
	else if (!coder->left->holder_id && !coder->right->holder_id)
	{
		//利用可能時刻取得
		*available_at = coder->left->available_at;
		if (coder->right->available_at > *available_at)
			*available_at = coder->right->available_at;
		//時刻条件満たしてたら保持者id更新
		if (now >= *available_at)
		{
			coder->left->holder_id = coder->id;
			coder->right->holder_id = coder->id;
			taken = 1;
			log_dongles(coder, now);
		}
	}
	if (!unlock_dongles(coder))
		return (-1);
	return (taken);
}

int	take_dongles(t_coder *coder)
{
	long long	available_at;
	int			taken;

	pthread_mutex_lock(&coder->sim->mutex);
	coder->state = CODER_WAITING;
	taken = 0;
	while (!coder->sim->stopped && !taken)
	{
		available_at = 0;
		if (coder->left != coder->right)
		//taken=0:まだ取得できない、1:両方取得できた、-1:エラー
			taken = try_take_dongles(coder, &available_at);
		if (taken < 0)
			stop_sim_locked(coder->sim, 1);
		else if (!taken)
			wait_dongle_change_locked(coder->sim, available_at);
	}
	pthread_mutex_unlock(&coder->sim->mutex);
	return (taken == 1);
}

static int	clear_holders(t_coder *coder)
{
	struct timespec	unused;
	long long		now;
	int				success;

	if (coder->left->holder_id != coder->id
		|| coder->right->holder_id != coder->id)
		return (0);
	success = get_action_timing(coder->sim->config.dongle_cooldown,
			&now, &unused);
	coder->left->holder_id = 0;
	coder->right->holder_id = 0;
	if (success)
	{
		coder->left->available_at = now + coder->sim->config.dongle_cooldown;
		coder->right->available_at = coder->left->available_at;
	}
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
	else if (pthread_cond_broadcast(&coder->sim->condition) != 0)
	{
		success = 0;
		stop_sim_locked(coder->sim, 1);
	}
	pthread_mutex_unlock(&coder->sim->mutex);
	return (success);
}
