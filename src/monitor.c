/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   monitor.c                                          :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <stdio.h>

static void	log_burnout(t_sim *sim, t_coder *coder, long long now)
{
	pthread_mutex_lock(&sim->log_mutex);
	printf("%lld %d burned out\n", now - sim->start_time, coder->id);
	pthread_mutex_unlock(&sim->log_mutex);
	stop_sim_locked(sim, 0);
}

void	*monitor_routine(void *arg)
{
	t_sim			*sim;
	t_coder			*coder;
	struct timespec	deadline;
	long long		now;

	sim = arg;
	if (!wait_for_start(sim))
		return (NULL);
	pthread_mutex_lock(&sim->mutex);
	while (!sim->stopped)
	{
		coder = earliest_coder(sim);
		if (!get_action_timing(0, &now, &deadline))
			stop_sim_locked(sim, 1);
		else if (now > coder_deadline(coder))
			log_burnout(sim, coder, now);
		else
		{
			deadline.tv_sec = (coder_deadline(coder) + 1) / 1000;
			deadline.tv_nsec = ((coder_deadline(coder) + 1) % 1000) * 1000000;
			wait_condition_locked(sim, &sim->condition, &deadline);
		}
	}
	pthread_mutex_unlock(&sim->mutex);
	return (NULL);
}
