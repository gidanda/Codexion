#include "codexion.h"
#include <assert.h>

t_sim	*experiment_init_sim(const t_config *config);
void	experiment_destroy_sim(t_sim *sim);
int	experiment_resource_wait_change_locked(t_sim *sim,
		const struct timespec *deadline);

static t_sim	*simulation;
static pthread_cond_t	ready = PTHREAD_COND_INITIALIZER;
static int	entered;
static int	roles[5] = {0, 1, 2, 3, 4};

static void	*waiter(void *arg)
{
	int	role = *(int *)arg;
	struct timespec	deadline;
	long long	now;

	assert(get_action_timing(60000, &now, &deadline));
	assert(pthread_mutex_lock(&simulation->mutex) == 0);
	entered++;
	assert(pthread_cond_broadcast(&ready) == 0);
	if (role == 4)
	{
		assert(pthread_mutex_unlock(&simulation->mutex) == 0);
		assert(!wait_for_start(simulation));
		return (NULL);
	}
	if (role == 0)
		assert(!wait_until_locked(simulation, &deadline));
	else if (role == 1)
		assert(!wait_dongle_change_locked(simulation, &deadline));
	else
		assert(!experiment_resource_wait_change_locked(simulation,
				role == 2 ? NULL : &deadline));
	assert(pthread_mutex_unlock(&simulation->mutex) == 0);
	return (NULL);
}

int	main(void)
{
	t_config	config = {2, 1000, 0, 0, 0, 1, 0, SCHEDULER_EDF};
	pthread_t	threads[5];
	struct timespec	deadline;
	long long	now;
	int	i;

	simulation = experiment_init_sim(&config);
	assert(simulation);
	for (i = 0; i < 5; i++)
		assert(pthread_create(&threads[i], NULL, waiter, &roles[i]) == 0);
	assert(get_action_timing(1000, &now, &deadline));
	assert(pthread_mutex_lock(&simulation->mutex) == 0);
	while (entered < 5)
		assert(pthread_cond_timedwait(&ready, &simulation->mutex, &deadline) == 0);
	stop_sim_locked(simulation, 0);
	assert(pthread_mutex_unlock(&simulation->mutex) == 0);
	for (i = 0; i < 5; i++)
		assert(pthread_join(threads[i], NULL) == 0);
	assert(pthread_cond_destroy(&ready) == 0);
	experiment_destroy_sim(simulation);
	return (0);
}
