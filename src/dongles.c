#include "codexion.h"
#include <stdlib.h>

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
		sim->dongles[i].available_at = 0;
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
