#include "codexion.h"
#include <limits.h>
#include <string.h>

static int	parse_number(const char *str, long long max, long long *value)
{
	long long	result;
	int			digit;

	//不正入力を検知
	if (!str || !value || max < 0 || !*str)
		return (0);
	//ゼロ検知
	if (str[0] == '0' && str[1] != '\0')
		return (0);
	result = 0;
	//文字列を数値に変換
	while (*str)
	{
		if (*str < '0' || *str > '9')
			return (0);
		digit = *str - '0';
		//上限値を超えないか検知
		if (result > max / 10
			|| (result == max / 10 && digit > max % 10))
			return (0);
		result = result * 10 + digit;
		str++;
	}
	//保存先に結果を保存
	*value = result;
	return (1);
}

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

static int	parse_numeric_args(char **argv, long long *values)
{
	//数値引数処理をまとめて実行
	int	i;

	i = 0;
	while (i < 7)
	{
		if (!parse_number(argv[i + 1], INT_MAX, &values[i]))
			return (0);
		i++;
	}
	return (1);
}

int	parse_config(int argc, char **argv, t_config *config)
{
	t_config	temporary;
	long long	values[7];

	//不正入力検知
	if (argc != 9 || !argv || !config)
		return (0);
	//数値引数処理をし、コーダー人数の下限をチェック
	if (!parse_numeric_args(argv, values))
		return (0);
	if (values[0] == 0)
		return (0);
	//スケジューラーチェック
	if (!parse_scheduler(argv[8], &temporary.scheduler))
		return (0);
	//保存先に保存
	temporary.number_of_coders = (int)values[0];
	temporary.time_to_burnout = values[1];
	temporary.time_to_compile = values[2];
	temporary.time_to_debug = values[3];
	temporary.time_to_refactor = values[4];
	temporary.number_of_compiles_required = (int)values[5];
	temporary.dongle_cooldown = values[6];
	*config = temporary;
	return (1);
}
