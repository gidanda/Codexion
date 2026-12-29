#include "codexion.h"
#include <stddef.h>

/* Test-only control: monitor rechecks its deadline when its old timer expires. */
int	quiet_compile_broadcast(pthread_cond_t *condition)
{
	(void)condition;
	return (0);
}

/* Keep stop/cancellation notifications; omit notification on normal grants. */
int	quiet_request_broadcast(pthread_cond_t *condition)
{
	t_sim	*sim;

	sim = (t_sim *)((char *)condition - offsetof(t_sim, condition));
	if (sim->stopped)
		return (pthread_cond_broadcast(condition));
	return (0);
}
