/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   initial_requests.c                                 :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

/* Odd rings leave the last coder until both non-adjacent groups register. */
/* The comment above records the earlier trial; all odds now precede evens. */
static int	initial_request_rank(const t_coder *coder)
{
	int	count;

	count = coder->sim->config.number_of_coders;
	if (coder->id % 2)
		return ((coder->id - 1) / 2);
	return (count / 2 + count % 2 + coder->id / 2 - 1);
}

/* Caller holds sim->mutex and no dongle mutex while waiting. */
int	register_coder_request(t_coder *coder)
{
	int	target;

	target = coder->sim->config.number_of_coders;
	if (!coder->initial_request_done)
		target = initial_request_rank(coder);
	while (!coder->sim->stopped
		&& coder->sim->initial_requests_registered < target)
	{
		if (pthread_cond_wait(&coder->sim->initial_condition,
				&coder->sim->mutex) != 0)
			stop_sim_locked(coder->sim, 1);
	}
	if (!register_request(coder))
		return (0);
	if (!coder->initial_request_done)
	{
		coder->initial_request_done = 1;
		coder->sim->initial_requests_registered++;
		if (pthread_cond_broadcast(&coder->sim->initial_condition) != 0)
			stop_sim_locked(coder->sim, 1);
	}
	return (1);
}
