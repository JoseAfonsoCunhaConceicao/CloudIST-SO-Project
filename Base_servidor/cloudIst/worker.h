#ifndef WORKER_H
#define WORKER_H

#include "datacenter.h"
#include "session_buffer.h"

typedef struct {
    DataCenter* dc;
    SessionBuffer* buffer;
} WorkerArgs;

/**
 * Handles a DEFINE request (OP_CODE = 3) from a connected client.
 *
 * Reads the serialized VMType payload from the request FIFO, registers the
 * new VM type in the DataCenter, and writes a 1-byte status code back to
 * the client's response FIFO.
 *
 * @param dc Pointer to the DataCenter.
 * @param req_fd File descriptor of the client's request FIFO.
 * @param resp_fd File descriptor of the client's response FIFO.
 * @return 0 on communication success, 1 on read/write error.
 */
int handle_define(DataCenter* dc, int req_fd, int resp_fd);

/**
 * Handles a RESERVE request (OP_CODE = 4) from a connected client.
 *
 * Reads the reservation header (ID, items_count, timeout) and item list from
 * the request FIFO. Enforces the 1-reservation-per-session limit via has_reserved,
 * tags the reservation with client_id and client_pid, and replies with a 1-byte status.
 *
 * @param dc Pointer to the DataCenter.
 * @param req_fd File descriptor of the client's request FIFO.
 * @param resp_fd File descriptor of the client's response FIFO.
 * @param client_id Logical session ID of the client (reported in LIST).
 * @param client_pid OS process ID of the client (target for SIGUSR1 on timeout).
 * @param has_reserved Pointer to session flag tracking if a reservation succeeded.
 * @return 0 on communication success, 1 on read/write error or invalid item count.
 */
int handle_reserve(DataCenter* dc, int req_fd, int resp_fd, unsigned int client_id, pid_t client_pid, int *has_reserved);

/**
 * Handles an EXE/RUN request (OP_CODE = 5) from a connected client.
 *
 * Reads the reservation ID from the request FIFO, launches the reservation's
 * VMs in the DataCenter, and sends a 1-byte status code on the response FIFO.
 *
 * @param dc Pointer to the DataCenter.
 * @param req_fd File descriptor of the client's request FIFO.
 * @param resp_fd File descriptor of the client's response FIFO.
 * @return 0 on communication success, 1 on read/write error.
 */
int handle_exe(DataCenter* dc, int req_fd, int resp_fd);

/**
 * Handles a LIST request (OP_CODE = 6) from a connected client.
 *
 * Takes an in-memory snapshot of all allocated VMs while holding dc->lock,
 * then releases dc->lock BEFORE calling write_all() so a slow pipe reader
 * never blocks other threads or the VM waiter.
 *
 * @param dc Pointer to the DataCenter.
 * @param resp_fd File descriptor of the client's response FIFO.
 * @return 0 on communication success, 1 on write error.
 */
int handle_list(DataCenter* dc, int resp_fd);

/**
 * Worker thread entry point that serves client sessions concurrently.
 *
 * Continuously pops SessionRequests from the shared producer-consumer buffer,
 * opens the client's response and request FIFOs, sends the DataCenter specs,
 * and processes commands until DISCONNECT or EOF.
 *
 * @param arg Pointer to WorkerArgs containing DataCenter and SessionBuffer.
 * @return NULL on thread exit.
 */
void* worker_thread(void* arg);



#endif