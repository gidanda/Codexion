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

static void	print_config(const t_config *config)
{
	const char	*scheduler;

	scheduler = "fifo";
	if (config->scheduler == SCHEDULER_EDF)
		scheduler = "edf";
	printf("number_of_coders: %d\n", config->number_of_coders);
	printf("time_to_burnout: %lld\n", config->time_to_burnout);
	printf("time_to_compile: %lld\n", config->time_to_compile);
	printf("time_to_debug: %lld\n", config->time_to_debug);
	printf("time_to_refactor: %lld\n", config->time_to_refactor);
	printf("number_of_compiles_required: %d\n",
		config->number_of_compiles_required);
	printf("dongle_cooldown: %lld\n", config->dongle_cooldown);
	printf("scheduler: %s\n", scheduler);
}

int	main(int argc, char **argv)
{
	t_config	config;

	if (!parse_config(argc, argv, &config))
		return (argument_error());
	if (config.number_of_compiles_required == 0)
		return (0);
	print_config(&config);
	if (!run_coders(&config))
	{
		fprintf(stderr, "Error: could not run coder threads.\n");
		return (1);
	}
	return (0);
}
