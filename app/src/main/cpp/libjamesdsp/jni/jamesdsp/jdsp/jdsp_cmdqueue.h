#ifndef JDSP_CMDQUEUE_H
#define JDSP_CMDQUEUE_H

#include <stdint.h>

/*
 * Lock-free single-producer / single-consumer ring buffer.
 *
 * The producer is the configuration thread (JNI). It pushes new parameter
 * values. The consumer is the audio thread. It drains the queue at the start
 * of each block.
 *
 * Capacity must be a power of two. The buffer is stored inline, so pushing or
 * popping a command never allocates or frees memory.
 *
 * Only one producer may push at a time. Configuration entry points already
 * serialize themselves with jdsp_lock, which is never taken by the audio
 * thread.
 */
#define JDSP_CMDQUEUE_CAPACITY 64

typedef enum
{
	JDSP_CMD_NONE = 0,
	JDSP_CMD_POST_GAIN,
	JDSP_CMD_LIMITER
} jdsp_cmd_type;

typedef struct
{
	uint32_t type;
	float a;
	float b;
} JdspCommand;

typedef struct
{
	uint32_t head; /* written by the producer only */
	uint32_t tail; /* written by the consumer only */
	JdspCommand slots[JDSP_CMDQUEUE_CAPACITY];
} JdspCommandQueue;

static inline void jdsp_cmdqueue_init(JdspCommandQueue *q)
{
	__atomic_store_n(&q->head, 0, __ATOMIC_RELAXED);
	__atomic_store_n(&q->tail, 0, __ATOMIC_RELAXED);
}

static inline int jdsp_cmdqueue_push(JdspCommandQueue *q, JdspCommand cmd)
{
	uint32_t head = __atomic_load_n(&q->head, __ATOMIC_RELAXED);
	uint32_t tail = __atomic_load_n(&q->tail, __ATOMIC_ACQUIRE);

	if (head - tail >= JDSP_CMDQUEUE_CAPACITY)
		return 0;

	q->slots[head & (JDSP_CMDQUEUE_CAPACITY - 1)] = cmd;
	__atomic_store_n(&q->head, head + 1, __ATOMIC_RELEASE);
	return 1;
}

static inline int jdsp_cmdqueue_pop(JdspCommandQueue *q, JdspCommand *out)
{
	uint32_t tail = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);
	uint32_t head = __atomic_load_n(&q->head, __ATOMIC_ACQUIRE);

	if (tail == head)
		return 0;

	*out = q->slots[tail & (JDSP_CMDQUEUE_CAPACITY - 1)];
	__atomic_store_n(&q->tail, tail + 1, __ATOMIC_RELEASE);
	return 1;
}

/* Drop the oldest command. Used only when the ring is full. */
static inline void jdsp_cmdqueue_drop_oldest(JdspCommandQueue *q)
{
	uint32_t tail = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);
	__atomic_store_n(&q->tail, tail + 1, __ATOMIC_RELEASE);
}

#endif /* JDSP_CMDQUEUE_H */
