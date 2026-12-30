/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   codexion.h                                         :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: hgoda <hgoda@student.42.fr>                #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026/12/30 09:22:26 by hgoda             #+#    #+#             */
/*   Updated: 2026/12/30 09:22:26 by hgoda            ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#ifndef CODEXION_H
# define CODEXION_H

# include <pthread.h>
# include <time.h>

typedef enum e_scheduler
{
	SCHEDULER_FIFO,
	SCHEDULER_EDF
}	t_scheduler;

typedef struct s_config
{
	int			number_of_coders;
	long long	time_to_burnout;
	long long	time_to_compile;
	long long	time_to_debug;
	long long	time_to_refactor;
	int			number_of_compiles_required;
	long long	dongle_cooldown;
	t_scheduler	scheduler;
}	t_config;

typedef enum e_parse_error
{
	PARSE_OK,
	PARSE_ARGUMENT_COUNT,
	PARSE_INVALID_STATE,
	PARSE_EMPTY,
	PARSE_LEADING_ZERO,
	PARSE_INVALID_FORMAT,
	PARSE_OUT_OF_RANGE,
	PARSE_ZERO_CODERS,
	PARSE_INVALID_SCHEDULER
}	t_parse_error;

typedef struct s_parse_issue
{
	t_parse_error	kind;
	int				arg_index;
}	t_parse_issue;

typedef struct s_sim	t_sim;

typedef struct s_request
{
	int					coder_id;
	unsigned long long	arrival_order;
	long long			deadline;
}	t_request;

typedef struct s_heap
{
	t_request	*items[2];
	int			size;
}	t_heap;

typedef enum e_coder_state
{
	CODER_WAITING,
	CODER_COMPILING,
	CODER_DEBUGGING,
	CODER_REFACTORING,
	CODER_FINISHED
}	t_coder_state;

typedef struct s_dongle
{
	int				id;
	int				holder_id;
	struct timespec	available_at;
	t_heap			requests;
	pthread_mutex_t	mutex;
}	t_dongle;

typedef struct s_coder
{
	int				id;
	pthread_t		thread;
	t_sim			*sim;
	t_dongle		*left;
	t_dongle		*right;
	t_coder_state	state;
	int				compile_count;
	long long		last_compile_start;
	t_request		request;
	int				initial_request_done;
	pthread_cond_t	resource_condition;
}	t_coder;

struct s_sim
{
	t_config			config;
	t_coder				*coders;
	t_dongle			*dongles;
	int					dongles_initialized;
	int					coder_conditions_initialized;
	int					started;
	int					stopped;
	int					failed;
	int					completed_coders;
	long long			start_time;
	unsigned long long	next_arrival_order;
	int					initial_requests_registered;
	pthread_t			monitor_thread;
	pthread_mutex_t		mutex;
	pthread_cond_t		condition;
	pthread_cond_t		initial_condition;
	pthread_mutex_t		log_mutex;
};

t_parse_error	parse_number(const char *str, long long max, long long *value);
t_coder			*init_coders(t_sim *sim);
t_coder			*earliest_coder(t_sim *sim);
void			wait_for_resource_locked(t_coder *coder,
					const struct timespec *available_at);
void			cancel_request_locked(t_coder *coder);
int				parse_config(int argc, char **argv, t_config *config);
int				parse_config_with_issue(int argc, char **argv, t_config *config,
					t_parse_issue *issue);
int				run_coders(const t_config *config);
t_sim			*init_sim(const t_config *config);
void			destroy_sim(t_sim *sim);
int				wait_for_start(t_sim *sim);
int				release_start(t_sim *sim, int abort_start);
int				init_dongles(t_sim *sim);
void			destroy_dongles(t_sim *sim);
int				lock_dongles(t_coder *coder);
int				unlock_dongles(t_coder *coder);
int				take_dongles(t_coder *coder);
int				release_dongles(t_coder *coder);
int				wait_condition_locked(t_sim *sim, pthread_cond_t *condition,
					const struct timespec *deadline);
int				timespec_before(const struct timespec *a,
					const struct timespec *b);
void			stop_sim_locked(t_sim *sim, int failed);
int				get_action_timing(long long duration_ms, long long *now_ms,
					struct timespec *deadline);
int				wait_until_locked(t_sim *sim, const struct timespec *deadline);
int				perform_action(t_coder *coder, t_coder_state state,
					long long duration_ms);
void			run_actions(t_coder *coder);
long long		coder_deadline(t_coder *coder);
int				can_compile_locked(t_coder *coder, long long now);
void			finish_sim_locked(t_sim *sim);
void			wait_for_stop_locked(t_sim *sim);
void			*monitor_routine(void *arg);
void			heap_init(t_heap *heap);
int				heap_push(t_heap *heap, t_request *request,
					t_scheduler scheduler);
t_request		*heap_peek(const t_heap *heap);
int				heap_remove(t_heap *heap, const t_request *request);
int				register_request(t_coder *coder);
int				register_coder_request(t_coder *coder);
int				request_has_priority(const t_coder *coder);
int				remove_request_locked(t_coder *coder);

#endif
