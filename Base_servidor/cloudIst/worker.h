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
 * Reads the reservation header (ID and item count), then reads each
 * reservation item from the request FIFO, submits the reservation to the
 * DataCenter, and sends a 1-byte status code back on the response FIFO.
 *
 * @param dc Pointer to the DataCenter.
 * @param req_fd File descriptor of the client's request FIFO.
 * @param resp_fd File descriptor of the client's response FIFO.
 * @param client_pid Process id of the client that requested this reservation.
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
 * Locks the DataCenter, counts all allocated VMs across all servers, sends
 * the header (status 0 + num_vms), and then serializes and sends each VM's
 * metadata to the client's response FIFO.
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