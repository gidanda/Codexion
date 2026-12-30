/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   dongle_release.c                                   :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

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

void	cancel_request_locked(t_coder *coder)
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
