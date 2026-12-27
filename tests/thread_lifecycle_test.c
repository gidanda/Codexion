#include "codexion.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>

static int	attempt;
static int	fail_at;
static int	joined;

/* Only coders.c is compiled with these two pthread names replaced. */
int	test_pthread_create(pthread_t *thread, const pthread_attr_t *attr,
		void *(*routine)(void *), void *arg)
{
	attempt++;
	if (attempt == fail_at)
		return (EAGAIN);
	return (pthread_create(thread, attr, routine, arg));
}

int	test_pthread_join(pthread_t thread, void **result)
{
	joined++;
	return (pthread_join(thread, result));
}

int	main(void)
{
	t_config	config = {8, 10000, 0, 0, 0, 2, 0, SCHEDULER_EDF};
	int			i;

	for (i = 1; i <= 9; i++)
	{
		attempt = 0;
		joined = 0;
		fail_at = i;
		assert(!run_coders(&config));
		assert(attempt == i && joined == i - 1);
	}
	fail_at = 0;
	attempt = 0;
	joined = 0;
	assert(run_coders(&config));
	assert(attempt == 9 && joined == 9);
	puts("Every coder/monitor creation failure and join count passed.");
	return (0);
}
