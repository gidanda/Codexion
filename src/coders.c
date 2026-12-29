#include "codexion.h"
#include <stdio.h>
#include <stdlib.h>

static int	init_coder_conditions(t_sim *sim, t_coder *coders, int count)
{
	int	i;

	while (sim->coder_conditions_initialized < count)
	{
		i = sim->coder_conditions_initialized;
		if (pthread_cond_init(&coders[i].resource_condition, NULL) != 0)
		{
			while (sim->coder_conditions_initialized > 0)
			{
				sim->coder_conditions_initialized--;
				i = sim->coder_conditions_initialized;
				pthread_cond_destroy(&coders[i].resource_condition);
			}
			return (0);
		}
		sim->coder_conditions_initialized++;
	}
	return (1);
}

static t_coder	*init_coders(t_sim *sim)
{
	t_coder	*coders;
	int		i;
	int		count;

	count = sim->config.number_of_coders;
	//(size_t)-1はその型の最大値
	//それを'構造体1個のサイズ × 人数'が超えないか確認
	if ((size_t)count > (size_t)-1 / sizeof(t_coder))
		return (NULL);
	coders = malloc(sizeof(t_coder) * (size_t)count);
	if (!coders)
		return (NULL);
	i = 0;
	//idを各コーダーに付与
	while (i < count)
	{
		coders[i].id = i + 1;
		coders[i].sim = sim;
		coders[i].left = &sim->dongles[i];
		coders[i].right = &sim->dongles[(i + 1) % count];
		coders[i].state = CODER_WAITING;
		coders[i].compile_count = 0;
		coders[i].last_compile_start = 0;
		coders[i].request.coder_id = coders[i].id;
		coders[i].request.arrival_order = 0;
		coders[i].request.deadline = 0;
		coders[i].initial_request_done = 0;
		i++;
	}
	if (!init_coder_conditions(sim, coders, count))
	{
		free(coders);
		return (NULL);
	}
	return (coders);
}

static void	*coder_routine(void *arg)
{
	t_coder	*coder;

	coder = arg;
	if (!wait_for_start(coder->sim))
		return (NULL);
	run_actions(coder);
	return (NULL);
}

static int	start_coders(t_coder *coders, int count)
{
	int	created;

	created = 0;
	//人数分のスレッドを立ち上げ
	while (created < count)
	{
		if (pthread_create(&coders[created].thread, NULL,
				coder_routine, &coders[created]) != 0)
			break ;
		created++;
	}
	return (created);
}

static int	join_coders(t_coder *coders, int created)
{
	int	i;
	int	success;

	i = 0;
	success = 1;
	//人数分のスレッドをjoin
	while (i < created)
	{
		if (pthread_join(coders[i].thread, NULL) != 0)
			success = 0;
		i++;
	}
	return (success);
}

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
	//配列確保
	sim->coders = init_coders(sim);
	if (!sim->coders)
	{
		destroy_sim(sim);
		return (0);
	}
	//コーダースレッド立ち上げ、成功人数を返す
	created = start_coders(sim->coders, config->number_of_coders);
	success = 0;
	if (created == config->number_of_coders)
		success = (pthread_create(&sim->monitor_thread, NULL,
				monitor_routine, sim) == 0);
	release_start(sim, !success);
	//コーダー人数分のjoin実行。失敗したら0を返す
	if (!join_coders(sim->coders, created))
	{
		if (success)
			pthread_join(sim->monitor_thread, NULL);
		return (0);
	}
	if (success && pthread_join(sim->monitor_thread, NULL) != 0)
		return (0);
	success = success && !sim->failed;
	destroy_sim(sim);
	return (success);
}
