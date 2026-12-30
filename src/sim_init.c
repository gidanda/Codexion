/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   sim_init.c                                         :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <stdlib.h>

static void	init_sim_fields(t_sim *sim, const t_config *config)
{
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
}

static int	init_conditions(t_sim *sim)
{
	if (pthread_cond_init(&sim->condition, NULL) != 0)
		return (0);
	if (pthread_cond_init(&sim->initial_condition, NULL) != 0)
	{
		pthread_cond_destroy(&sim->condition);
		return (0);
	}
	return (1);
}

static int	init_sync(t_sim *sim)
{
	if (pthread_mutex_init(&sim->mutex, NULL) != 0)
		return (0);
	if (!init_conditions(sim))
	{
		pthread_mutex_destroy(&sim->mutex);
		return (0);
	}
	if (pthread_mutex_init(&sim->log_mutex, NULL) != 0)
	{
		pthread_cond_destroy(&sim->initial_condition);
		pthread_cond_destroy(&sim->condition);
		pthread_mutex_destroy(&sim->mutex);
		return (0);
	}
	return (1);
}

t_sim	*init_sim(const t_config *config)
{
	t_sim	*sim;

	sim = malloc(sizeof(t_sim));
	if (!sim)
		return (NULL);
	init_sim_fields(sim, config);
	if (!init_sync(sim))
	{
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
