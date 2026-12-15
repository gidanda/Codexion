#ifndef CODEXION_H
# define CODEXION_H

# include <pthread.h>

typedef enum e_scheduler
{
	SCHEDULER_FIFO,
	SCHEDULER_EDF
}	t_scheduler;

typedef struct s_config
{
	int				number_of_coders;
	long long		time_to_burnout;
	long long		time_to_compile;
	long long		time_to_debug;
	long long		time_to_refactor;
	int				number_of_compiles_required;
	long long		dongle_cooldown;
	t_scheduler		scheduler;
}	t_config;

typedef struct s_sim	t_sim;

typedef struct s_dongle
{
	int				id;
	int				holder_id;
	long long		available_at;
	pthread_mutex_t	mutex;
}	t_dongle;

typedef struct s_coder
{
	int			id;
	pthread_t	thread;
	t_sim		*sim;
	t_dongle	*left;
	t_dongle	*right;
}	t_coder;

struct s_sim
{
	t_config		config;
	t_coder			*coders;
	t_dongle		*dongles;
	int				dongles_initialized;
	int				started;
	int				stopped;
	long long		start_time;
	pthread_mutex_t	mutex;
	pthread_cond_t	condition;
};

int	parse_config(int argc, char **argv, t_config *config);
int	run_coders(const t_config *config);
t_sim	*init_sim(const t_config *config);
void	destroy_sim(t_sim *sim);
int		wait_for_start(t_sim *sim);
int		release_start(t_sim *sim, int abort_start);
int		init_dongles(t_sim *sim);
void	destroy_dongles(t_sim *sim);

#endif
