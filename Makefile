NAME = codexion

CC = cc
CFLAGS = -Wall -Wextra -Werror -pthread
CPPFLAGS = -Iincludes

SRCS = src/main.c src/config.c src/coders.c src/simulation.c src/dongles.c \
	src/actions.c src/perform_action.c src/action_time.c src/dongle_access.c \
	src/monitor.c src/heap.c src/requests.c src/initial_requests.c \
	src/config_numbers.c src/coder_init.c src/sim_init.c \
	src/dongle_wait.c src/dongle_release.c src/monitor_state.c
OBJS = $(SRCS:.c=.o)
DEPS = $(OBJS:.o=.d)

all: $(NAME)

$(NAME): $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $(NAME)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	$(RM) $(OBJS) $(DEPS)

fclean: clean
	$(RM) $(NAME)

re: fclean
	$(MAKE) all

-include $(DEPS)

.PHONY: all clean fclean re
