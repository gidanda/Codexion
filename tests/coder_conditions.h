#ifndef TEST_CODER_CONDITIONS_H
# define TEST_CODER_CONDITIONS_H

# include "codexion.h"
# include <assert.h>

static inline void init_test_coder_conditions(t_sim *sim)
{
    int i;

    for (i = 0; i < sim->config.number_of_coders; i++)
    {
        assert(pthread_cond_init(&sim->coders[i].resource_condition, NULL) == 0);
        sim->coder_conditions_initialized++;
    }
}

#endif
