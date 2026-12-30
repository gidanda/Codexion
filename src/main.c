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

static int	argument_error(void)
{
	fprintf(stderr, "Error: invalid arguments.\n");
	fprintf(stderr, "Usage: ./codexion number_of_coders time_to_burnout "
		"time_to_compile time_to_debug time_to_refactor "
		"number_of_compiles_required dongle_cooldown scheduler\n");
	fprintf(stderr, "Numbers: 0 to %d, coders must be at least 1.\n", INT_MAX);
	fprintf(stderr, "Use digits only, with no leading zeros or signs.\n");
	fprintf(stderr, "Scheduler: fifo or edf.\n");
	return (1);
}

int	main(int argc, char **argv)
{
	t_config	config;

	if (!parse_config(argc, argv, &config))
		return (argument_error());
	if (config.number_of_compiles_required == 0)
		return (0);
	if (!run_coders(&config))
	{
		fprintf(stderr, "Error: could not run coder threads.\n");
		return (1);
	}
	return (0);
}
