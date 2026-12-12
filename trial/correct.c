#include <stdio.h>
#include <pthread.h>

int c = 0;
pthread_mutex_t mutex;

void *routine(void *p)
{
    for (int i = 0; i < 10000; i++)
    {
        pthread_mutex_lock(&mutex);
        c++;
        pthread_mutex_unlock(&mutex);
    }
    return (NULL);
}

int main(void)
{
    pthread_t p1, p2;
    pthread_mutex_init(&mutex, NULL);

    pthread_create(&p1, NULL, &routine, NULL);
    pthread_create(&p2, NULL, &routine, NULL);

    pthread_join(p1, NULL);
    pthread_join(p2, NULL);

    pthread_mutex_destroy(&mutex);
    printf("cnt -> %d\n", c);
}