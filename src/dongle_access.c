/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   dongle_access.c                                    :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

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

static int	claim_dongles(t_coder *coder, struct timespec *available_at,
		const struct timespec *current, int *registered)
{
	*available_at = coder->left->available_at;
	if (timespec_before(available_at, &coder->right->available_at))
		*available_at = coder->right->available_at;
	if (timespec_before(current, available_at))
		return (0);
	if (!remove_request_locked(coder))
		return (-1);
	*registered = 0;
	coder->left->holder_id = coder->id;
	coder->right->holder_id = coder->id;
	log_dongles(coder, (long long)current->tv_sec * 1000
		+ current->tv_nsec / 1000000);
	return (1);
}

/* 利用可能時刻取得 */
/* 時刻条件満たしてたら保持者id更新 */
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
		taken = claim_dongles(coder, available_at, &current, registered);
	if (!unlock_dongles(coder))
	{
		stop_sim_locked(coder->sim, 1);
		if (taken != 1)
			return (-1);
	}
	return (taken);
}

static int	wait_for_dongles(t_coder *coder, int *registered)
{
	struct timespec			available_at;
	const struct timespec	*deadline;
	int						taken;

	available_at.tv_sec = 0;
	available_at.tv_nsec = 0;
	taken = 0;
	while (!coder->sim->stopped && !taken)
	{
		if (*registered)
			taken = try_take_dongles(coder, &available_at, registered);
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
	return (taken);
}

/* taken=0:まだ取得できない、1:両方取得できた、-1:エラー */
int	take_dongles(t_coder *coder)
{
	int	taken;
	int	registered;

	pthread_mutex_lock(&coder->sim->mutex);
	coder->state = CODER_WAITING;
	registered = 0;
	if (!coder->sim->stopped && coder->left != coder->right)
	{
		registered = register_coder_request(coder);
		if (!registered && !coder->sim->stopped)
			stop_sim_locked(coder->sim, 1);
	}
	taken = wait_for_dongles(coder, &registered);
	if (registered)
		cancel_request_locked(coder);
	pthread_mutex_unlock(&coder->sim->mutex);
	return (taken == 1);
}
