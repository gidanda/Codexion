#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static struct timespec	fake_time;
static struct timespec	expected_deadline;
static int				clock_failure;
static int				wait_calls;
static int				notifications;
static int				wait_failure;
static int				stop_on_timeout;
static t_sim			*waiting_sim;

/* Only action_time.c is compiled with clock_gettime and timedwait replaced. */
int	test_clock_gettime(clockid_t clock, struct timespec *value)
{
	assert(clock == CLOCK_REALTIME);
	if (clock_failure)
		return (-1);
	*value = fake_time;
	return (0);
}

int	test_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	assert(condition == &waiting_sim->condition && mutex == &waiting_sim->mutex);
	assert(deadline->tv_sec == expected_deadline.tv_sec);
	assert(deadline->tv_nsec == expected_deadline.tv_nsec);
	wait_calls++;
	if (wait_failure)
		return (EINVAL);
	if (wait_calls <= notifications)
		return (0);
	if (stop_on_timeout)
		stop_sim_locked(waiting_sim, 0);
	return (ETIMEDOUT);
}

static void	test_deadline_calculation(void)
{
	const long long	durations[] = {0, 1, 999, 1000, 1501, INT_MAX};
	struct timespec	deadline;
	long long		now;
	long long		total;
	int				i;

	fake_time = (struct timespec){100, 999900000};
	for (i = 0; i < 6; i++)
	{
		assert(get_action_timing(durations[i], &now, &deadline));
		total = 100999900000LL + durations[i] * 1000000;
		assert(now == 100999);
		assert(deadline.tv_sec == total / 1000000000);
		assert(deadline.tv_nsec == total % 1000000000);
	}
	deadline = (struct timespec){7, 8};
	now = 9;
	assert(!get_action_timing(-1, &now, &deadline));
	assert(!get_action_timing((long long)INT_MAX + 1, &now, &deadline));
	assert(now == 9 && deadline.tv_sec == 7 && deadline.tv_nsec == 8);
	clock_failure = 1;
	assert(!get_action_timing(1, &now, &deadline));
	assert(now == 9 && deadline.tv_sec == 7 && deadline.tv_nsec == 8);
	clock_failure = 0;
}

static t_sim	*fixture(void)
{
	t_config	config = {1, 500, 0, 0, 0, 1, 0, SCHEDULER_EDF};
	t_sim		*sim = init_sim(&config);

	assert(sim);
	sim->start_time = 1000;
	sim->started = 1;
	sim->coders = malloc(sizeof(t_coder));
	assert(sim->coders);
	sim->coders[0] = (t_coder){.id = 1, .sim = sim};
	return (sim);
}

static void	test_wait_deadlines(void)
{
	t_sim			*sim = fixture();
	struct timespec	deadline;

	waiting_sim = sim;
	expected_deadline = (struct timespec){123, 456789000};
	deadline = expected_deadline;
	assert(pthread_mutex_lock(&sim->mutex) == 0);
	notifications = 3;
	assert(wait_until_locked(sim, &deadline));
	assert(wait_calls == 4);
	wait_calls = 0;
	notifications = 0;
	expected_deadline = (struct timespec){1, 501000000};
	deadline = expected_deadline;
	assert(wait_dongle_change_locked(sim, 1501));
	assert(wait_calls == 1);
	wait_calls = 0;
	notifications = 1;
	assert(wait_dongle_change_locked(sim, 1501));
	assert(wait_calls == 1);
	wait_calls = 0;
	notifications = 0;
	stop_on_timeout = 1;
	assert(!wait_until_locked(sim, &deadline));
	assert(sim->stopped && !sim->failed);
	stop_on_timeout = 0;
	sim->stopped = 0;
	wait_failure = 1;
	assert(!wait_until_locked(sim, &deadline));
	assert(sim->stopped && sim->failed);
	wait_failure = 0;
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	destroy_sim(sim);
}

static void	test_burnout_boundaries(void)
{
	t_sim		*sim = fixture();
	t_coder		*coder = &sim->coders[0];
	pthread_t	monitor;

	assert(pthread_mutex_lock(&sim->mutex) == 0);
	assert(coder_deadline(coder) == 1500);
	assert(can_compile_locked(coder, 1500));
	assert(!can_compile_locked(coder, 1501));
	assert(coder->last_compile_start == 0);
	coder->last_compile_start = 1200;
	assert(coder_deadline(coder) == 1700);
	assert(can_compile_locked(coder, 1700));
	assert(!can_compile_locked(coder, 1701));
	coder->last_compile_start = 0;
	fake_time = (struct timespec){1, 500000000};
	finish_sim_locked(sim);
	assert(sim->stopped && !sim->failed);
	sim->stopped = 0;
	fake_time = (struct timespec){1, 501000000};
	assert(pthread_create(&monitor, NULL, monitor_routine, sim) == 0);
	finish_sim_locked(sim);
	assert(sim->stopped && !sim->failed);
	assert(pthread_mutex_unlock(&sim->mutex) == 0);
	assert(pthread_join(monitor, NULL) == 0);
	destroy_sim(sim);
}

static void	test_zero_action(void)
{
	t_sim	*sim = fixture();

	fake_time = (struct timespec){1, 500000000};
	wait_calls = 0;
	assert(perform_action(&sim->coders[0], CODER_COMPILING, 0));
	assert(sim->coders[0].last_compile_start == 1500);
	assert(wait_calls == 0);
	fake_time = (struct timespec){2, 1000000};
	assert(!perform_action(&sim->coders[0], CODER_COMPILING, 0));
	assert(sim->coders[0].last_compile_start == 1500);
	destroy_sim(sim);
}

/* Reproduce the integer-ms cooldown rounding; do not hide it as OS jitter. */
static void	test_cooldown_rounding(void)
{
	t_config	config = {2, 500, 0, 0, 0, 1, 10, SCHEDULER_EDF};
	t_sim		*sim = init_sim(&config);
	t_coder		*coder;

	assert(sim);
	sim->start_time = 1000;
	sim->started = 1;
	sim->coders = malloc(2 * sizeof(t_coder));
	assert(sim->coders);
	sim->coders[0] = (t_coder){.id = 1, .sim = sim,
		.left = &sim->dongles[0], .right = &sim->dongles[1],
		.request = {1, 0, 0}};
	coder = &sim->coders[0];
	coder->left->holder_id = 1;
	coder->right->holder_id = 1;
	fake_time = (struct timespec){1, 900000};
	assert(release_dongles(coder));
	assert(coder->left->available_at == 1010);
	assert(coder->right->available_at == 1010);
	fake_time = (struct timespec){1, 10000000};
	assert(take_dongles(coder));
	assert(1010000000LL - 1000900000LL == 9100000);
	assert(release_dongles(coder));
	destroy_sim(sim);
}

int	main(void)
{
	test_deadline_calculation();
	test_wait_deadlines();
	test_burnout_boundaries();
	test_zero_action();
	test_cooldown_rounding();
	puts("Deadline arithmetic, fixed waits, boundary rules and zero action passed.");
	return (0);
}
