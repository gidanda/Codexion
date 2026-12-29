#include "codexion.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Include the real implementation to exercise its private completion helper. */
#include "../src/actions.c"

int	main(void)
{
	t_config		config = {2, INT_MAX, 0, 0, 0, INT_MAX, 0, SCHEDULER_EDF};
	t_sim			*sim = init_sim(&config);
	struct timespec	unused;
	long long		now;
	t_coder			*coder;

	assert(sim && get_action_timing(0, &now, &unused));
	sim->start_time = now;
	sim->started = 1;
	sim->coders = malloc(2 * sizeof(t_coder));
	assert(sim->coders);
	memset(sim->coders, 0, 2 * sizeof(t_coder));
	coder = &sim->coders[0];
	coder->sim = sim;
	coder->id = 1;
	coder->compile_count = INT_MAX - 2;
	assert(record_compile_completion(coder));
	assert(coder->compile_count == INT_MAX - 1 && sim->completed_coders == 0);
	assert(record_compile_completion(coder));
	assert(coder->compile_count == INT_MAX && sim->completed_coders == 1);
	assert(record_compile_completion(coder));
	assert(coder->compile_count == INT_MAX && sim->completed_coders == 1);
	coder = &sim->coders[1];
	coder->sim = sim;
	coder->id = 2;
	coder->compile_count = INT_MAX - 1;
	assert(!record_compile_completion(coder));
	assert(sim->completed_coders == 2 && sim->stopped && !sim->failed);
	assert(coder->compile_count == INT_MAX);
	assert(!record_compile_completion(coder));
	assert(sim->completed_coders == 2 && coder->compile_count == INT_MAX);
	destroy_sim(sim);
	return (0);
}
