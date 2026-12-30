/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   main.c                                             :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"
#include <limits.h>
#include <stdio.h>

static const char	*argument_name(int index)
{
	const char	*names[8] = {"number_of_coders", "time_to_burnout",
		"time_to_compile", "time_to_debug", "time_to_refactor",
		"number_of_compiles_required", "dongle_cooldown", "scheduler"};

	return (names[index - 1]);
}

static const char	*error_reason(t_parse_error kind)
{
	if (kind == PARSE_EMPTY)
		return ("must not be empty");
	if (kind == PARSE_LEADING_ZERO)
		return ("must not have leading zeros");
	if (kind == PARSE_INVALID_FORMAT)
		return ("must contain decimal digits only (no signs or whitespace)");
	if (kind == PARSE_OUT_OF_RANGE)
		return ("exceeds INT_MAX");
	if (kind == PARSE_ZERO_CODERS)
		return ("must be at least 1");
	return ("must be exactly \"fifo\" or \"edf\"");
}

static int	argument_error(int argc, char **argv, const t_parse_issue *issue)
{
	const char	*value;

	if (issue->kind == PARSE_ARGUMENT_COUNT)
	{
		fprintf(stderr, "Error: expected 8 arguments, got %d.\n", argc - 1);
		fprintf(stderr, "Usage: ./codexion number_of_coders time_to_burnout "
			"time_to_compile time_to_debug time_to_refactor "
			"number_of_compiles_required dongle_cooldown scheduler\n");
	}
	else if (issue->kind == PARSE_INVALID_STATE)
		fprintf(stderr, "Error: invalid argument data.\n");
	else
	{
		value = argv[issue->arg_index];
		if (!value)
			value = "(null)";
		fprintf(stderr, "Error: %s %s; got \"%s\".\n",
			argument_name(issue->arg_index), error_reason(issue->kind), value);
	}
	return (1);
}

int	main(int argc, char **argv)
{
	t_config		config;
	t_parse_issue	issue;

	if (!parse_config_with_issue(argc, argv, &config, &issue))
		return (argument_error(argc, argv, &issue));
	if (config.number_of_compiles_required == 0)
		return (0);
	if (!run_coders(&config))
	{
		fprintf(stderr, "Error: could not run coder threads.\n");
		return (1);
	}
	return (0);
}
