/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   coders.c                                           :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

static void	*coder_routine(void *arg)
{
	t_coder	*coder;

	coder = arg;
	if (!wait_for_start(coder->sim))
		return (NULL);
	run_actions(coder);
	return (NULL);
}

/* 人数分のスレッドを立ち上げ */
static int	start_coders(t_coder *coders, int count)
{
	int	created;

	created = 0;
	while (created < count)
	{
		if (pthread_create(&coders[created].thread, NULL,
				coder_routine, &coders[created]) != 0)
			break ;
		created++;
	}
	return (created);
}

/* 人数分のスレッドをjoin */
static int	join_coders(t_coder *coders, int created)
{
	int	i;
	int	success;

	i = 0;
	success = 1;
	while (i < created)
	{
		if (pthread_join(coders[i].thread, NULL) != 0)
			success = 0;
		i++;
	}
	return (success);
}

static int	finish_coders(t_sim *sim, int created, int monitor_started)
{
	int	success;

	if (!join_coders(sim->coders, created))
	{
		if (monitor_started)
			pthread_join(sim->monitor_thread, NULL);
		return (0);
	}
	if (monitor_started && pthread_join(sim->monitor_thread, NULL) != 0)
		return (0);
	success = monitor_started && !sim->failed;
	destroy_sim(sim);
	return (success);
}

/* 配列確保 */
/* コーダースレッド立ち上げ、成功人数を返す */
/* コーダー人数分のjoin実行。失敗したら0を返す */
int	run_coders(const t_config *config)
{
	t_sim	*sim;
	int		created;
	int		success;

	if (!config || config->number_of_coders < 1)
		return (0);
	if (config->number_of_compiles_required == 0)
		return (1);
	sim = init_sim(config);
	if (!sim)
		return (0);
	sim->coders = init_coders(sim);
	if (!sim->coders)
	{
		destroy_sim(sim);
		return (0);
	}
	created = start_coders(sim->coders, config->number_of_coders);
	success = 0;
	if (created == config->number_of_coders)
		success = (pthread_create(&sim->monitor_thread, NULL,
					monitor_routine, sim) == 0);
	release_start(sim, !success);
	return (finish_coders(sim, created, success));
}
