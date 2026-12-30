/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   monitor_state.c                                    :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

/* All deadline helpers are called with sim->mutex held. */
long long	coder_deadline(t_coder *coder)
{
	long long	base;

	base = coder->last_compile_start;
	if (!base)
		base = coder->sim->start_time;
	return (base + coder->sim->config.time_to_burnout);
}

t_coder	*earliest_coder(t_sim *sim)
{
	t_coder	*earliest;
	int		i;

	earliest = &sim->coders[0];
	i = 1;
	while (i < sim->config.number_of_coders)
	{
		if (coder_deadline(&sim->coders[i]) < coder_deadline(earliest))
			earliest = &sim->coders[i];
		i++;
	}
	return (earliest);
}

int	can_compile_locked(t_coder *coder, long long now)
{
	if (now <= coder_deadline(coder))
		return (1);
	if (pthread_cond_broadcast(&coder->sim->condition) != 0)
		stop_sim_locked(coder->sim, 1);
	return (0);
}

void	finish_sim_locked(t_sim *sim)
{
	struct timespec	unused;
	long long		now;

	if (sim->stopped)
		return ;
	if (!get_action_timing(0, &now, &unused))
		stop_sim_locked(sim, 1);
	else if (now <= coder_deadline(earliest_coder(sim)))
		stop_sim_locked(sim, 0);
	else
	{
		if (pthread_cond_broadcast(&sim->condition) != 0)
			stop_sim_locked(sim, 1);
		wait_for_stop_locked(sim);
	}
}
