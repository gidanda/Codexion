#include <stdio.h>
#include <pthread.h>

int c = 0;

void *routine(void *p)
{
    for (int i = 0; i < 10000; i++)
        c++;
    return (NULL);
}

int main(void)
{
    pthread_t p1, p2;
    pthread_create(&p1, NULL, &routine, NULL);
    pthread_create(&p2, NULL, &routine, NULL);
    pthread_join(p1, NULL);
    pthread_join(p2, NULL);
    printf("cnt -> %d\n", c);
}