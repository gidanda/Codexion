/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   action_time.c                                      :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <errno.h>
#include <limits.h>

/* 限界値チェック */
/* 現在時刻をまずdeadlineへ保存 */
/* 現在時刻をmsに変換して保存 */
/* 行動時間を足して行動終了予定時刻を取得 */
/* くりあがり処理 */
int	get_action_timing(long long duration_ms, long long *now_ms,
		struct timespec *deadline)
{
	if (duration_ms < 0 || duration_ms > INT_MAX)
		return (0);
	if (clock_gettime(CLOCK_REALTIME, deadline) != 0)
		return (0);
	*now_ms = (long long)deadline->tv_sec * 1000
		+ deadline->tv_nsec / 1000000;
	deadline->tv_sec += duration_ms / 1000;
	deadline->tv_nsec += (duration_ms % 1000) * 1000000;
	if (deadline->tv_nsec >= 1000000000)
	{
		deadline->tv_sec++;
		deadline->tv_nsec -= 1000000000;
	}
	return (1);
}

/* Caller must hold sim->mutex; cond_wait releases it while sleeping. */
/* ETIMEOUTなら期限まで待った、0なら通知で起きた、それ以外はエラー */
/* 0の場合returnしないでループする */
int	wait_until_locked(t_sim *sim, const struct timespec *deadline)
{
	int	result;

	while (!sim->stopped)
	{
		result = pthread_cond_timedwait(&sim->condition, &sim->mutex,
				deadline);
		if (result == ETIMEDOUT)
			return (!sim->stopped);
		if (result != 0)
			stop_sim_locked(sim, 1);
	}
	return (0);
}

/* Caller holds sim->mutex and no dongle mutex. Recheck after each wake. */
int	wait_condition_locked(t_sim *sim, pthread_cond_t *condition,
		const struct timespec *deadline)
{
	int	result;

	if (!deadline)
		result = pthread_cond_wait(condition, &sim->mutex);
	else
		result = pthread_cond_timedwait(condition, &sim->mutex,
				deadline);
	if (result != 0 && result != ETIMEDOUT)
		stop_sim_locked(sim, 1);
	return (!sim->stopped);
}

/* Caller holds sim->mutex; return with it held after global stop. */
void	wait_for_stop_locked(t_sim *sim)
{
	while (!sim->stopped)
	{
		if (pthread_cond_wait(&sim->condition, &sim->mutex) != 0)
			stop_sim_locked(sim, 1);
	}
}

int	timespec_before(const struct timespec *a, const struct timespec *b)
{
	if (a->tv_sec != b->tv_sec)
		return (a->tv_sec < b->tv_sec);
	return (a->tv_nsec < b->tv_nsec);
}
