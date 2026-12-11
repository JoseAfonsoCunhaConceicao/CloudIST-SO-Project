#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <string.h>

#include "parser.h"
#include "datacenter.h"
#include "../common/constants.h"
#include "../common/filesystem.h"
#include "session_buffer.h"
#include "worker.h"


/**
 * CloudIST server entry point (Host / Producer thread).
 *
 * Validates CLI arguments, initializes the DataCenter and producer-consumer
 * SessionBuffer, spawns max_clients worker threads, and continuously reads
 * CONNECT requests from the registration FIFO (reopening on EOF when the
 * last client writer closes its descriptor).
 */
int main(int argc, char **argv){
    // Ignore SIGPIPE so abrupt client disconnects return EPIPE instead of crashing the server
    signal(SIGPIPE, SIG_IGN);
    
    
    int buffer_initialized = 0;
    SessionBuffer buffer = {0};
    int reg_fd = -1;
    
    pthread_t* workers = NULL;
    
    int result = 1;
    if (argc != 8 ) {
        fprintf(stderr, "Usage: %s <servers> <ram> <disk> <cpus> <num_cores> <max_clients> <register_fifo_path>\n", argv[0]);
        return 1;
    }
    
    size_t servers;
    size_t ram;
    size_t disk;
    double cpu;
    size_t num_cores;
    size_t max_clients;
    char * register_fifo_path;
    
    if (parse_size_t_arg(argv[1], &servers) != 0 ||
    parse_size_t_arg(argv[2], &ram) != 0 ||
    parse_size_t_arg(argv[3], &disk) != 0 ||
    parse_double_arg(argv[4], &cpu) != 0 ||
    parse_size_t_arg(argv[5], &num_cores) != 0 ||
    parse_size_t_arg(argv[6], &max_clients) != 0 ||
    num_cores == 0 || max_clients == 0 ||
    servers == 0 || ram == 0 || disk == 0 || cpu <= 0.0) {
        fprintf(stderr, "Invalid command line arguments.\n");
        return 1;
    }
    
    register_fifo_path = argv[7];
    
    unlink(register_fifo_path);
    if (mkfifo(register_fifo_path, 0666) == -1) {
        perror("mkfifo");
        return 1;
    }
    
    Resources resources = {
        .ram = ram,
        .disk = disk,
        .cpu = cpu
    };

    DataCenter dc;
    if(datacenter_init(&dc)) {
        unlink(register_fifo_path);
        return 1;
    }
    
    if (datacenter_setup(&dc, servers, &resources, num_cores) != 0) {
        fprintf(stderr, "Failed to configure Data Center.\n");
        goto cleanup;
    }

    // Initialize producer-consumer SessionBuffer for max_clients
    if (buffer_init(&buffer, max_clients) != 0) {
        goto cleanup;
    }
    buffer_initialized = 1;

    WorkerArgs worker_args = { .dc = &dc, .buffer = &buffer };

    // Allocate and spawn max_clients worker threads
    workers = malloc((size_t)max_clients * sizeof(*workers));
    if (workers == NULL) {
        result = 1;
        goto cleanup;
    }

    for (size_t client = 0; client < max_clients; client++) {
        pthread_create(&workers[client], NULL, worker_thread, &worker_args);
    }

    // Open registration FIFO to listen for incoming client connections with O_CLOEXEC so forked VM children do not inherit it
    if ((reg_fd = open(register_fifo_path, O_RDONLY | O_CLOEXEC)) == -1) {
        perror("open");
        result = 1;
        goto cleanup;
    }

    while (1) {
        char msg[1 + 2 * MAX_STRING_SIZE + sizeof(unsigned int) + sizeof(pid_t)];
        ssize_t read_bytes;
        if ((read_bytes = read_all(reg_fd, msg, sizeof(msg))) == -1) {
            perror("read_all");
            result = 1;
            goto cleanup;
        }

        // EOF — Client closed the FIFO after sending CONNECT message, must wait for next client
        if (read_bytes == 0) {
            if (close(reg_fd) == -1) {
                perror("close");
                result = 1;
                goto cleanup;
            }

            if ((reg_fd = open(register_fifo_path, O_RDONLY | O_CLOEXEC)) == -1) {
                perror("open");
                result = 1;
                goto cleanup;
            }

            continue;
        }

        if (msg[0] == CONNECT) {

            // Enqueue CONNECT request for a worker thread to handle

            SessionRequest req;

            // Extract client FIFO paths, client_id and client_pid from CONNECT request
            memcpy(req.req_pipe, msg + 1, MAX_STRING_SIZE);
            req.req_pipe[MAX_STRING_SIZE - 1] = '\0';
            memcpy(req.resp_pipe, msg + 1 + MAX_STRING_SIZE, MAX_STRING_SIZE);
            req.resp_pipe[MAX_STRING_SIZE - 1] = '\0';
            memcpy(&req.client_id, msg + 1 + 2*MAX_STRING_SIZE, sizeof(unsigned int));
            memcpy(&req.client_pid, msg + 1 + 2*MAX_STRING_SIZE + sizeof(unsigned int), sizeof(pid_t));

            buffer_push(&buffer, req);
        }

        result = 0;
    }

    cleanup:
        // Stop the waiter and release Data Center resources on every exit path.
        datacenter_destroy(&dc);

        unlink(register_fifo_path);
    
        // Release worker array and destroy SessionBuffer
        free(workers);
        if (buffer_initialized)
            if (buffer_destroy(&buffer) != 0) {
                result = 1;
            }
        
        if (reg_fd != -1) {
            if (close(reg_fd) == -1) {
                perror("close");
                result = 1;
            }
        }
    
    return result;
    }