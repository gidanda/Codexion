/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   perform_action.c                                   :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <stdio.h>

static void	log_action(t_coder *coder, t_coder_state state, long long now)
{
	const char	*message;

	message = "is compiling";
	if (state == CODER_DEBUGGING)
		message = "is debugging";
	else if (state == CODER_REFACTORING)
		message = "is refactoring";
	pthread_mutex_lock(&coder->sim->log_mutex);
	printf("%lld %d %s\n", now - coder->sim->start_time, coder->id, message);
	pthread_mutex_unlock(&coder->sim->log_mutex);
}

/* stateが既定のものに含まれるか確認 */
/* 停止していなければ現在時刻と終了時刻を計算 */
/* 失敗した場合停止 */
/* state、時刻更新 */
/* ログ出力 */
/* durationが0なら何もしない。0以外なら実際に待つ */
int	perform_action(t_coder *coder, t_coder_state state, long long duration_ms)
{
	struct timespec	deadline;
	long long		now;
	int				completed;

	pthread_mutex_lock(&coder->sim->mutex);
	if (state < CODER_COMPILING || state > CODER_REFACTORING)
		stop_sim_locked(coder->sim, 1);
	if (!coder->sim->stopped
		&& !get_action_timing(duration_ms, &now, &deadline))
		stop_sim_locked(coder->sim, 1);
	completed = 0;
	if (!coder->sim->stopped && (state != CODER_COMPILING
			|| can_compile_locked(coder, now)))
	{
		coder->state = state;
		if (state == CODER_COMPILING)
			coder->last_compile_start = now;
		log_action(coder, state, now);
		completed = !coder->sim->stopped && (duration_ms == 0);
		if (!completed && !coder->sim->stopped)
			completed = wait_until_locked(coder->sim, &deadline);
	}
	pthread_mutex_unlock(&coder->sim->mutex);
	return (completed);
}
