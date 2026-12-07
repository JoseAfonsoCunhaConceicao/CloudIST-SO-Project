#include "session_buffer.h"

#include <stdlib.h>
#include <stdio.h>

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
int buffer_init(SessionBuffer* buffer, size_t capacity) {
    buffer->head = 0;
    buffer->tail = 0;
    buffer->count = 0;
    buffer->capacity = capacity;

    // Allocate circular buffer storage once during initialization
    if ((buffer->session_requests = malloc(capacity * sizeof(SessionRequest))) == NULL) {
        return 1;
    }
    
    // Initialize mutex and condition variables for producer-consumer sync
    if (pthread_mutex_init(&buffer->lock, NULL) != 0) {
        perror("pthread_mutex_init");
        return 1;
    }

    if (pthread_cond_init(&buffer->not_empty, NULL) != 0 || pthread_cond_init(&buffer->not_full, NULL) != 0) {
        perror("pthread_cond_init");
        return 1;
    }
    
    return 0;

}

/**
 * Releases all resources held by a SessionBuffer.
 *
 * Frees the internal SessionRequest array and destroys the mutex and
 * condition variables (not_empty, not_full).
 *
 * @param buffer Pointer to the SessionBuffer to destroy.
 */
void buffer_destroy(SessionBuffer* buffer) {

    // Free allocated circular buffer storage
    free(buffer->session_requests);

    // Destroy synchronization primitives
    if (pthread_mutex_destroy(&buffer->lock) != 0) {
        pthread_cond_destroy(&buffer->not_empty);
        pthread_cond_destroy(&buffer->not_full);
        perror("pthread_mutex_destroy");
        return;
    }
    if (pthread_cond_destroy(&buffer->not_empty) != 0 || pthread_cond_destroy(&buffer->not_full) != 0) {
        perror("pthread_cond_destroy");
        return;
    }

    return;
}

/**
 * Pushes a new SessionRequest into the circular buffer (producer).
 *
 * Blocks on the not_full condition variable if the buffer is at capacity,
 * inserts the request at tail, signals not_empty, and releases the mutex.
 *
 * @param buffer Pointer to the SessionBuffer.
 * @param req SessionRequest to enqueue.
 * @return 0 on success.
 */
int buffer_push(SessionBuffer* buffer, SessionRequest req) {

    pthread_mutex_lock(&buffer->lock);

    // Wait until there is space in the buffer (releases lock while sleeping)
    while(buffer->count == buffer->capacity) {
        pthread_cond_wait(&buffer->not_full, &buffer->lock);
    }

    // Enqueue request and advance circular tail index
    buffer->session_requests[buffer->tail] = req;
    buffer->tail = (buffer->tail + 1) % buffer->capacity;
    buffer->count++;

    // Wake up one waiting worker thread
    pthread_cond_signal(&buffer->not_empty);

    pthread_mutex_unlock(&buffer->lock);

    return 0;
}

/**
 * Pops the next SessionRequest from the circular buffer (consumer).
 *
 * Blocks on the not_empty condition variable if the buffer is empty,
 * removes the request at head, signals not_full, and releases the mutex.
 *
 * @param buffer Pointer to the SessionBuffer.
 * @return The dequeued SessionRequest.
 */
SessionRequest buffer_pop(SessionBuffer* buffer) {

    pthread_mutex_lock(&buffer->lock);

    // Wait until there is at least one pending request
    while (buffer->count == 0) {
        pthread_cond_wait(&buffer->not_empty, &buffer->lock);
    }

    // Dequeue request, advance circular head index, and decrement count
    SessionRequest poped_req = buffer->session_requests[buffer->head];
    buffer->head = (buffer->head + 1) % buffer->capacity;
    buffer->count--;

    // Wake up the producer thread if it was waiting on a full buffer
    pthread_cond_signal(&buffer->not_full);

    pthread_mutex_unlock(&buffer->lock);

    return poped_req;
}