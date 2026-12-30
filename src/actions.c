/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   actions.c                                          :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

/* 要求コンパイル回数より少ない場合、コンパイル回数を増やす */
/* 要求コンパイル回数を満たした場合、達成人数を増やす */
/* 要求コンパイル済み人数を満たした場合、停止 */
/* 続行できるかを確認し、ロック解除 */
static int	record_compile_completion(t_coder *coder)
{
	t_sim	*sim;
	int		keep_running;

	sim = coder->sim;
	pthread_mutex_lock(&sim->mutex);
	if (coder->compile_count < sim->config.number_of_compiles_required)
	{
		coder->compile_count++;
		if (coder->compile_count == sim->config.number_of_compiles_required)
			sim->completed_coders++;
	}
	if (sim->completed_coders == sim->config.number_of_coders)
		finish_sim_locked(sim);
	keep_running = !sim->stopped;
	pthread_mutex_unlock(&sim->mutex);
	return (keep_running);
}

static int	compile_code(t_coder *coder)
{
	int	completed;

	if (!take_dongles(coder))
		return (0);
	completed = perform_action(coder, CODER_COMPILING,
			coder->sim->config.time_to_compile);
	if (!release_dongles(coder))
		return (0);
	if (!completed)
		return (0);
	return (record_compile_completion(coder));
}

static int	debug_code(t_coder *coder)
{
	return (perform_action(coder, CODER_DEBUGGING,
			coder->sim->config.time_to_debug));
}

static int	refactor_code(t_coder *coder)
{
	return (perform_action(coder, CODER_REFACTORING,
			coder->sim->config.time_to_refactor));
}

/* コーダーの行動ループ */
/* ループの中断、再開を組み合わせてコーダーの交代 */
void	run_actions(t_coder *coder)
{
	while (1)
	{
		if (!compile_code(coder))
			break ;
		if (!debug_code(coder))
			break ;
		if (!refactor_code(coder))
			break ;
	}
	pthread_mutex_lock(&coder->sim->mutex);
	wait_for_stop_locked(coder->sim);
	coder->state = CODER_FINISHED;
	pthread_mutex_unlock(&coder->sim->mutex);
}
