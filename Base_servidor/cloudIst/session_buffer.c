#include "session_buffer.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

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

    int err;

    // Allocate circular buffer storage once during initialization
    if ((buffer->session_requests = malloc(capacity * sizeof(SessionRequest))) == NULL) {
        perror("maloc");
        return 1;
    }
    
    // Initialize mutex and condition variables for producer-consumer sync
    if ((err = pthread_mutex_init(&buffer->lock, NULL)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

    if ((err = pthread_cond_init(&buffer->not_empty, NULL)) != 0 || (err = pthread_cond_init(&buffer->not_full, NULL)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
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
int buffer_destroy(SessionBuffer* buffer) {

    int err;

    // Free allocated circular buffer storage
    free(buffer->session_requests);

    // Destroy synchronization primitives
    if ((err = pthread_mutex_destroy(&buffer->lock)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        pthread_cond_destroy(&buffer->not_empty);
        pthread_cond_destroy(&buffer->not_full);
        return 1;
    }
    if ((err = pthread_cond_destroy(&buffer->not_empty)) != 0 || (err = pthread_cond_destroy(&buffer->not_full)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

    return 0;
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

    int err;

    if ((err = pthread_mutex_lock(&buffer->lock)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

    // Wait until there is space in the buffer (releases lock while sleeping)
    while(buffer->count == buffer->capacity) {
        if ((err = pthread_cond_wait(&buffer->not_full, &buffer->lock)) != 0) {
            fprintf(stderr, "%s\n", strerror(err));
            pthread_mutex_unlock(&buffer->lock);
            return 1;
        }
    }

    // Enqueue request and advance circular tail index
    buffer->session_requests[buffer->tail] = req;
    buffer->tail = (buffer->tail + 1) % buffer->capacity;
    buffer->count++;

    // Wake up one waiting worker thread
    if ((err = pthread_cond_signal(&buffer->not_empty)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        pthread_mutex_unlock(&buffer->lock);
        return 1;
    }

    if ((err = pthread_mutex_unlock(&buffer->lock)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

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
int buffer_pop(SessionBuffer* buffer, SessionRequest* req) {

    int err;

    if ((err = pthread_mutex_lock(&buffer->lock)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

    // Wait until there is at least one pending request
    while (buffer->count == 0) {
        if ((err = pthread_cond_wait(&buffer->not_empty, &buffer->lock)) != 0) {
            fprintf(stderr, "%s\n", strerror(err));
            pthread_mutex_unlock(&buffer->lock);
            return 1;
        }
    }

    // Dequeue request, advance circular head index, and decrement count
    *req = buffer->session_requests[buffer->head];
    buffer->head = (buffer->head + 1) % buffer->capacity;
    buffer->count--;

    // Wake up the producer thread if it was waiting on a full buffer
    if ((err = pthread_cond_signal(&buffer->not_full)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        pthread_mutex_unlock(&buffer->lock);
        return 1;
    }

    if ((err = pthread_mutex_unlock(&buffer->lock)) != 0) {
        fprintf(stderr, "%s\n", strerror(err));
        return 1;
    }

    return 0;
}