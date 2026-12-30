#include "codexion.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int	checks;

static void	check(char **argv, int argc, int expected)
{
	t_config	config;
	t_config	before;
	t_parse_issue	issue;
	int			result;

	memset(&config, 0x5a, sizeof(config));
	memcpy(&before, &config, sizeof(before));
	result = parse_config(argc, argv, &config);
	assert(result == expected);
	if (!expected)
		assert(memcmp(&config, &before, sizeof(config)) == 0);
	else
	{
		assert(config.number_of_coders == strtoll(argv[1], NULL, 10));
		assert(config.time_to_burnout == strtoll(argv[2], NULL, 10));
		assert(config.time_to_compile == strtoll(argv[3], NULL, 10));
		assert(config.time_to_debug == strtoll(argv[4], NULL, 10));
		assert(config.time_to_refactor == strtoll(argv[5], NULL, 10));
		assert(config.number_of_compiles_required == strtoll(argv[6], NULL, 10));
		assert(config.dongle_cooldown == strtoll(argv[7], NULL, 10));
	}
	issue = (t_parse_issue){PARSE_INVALID_STATE, -1};
	assert(parse_config_with_issue(argc, argv, &config, &issue) == expected);
	if (expected)
		assert(issue.kind == PARSE_OK && issue.arg_index == 0);
	else
	{
		assert(issue.kind != PARSE_OK && issue.arg_index >= 0);
		assert(memcmp(&config, &before, sizeof(config)) == 0);
	}
	checks++;
}

int	main(void)
{
	char	*argv[] = {"codexion", "2", "500", "1", "1", "1", "2", "0",
		"fifo", NULL};
	char	*bad[] = {"", "-1", "-0", "+1", "+0", "01", "00", " 1", "1 ",
		"\t1", "1\n", "1.0", "1e3", "0x10", "1_0", "1a", "2147483648",
		"9223372036854775807", "18446744073709551615", "999999999999999999999",
		"１", NULL};
	char	*good[] = {"0", "1", "2147483646", "2147483647"};
	char	*schedulers[] = {"", "FIFO", "EDF", "Fifo", "edf ", " fifo", "rr", NULL};
	char	*saved;
	t_config	config;
	int		policy;
	int		position;
	int		i;

	assert(INT_MAX == 2147483647);
	for (policy = 0; policy < 2; policy++)
	{
		argv[8] = policy ? "edf" : "fifo";
		for (position = 1; position <= 7; position++)
		{
			saved = argv[position];
			for (i = 0; i < (int)(sizeof(bad) / sizeof(*bad)); i++)
			{
				argv[position] = bad[i];
				check(argv, 9, 0);
			}
			for (i = 0; i < 4; i++)
			{
				argv[position] = good[i];
				check(argv, 9, position != 1 || i != 0);
				if (position != 1 || i != 0)
				{
					assert(parse_config(9, argv, &config));
					assert(config.scheduler == (policy ? SCHEDULER_EDF : SCHEDULER_FIFO));
				}
			}
			argv[position] = saved;
		}
	}
	for (i = 0; i < (int)(sizeof(schedulers) / sizeof(*schedulers)); i++)
	{
		argv[8] = schedulers[i];
		check(argv, 9, 0);
	}
	argv[8] = "fifo";
	for (i = 0; i <= 12; i++)
		if (i != 9)
			check(argv, i, 0);
	check(NULL, 9, 0);
	assert(!parse_config(9, argv, NULL));
	checks++;
	argv[6] = "0";
	argv[2] = "2147483648";
	check(argv, 9, 0);
	for (i = 1; i <= 7; i++)
		argv[i] = "2147483647";
	check(argv, 9, 1);
	printf("{\"checks\":%d}\n", checks);
	return (0);
}
