/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   dongle_wait.c                                      :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

void	wait_for_resource_locked(t_coder *coder,
		const struct timespec *available_at)
{
	const struct timespec	*deadline;

	deadline = NULL;
	if (available_at->tv_sec || available_at->tv_nsec)
		deadline = available_at;
	wait_condition_locked(coder->sim, &coder->resource_condition, deadline);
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
