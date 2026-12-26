#include "codexion.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void	assert_heap(const t_heap *heap, int size,
		t_request *first, t_request *second)
{
	assert(heap->size == size);
	assert(heap->items[0] == first);
	assert(heap->items[1] == second);
	assert(heap_peek(heap) == first);
}

static void	check_pair(t_request *first, t_request *second,
		t_scheduler scheduler)
{
	t_heap	heap;
	int		reverse;

	reverse = 0;
	while (reverse < 2)
	{
		heap_init(&heap);
		if (reverse)
		{
			assert(heap_push(&heap, second, scheduler));
			assert(heap_push(&heap, first, scheduler));
		}
		else
		{
			assert(heap_push(&heap, first, scheduler));
			assert(heap_push(&heap, second, scheduler));
		}
		assert_heap(&heap, 2, first, second);
		assert(heap_remove(&heap, first));
		assert_heap(&heap, 1, second, NULL);
		assert(heap_remove(&heap, second));
		assert_heap(&heap, 0, NULL, NULL);
		reverse++;
	}
}

static void	test_ordering(void)
{
	t_request	a;
	t_request	b;

	a = (t_request){2, 0, LLONG_MAX};
	b = (t_request){1, ULLONG_MAX, 0};
	check_pair(&a, &b, SCHEDULER_FIFO);
	check_pair(&b, &a, SCHEDULER_EDF);
	a = (t_request){2, 0, 100};
	b = (t_request){1, 1, 100};
	check_pair(&a, &b, SCHEDULER_EDF);
	b.arrival_order = 0;
	check_pair(&b, &a, SCHEDULER_EDF);
	check_pair(&b, &a, SCHEDULER_FIFO);
	a = (t_request){2, ULLONG_MAX, LLONG_MIN};
	b = (t_request){1, 0, LLONG_MAX};
	check_pair(&a, &b, SCHEDULER_EDF);
}

static void	test_failures(t_scheduler scheduler)
{
	t_heap		heap;
	t_request	a = {1, 0, 10};
	t_request	b = {2, 1, 20};
	t_request	c = {3, 2, 30};
	t_request	duplicate = {1, 5, 50};

	heap_init(&heap);
	assert_heap(&heap, 0, NULL, NULL);
	assert(!heap_remove(&heap, &a));
	assert(!heap_push(&heap, NULL, scheduler));
	assert(!heap_push(&heap, &a, (t_scheduler)99));
	assert_heap(&heap, 0, NULL, NULL);
	assert(heap_push(&heap, &a, scheduler));
	assert(!heap_push(&heap, &a, scheduler));
	assert(!heap_push(&heap, &duplicate, scheduler));
	assert(!heap_remove(&heap, &duplicate));
	assert(!heap_remove(&heap, NULL));
	assert_heap(&heap, 1, &a, NULL);
	assert(heap_push(&heap, &b, scheduler));
	assert(!heap_push(&heap, &c, scheduler));
	assert(!heap_remove(&heap, &c));
	assert_heap(&heap, 2, &a, &b);
	assert(heap_remove(&heap, &b));
	assert_heap(&heap, 1, &a, NULL);
	assert(heap_push(&heap, &c, scheduler));
	assert(heap_remove(&heap, &a));
	assert_heap(&heap, 1, &c, NULL);
	assert(heap_remove(&heap, &c));
	assert(!heap_remove(&heap, &c));
	assert_heap(&heap, 0, NULL, NULL);
	assert(!heap_push(NULL, &a, scheduler));
	assert(!heap_remove(NULL, &a));
	assert(!heap_peek(NULL));
}

static void	test_shared_request(void)
{
	t_heap		left;
	t_heap		right;
	t_request	a = {1, 1, 100};
	t_request	b = {2, 0, 200};

	heap_init(&left);
	heap_init(&right);
	assert(heap_push(&left, &a, SCHEDULER_FIFO));
	assert(heap_push(&right, &a, SCHEDULER_FIFO));
	assert(heap_push(&right, &b, SCHEDULER_FIFO));
	assert(heap_peek(&left) == &a && heap_peek(&right) == &b);
	assert(heap_remove(&left, &a));
	assert(heap_peek(&right) == &b);
	assert(heap_remove(&right, &a));
	assert(a.coder_id == 1 && a.arrival_order == 1 && a.deadline == 100);
	assert_heap(&left, 0, NULL, NULL);
	assert_heap(&right, 1, &b, NULL);
}

int	main(void)
{
	test_ordering();
	test_failures(SCHEDULER_FIFO);
	test_failures(SCHEDULER_EDF);
	test_shared_request();
	puts("Heap ordering, limits, cancellation and shared ownership passed.");
	return (0);
}
