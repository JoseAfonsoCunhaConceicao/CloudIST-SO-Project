#ifndef SESSION_BUFFER_H
#define SESSION_BUFFER_H

#include <stddef.h>
#include <pthread.h>
#include <sys/types.h>

#include "../common/constants.h"

typedef struct {
    char req_pipe[MAX_STRING_SIZE];
    char resp_pipe[MAX_STRING_SIZE];
    unsigned int client_id;
    pid_t client_pid;
} SessionRequest;

typedef struct {
    SessionRequest* session_requests;
    size_t head, tail, count, capacity;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} SessionBuffer;

/**
 * Initializes a circular producer-consumer SessionBuffer.
 *
 * Allocates the internal SessionRequest array for the given capacity and
 * initializes the mutex and condition variables (not_empty, not_full).
 *
 * @param buffer Pointer to the SessionBuffer to initialize.
 * @param capacity Maximum number of pending session requests.
 * @return 0 on success, 1 on allocation or synchronization init failure.
 */
int buffer_init(SessionBuffer* buffer, size_t capacity);

/**
 * Releases all resources held by a SessionBuffer.
 *
 * Frees the internal SessionRequest array and destroys the mutex and
 * condition variables (not_empty, not_full).
 *
 * @param buffer Pointer to the SessionBuffer to destroy.
 * @return 0 on success, 1 on synchronization destroy error.
 */
int buffer_destroy(SessionBuffer* buffer);

/**
 * Pushes a new SessionRequest into the circular buffer (producer).
 *
 * Blocks on the not_full condition variable if the buffer is at capacity,
 * inserts the request at tail, signals not_empty, and releases the mutex.
 *
 * @param buffer Pointer to the SessionBuffer.
 * @param req SessionRequest to enqueue.
 * @return 0 on success, 1 on synchronization error.
 */
int buffer_push(SessionBuffer* buffer, SessionRequest req);

/**
 * Pops the next SessionRequest from the circular buffer (consumer).
 *
 * Blocks on the not_empty condition variable if the buffer is empty,
 * removes the request at head, signals not_full, and releases the mutex.
 *
 * @param buffer Pointer to the SessionBuffer.
 * @param req Output pointer where the dequeued SessionRequest is stored.
 * @return 0 on success, 1 on synchronization error.
 */
int buffer_pop(SessionBuffer* buffer, SessionRequest* req);

#endif