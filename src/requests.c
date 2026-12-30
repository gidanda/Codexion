/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   requests.c                                         :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <limits.h>

/* Check before changing keys that may already be referenced by either heap. */
static int	request_present(const t_heap *heap, const t_request *request)
{
	int	i;

	if (heap->size < 0 || heap->size > 2)
		return (1);
	i = 0;
	while (i < heap->size)
	{
		if (heap->items[i] == request
			|| heap->items[i]->coder_id == request->coder_id)
			return (1);
		i++;
	}
	return (0);
}

/* Caller holds sim->mutex and both distinct dongle mutexes. */
static int	push_request_pair(t_coder *coder)
{
	t_request	previous;
	t_scheduler	scheduler;

	previous = coder->request;
	scheduler = coder->sim->config.scheduler;
	coder->request.arrival_order = coder->sim->next_arrival_order;
	coder->request.deadline = coder_deadline(coder);
	if (!heap_push(&coder->left->requests, &coder->request, scheduler))
	{
		coder->request = previous;
		return (0);
	}
	if (!heap_push(&coder->right->requests, &coder->request, scheduler))
	{
		heap_remove(&coder->left->requests, &coder->request);
		coder->request = previous;
		return (0);
	}
	coder->sim->next_arrival_order++;
	return (1);
}

/* Caller holds sim->mutex. This function neither stops nor acquires dongles. */
int	register_request(t_coder *coder)
{
	int	success;

	if (coder->sim->stopped || coder->left == coder->right
		|| coder->sim->next_arrival_order == ULLONG_MAX
		|| coder->request.coder_id != coder->id)
		return (0);
	if (!lock_dongles(coder))
		return (0);
	success = 0;
	if (!request_present(&coder->left->requests, &coder->request)
		&& !request_present(&coder->right->requests, &coder->request))
		success = push_request_pair(coder);
	if (!unlock_dongles(coder))
		success = 0;
	return (success);
}

/* Caller holds sim->mutex and the relevant dongle mutexes. */
int	request_has_priority(const t_coder *coder)
{
	return (coder->left != coder->right
		&& heap_peek(&coder->left->requests) == &coder->request
		&& heap_peek(&coder->right->requests) == &coder->request);
}

/* Caller holds sim->mutex and both distinct dongle mutexes. */
int	remove_request_locked(t_coder *coder)
{
	int	success;

	if (coder->left == coder->right)
		return (0);
	success = heap_remove(&coder->left->requests, &coder->request);
	if (!heap_remove(&coder->right->requests, &coder->request))
		success = 0;
	return (success);
}
