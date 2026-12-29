#include <assert.h>
#include <limits.h>
#include <pthread.h>

/* Test-only: one simulation per process, at most 128 dongles. */
static pthread_mutex_t	*mutexes[130];
static int				mutex_count;
static _Thread_local pthread_mutex_t	*held[4];
static _Thread_local int				held_ranks[4];
static _Thread_local int				depth;

static int	mutex_rank(pthread_mutex_t *mutex)
{
	int	i;

	for (i = 0; i < mutex_count; i++)
	{
		if (mutexes[i] == mutex)
		{
			if (i == 1)
				return (INT_MAX);
			return (i == 0 ? 0 : i - 1);
		}
	}
	assert(0 && "unregistered mutex");
	return (-1);
}

int	audit_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
	int	result;

	result = pthread_mutex_init(mutex, attr);
	if (result == 0)
	{
		assert(mutex_count < 130);
		mutexes[mutex_count++] = mutex;
	}
	return (result);
}

int	audit_mutex_lock(pthread_mutex_t *mutex)
{
	int	rank = mutex_rank(mutex);
	int	result;

	assert(depth < 4);
	if (depth == 0)
		assert(rank == 0);
	else
		assert(rank > held_ranks[depth - 1]);
	result = pthread_mutex_lock(mutex);
	if (result == 0)
	{
		held[depth] = mutex;
		held_ranks[depth++] = rank;
	}
	return (result);
}

int	audit_mutex_unlock(pthread_mutex_t *mutex)
{
	int	result;

	assert(depth > 0 && held[depth - 1] == mutex);
	result = pthread_mutex_unlock(mutex);
	if (result == 0)
		depth--;
	return (result);
}

int	audit_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	assert(depth == 1 && held[0] == mutex && held_ranks[0] == 0);
	return (pthread_cond_wait(condition, mutex));
}

int	audit_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex,
		const struct timespec *deadline)
{
	assert(depth == 1 && held[0] == mutex && held_ranks[0] == 0);
	return (pthread_cond_timedwait(condition, mutex, deadline));
}

int	audit_cond_broadcast(pthread_cond_t *condition)
{
	assert(depth >= 1 && held_ranks[0] == 0);
	return (pthread_cond_broadcast(condition));
}

int audit_cond_signal(pthread_cond_t *condition)
{
    assert(depth == 1 && held_ranks[0] == 0);
    return pthread_cond_signal(condition);
}
