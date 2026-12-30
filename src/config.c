/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   config.c                                           :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <limits.h>
#include <string.h>

static int	parse_scheduler(const char *str, t_scheduler *scheduler)
{
	if (!str || !scheduler)
		return (0);
	if (strcmp(str, "fifo") == 0)
		*scheduler = SCHEDULER_FIFO;
	else if (strcmp(str, "edf") == 0)
		*scheduler = SCHEDULER_EDF;
	else
		return (0);
	return (1);
}

/* 数値引数処理をまとめて実行 */
static int	parse_numeric_args(char **argv, long long *values,
		t_parse_issue *issue)
{
	int	i;

	i = 0;
	while (i < 7)
	{
		issue->arg_index = i + 1;
		issue->kind = parse_number(argv[i + 1], INT_MAX, &values[i]);
		if (issue->kind == PARSE_OK && i == 0 && values[i] == 0)
			issue->kind = PARSE_ZERO_CODERS;
		if (issue->kind != PARSE_OK)
			return (0);
		i++;
	}
	return (1);
}

static void	store_config(t_config *config, const long long *values)
{
	config->number_of_coders = (int)values[0];
	config->time_to_burnout = values[1];
	config->time_to_compile = values[2];
	config->time_to_debug = values[3];
	config->time_to_refactor = values[4];
	config->number_of_compiles_required = (int)values[5];
	config->dongle_cooldown = values[6];
}

/* 不正入力検知 */
/* 数値引数処理をし、コーダー人数の下限をチェック */
/* スケジューラーチェック */
/* 保存先に保存 */
int	parse_config_with_issue(int argc, char **argv, t_config *config,
		t_parse_issue *issue)
{
	t_config	temporary;
	long long	values[7];

	if (!issue)
		return (0);
	issue->arg_index = 0;
	issue->kind = PARSE_ARGUMENT_COUNT;
	if (argc != 9)
		return (0);
	issue->kind = PARSE_INVALID_STATE;
	if (!argv || !config)
		return (0);
	if (!parse_numeric_args(argv, values, issue))
		return (0);
	issue->arg_index = 8;
	issue->kind = PARSE_INVALID_SCHEDULER;
	if (!parse_scheduler(argv[8], &temporary.scheduler))
		return (0);
	store_config(&temporary, values);
	*config = temporary;
	issue->kind = PARSE_OK;
	issue->arg_index = 0;
	return (1);
}

int	parse_config(int argc, char **argv, t_config *config)
{
	t_parse_issue	issue;

	return (parse_config_with_issue(argc, argv, config, &issue));
}
