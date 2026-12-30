/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   heap.c                                             :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

/* Stored requests must remain alive and their keys unchanged until removed. */
static int	request_before(const t_request *a, const t_request *b,
		t_scheduler scheduler)
{
	if (scheduler == SCHEDULER_EDF && a->deadline != b->deadline)
		return (a->deadline < b->deadline);
	if (a->arrival_order != b->arrival_order)
		return (a->arrival_order < b->arrival_order);
	return (a->coder_id < b->coder_id);
}

void	heap_init(t_heap *heap)
{
	heap->items[0] = NULL;
	heap->items[1] = NULL;
	heap->size = 0;
}

/* Caller provides synchronization and uses one policy for the heap lifetime. */
int	heap_push(t_heap *heap, t_request *request, t_scheduler scheduler)
{
	int	index;

	if (!heap || !request || heap->size < 0 || heap->size >= 2)
		return (0);
	if (scheduler != SCHEDULER_FIFO && scheduler != SCHEDULER_EDF)
		return (0);
	if (heap->size == 1 && (heap->items[0] == request
			|| heap->items[0]->coder_id == request->coder_id))
		return (0);
	index = heap->size;
	if (index > 0 && request_before(request, heap->items[0], scheduler))
	{
		heap->items[index] = heap->items[0];
		heap->items[0] = request;
	}
	else
		heap->items[index] = request;
	heap->size++;
	return (1);
}

t_request	*heap_peek(const t_heap *heap)
{
	if (!heap || heap->size < 1 || heap->size > 2)
		return (NULL);
	return (heap->items[0]);
}

/* At capacity two, removal leaves at most one item, so no sift is needed. */
int	heap_remove(t_heap *heap, const t_request *request)
{
	int	i;

	if (!heap || !request || heap->size < 1 || heap->size > 2)
		return (0);
	i = 0;
	while (i < heap->size && heap->items[i] != request)
		i++;
	if (i == heap->size)
		return (0);
	heap->size--;
	if (i < heap->size)
		heap->items[i] = heap->items[heap->size];
	heap->items[heap->size] = NULL;
	return (1);
}
