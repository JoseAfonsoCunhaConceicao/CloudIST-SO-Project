#ifndef SESSION_BUFFER_H
#define SESSION_BUFFER_H

#include <stddef.h>
#include <pthread.h>

#include "../common/constants.h"

typedef struct {
    char req_pipe[MAX_STRING_SIZE];
    char resp_pipe[MAX_STRING_SIZE];
    unsigned int client_id;
} SessionRequest;

typedef struct {
    SessionRequest* session_requests;
    size_t head, tail, count, capacity;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} SessionBuffer;

int buffer_init(SessionBuffer* buffer, size_t capacity);

int buffer_destroy(SessionBuffer* buffer);

int buffer_push(SessionBuffer* buffer, SessionRequest req);

int buffer_pop(SessionBuffer* buffer, SessionRequest* req);

#endif