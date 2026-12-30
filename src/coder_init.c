/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   coder_init.c                                       :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <stdlib.h>

static int	init_coder_conditions(t_sim *sim, t_coder *coders, int count)
{
	int	i;

	while (sim->coder_conditions_initialized < count)
	{
		i = sim->coder_conditions_initialized;
		if (pthread_cond_init(&coders[i].resource_condition, NULL) != 0)
		{
			while (sim->coder_conditions_initialized > 0)
			{
				sim->coder_conditions_initialized--;
				i = sim->coder_conditions_initialized;
				pthread_cond_destroy(&coders[i].resource_condition);
			}
			return (0);
		}
		sim->coder_conditions_initialized++;
	}
	return (1);
}

static void	init_coder(t_coder *coder, t_sim *sim, int i)
{
	coder->id = i + 1;
	coder->sim = sim;
	coder->left = &sim->dongles[i];
	coder->right = &sim->dongles[(i + 1) % sim->config.number_of_coders];
	coder->state = CODER_WAITING;
	coder->compile_count = 0;
	coder->last_compile_start = 0;
	coder->request.coder_id = coder->id;
	coder->request.arrival_order = 0;
	coder->request.deadline = 0;
	coder->initial_request_done = 0;
}

static t_coder	*allocate_coders(int count)
{
	if ((size_t)count > (size_t)-1 / sizeof(t_coder))
		return (NULL);
	return (malloc(sizeof(t_coder) * (size_t)count));
}

/* (size_t)-1はその型の最大値 */
/* それを'構造体1個のサイズ × 人数'が超えないか確認 */
/* idを各コーダーに付与 */
t_coder	*init_coders(t_sim *sim)
{
	t_coder	*coders;
	int		i;
	int		count;

	count = sim->config.number_of_coders;
	coders = allocate_coders(count);
	if (!coders)
		return (NULL);
	i = 0;
	while (i < count)
	{
		init_coder(&coders[i], sim, i);
		i++;
	}
	if (!init_coder_conditions(sim, coders, count))
	{
		free(coders);
		return (NULL);
	}
	return (coders);
}
