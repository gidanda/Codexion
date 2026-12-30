/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   dongles.c                                          :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <stdlib.h>

/* ドングルの各値の初期化、採番 */
int	init_dongles(t_sim *sim)
{
	int	i;
	int	count;

	count = sim->config.number_of_coders;
	if (count < 1 || (size_t)count > (size_t)-1 / sizeof(t_dongle))
		return (0);
	sim->dongles = malloc(sizeof(t_dongle) * (size_t)count);
	if (!sim->dongles)
		return (0);
	i = 0;
	while (i < count)
	{
		sim->dongles[i].id = i;
		sim->dongles[i].holder_id = 0;
		sim->dongles[i].available_at.tv_sec = 0;
		sim->dongles[i].available_at.tv_nsec = 0;
		heap_init(&sim->dongles[i].requests);
		if (pthread_mutex_init(&sim->dongles[i].mutex, NULL) != 0)
			return (0);
		sim->dongles_initialized++;
		i++;
	}
	return (1);
}

void	destroy_dongles(t_sim *sim)
{
	while (sim->dongles_initialized > 0)
	{
		sim->dongles_initialized--;
		pthread_mutex_destroy(
			&sim->dongles[sim->dongles_initialized].mutex);
	}
	free(sim->dongles);
	sim->dongles = NULL;
}

/* Caller holds sim->mutex; the two dongles must be distinct. */
int	lock_dongles(t_coder *coder)
{
	t_dongle	*first;
	t_dongle	*second;

	first = coder->left;
	second = coder->right;
	if (first->id > second->id)
	{
		first = coder->right;
		second = coder->left;
	}
	if (pthread_mutex_lock(&first->mutex) != 0)
		return (0);
	if (pthread_mutex_lock(&second->mutex) != 0)
	{
		pthread_mutex_unlock(&first->mutex);
		return (0);
	}
	return (1);
}

/* Release in reverse ID order, before sleeping on sim->condition. */
int	unlock_dongles(t_coder *coder)
{
	t_dongle	*first;
	t_dongle	*second;
	int			success;

	first = coder->left;
	second = coder->right;
	if (first->id > second->id)
	{
		first = coder->right;
		second = coder->left;
	}
	success = (pthread_mutex_unlock(&second->mutex) == 0);
	if (pthread_mutex_unlock(&first->mutex) != 0)
		success = 0;
	return (success);
}
