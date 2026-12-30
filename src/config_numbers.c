/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   config_numbers.c                                   :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include "codexion.h"

static t_parse_error	number_prefix(const char *str, long long max,
		long long *value)
{
	if (!str || !value || max < 0)
		return (PARSE_INVALID_STATE);
	if (!*str)
		return (PARSE_EMPTY);
	if (str[0] == '0' && str[1] != '\0')
		return (PARSE_LEADING_ZERO);
	return (PARSE_OK);
}

/* 不正入力を検知 */
/* ゼロ検知 */
/* 文字列を数値に変換 */
/* 上限値を超えないか検知 */
/* 保存先に結果を保存 */
t_parse_error	parse_number(const char *str, long long max,
		long long *value)
{
	long long		result;
	int				digit;
	t_parse_error	error;

	error = number_prefix(str, max, value);
	if (error != PARSE_OK)
		return (error);
	result = 0;
	while (*str)
	{
		if (*str < '0' || *str > '9')
			return (PARSE_INVALID_FORMAT);
		digit = *str - '0';
		if (result > max / 10
			|| (result == max / 10 && digit > max % 10))
			return (PARSE_OUT_OF_RANGE);
		result = result * 10 + digit;
		str++;
	}
	*value = result;
	return (PARSE_OK);
}
