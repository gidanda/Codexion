#include "codexion.h"
#include <assert.h>
#include <stdio.h>

/* Test-only wrappers: dongle_access.c is compiled with the two names replaced. */
int	audit_register_request(t_coder *coder)
{
	int	result;

	result = register_coder_request(coder);
	if (result)
		fprintf(stderr, "request %llu %d %lld\n", coder->request.arrival_order,
			coder->id, coder->request.deadline - coder->sim->start_time);
	return (result);
}

/* Independently check all competing keys, rather than trusting the heap root. */
static void	check_competitors(t_coder *coder, t_heap *heap)
{
	t_request	*candidate;
	t_request	*self = &coder->request;
	int			i;
	int			found = 0;

	assert(heap->size >= 1 && heap->size <= 2);
	for (i = 0; i < heap->size; i++)
	{
		candidate = heap->items[i];
		assert(candidate);
		if (candidate == self)
			found++;
		else if (coder->sim->config.scheduler == SCHEDULER_EDF
			&& candidate->deadline != self->deadline)
			assert(candidate->deadline > self->deadline);
		else if (candidate->arrival_order != self->arrival_order)
			assert(candidate->arrival_order > self->arrival_order);
		else
			assert(candidate->coder_id > self->coder_id);
	}
	assert(found == 1);
}

int	audit_remove_request_locked(t_coder *coder)
{
	int	grant;
	int	result;

	grant = !coder->sim->stopped;
	if (grant)
	{
		assert(!coder->left->holder_id && !coder->right->holder_id);
		check_competitors(coder, &coder->left->requests);
		check_competitors(coder, &coder->right->requests);
	}
	result = remove_request_locked(coder);
	if (result)
		fprintf(stderr, "%s %llu %d %lld\n",
			grant ? "grant" : "cancel", coder->request.arrival_order,
			coder->id, coder->request.deadline - coder->sim->start_time);
	return (result);
}
