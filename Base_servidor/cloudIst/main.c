#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>

#include "parser.h"
#include "datacenter.h"
#include "../common/constants.h"
#include "../common/filesystem.h"
#include "session_buffer.h"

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
int handle_define(DataCenter* dc, int req_fd, int resp_fd) {
    char msg[MAX_STRING_SIZE + 2 * (MAX_PATH_SIZE + sizeof(size_t)) + sizeof(double)];

    // Read serialized VMType payload (excluding OP_CODE)
    if (read(req_fd, msg, sizeof(msg)) == -1) {
        perror("read");
        return 1;
    }

    // Deserialize VMType fields into struct
    VMType vm_type;
    memset(&vm_type, 0, sizeof(vm_type));

    strncpy(vm_type.id, msg, MAX_STRING_SIZE);
    strncpy(vm_type.input_folder, msg + MAX_STRING_SIZE, MAX_PATH_SIZE);
    strncpy(vm_type.exec_path, msg + MAX_STRING_SIZE + MAX_PATH_SIZE, MAX_PATH_SIZE);
    memcpy(&vm_type.required.ram, msg + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE, sizeof(size_t));
    memcpy(&vm_type.required.disk, msg + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE + sizeof(size_t), sizeof(size_t));
    memcpy(&vm_type.required.cpu, msg + MAX_STRING_SIZE + 2 * (MAX_PATH_SIZE + sizeof(size_t)), sizeof(double));

    // Register VM type in DataCenter and send 1-byte status reply
    int res = datacenter_define_VM(dc, &vm_type);

    char result = (res == 0) ? 0 : 1;

    if (write(resp_fd, &result, sizeof(char)) == -1) {
        perror("write");
        return 1;
    }

    return 0;
}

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
 * @return 0 on communication success, 1 on read/write error or invalid item count.
 */
int handle_reserve(DataCenter* dc, int req_fd, int resp_fd) {
    char msg[MAX_STRING_SIZE + sizeof(size_t)];
    memset(msg, 0, sizeof(msg));

    // Read reservation header (reservation ID + items_count)
    if (read(req_fd, msg, sizeof(msg)) == -1) {
        perror("read");
        return 1;
    }

    Reservation res_req;
    memset(&res_req, 0, sizeof(res_req));

    strncpy(res_req.id, msg, MAX_STRING_SIZE);
    memcpy(&res_req.items_count, msg + MAX_STRING_SIZE, sizeof(size_t));

    if (res_req.items_count > MAX_RESERVATIONS_ITEMS) {
        return 1;
    }

    // Read all reservation items payload
    char items_req[res_req.items_count * (MAX_STRING_SIZE + 2 * sizeof(size_t))];
    if (read(req_fd, items_req, sizeof(items_req)) == -1) {
        perror("read");
        return 1;
    }

    // Deserialize each reservation item using a running byte offset
    size_t off_set = 0;
    for (size_t i = 0; i < res_req.items_count; i++) {
        strncpy(res_req.items[i].vm_type_id, items_req + off_set, MAX_STRING_SIZE);
        off_set += MAX_STRING_SIZE;
        memcpy(&res_req.items[i].amount, items_req + off_set, sizeof(size_t));
        off_set += sizeof(size_t);
        memcpy(&res_req.items[i].server_id, items_req + off_set, sizeof(size_t));
        off_set += sizeof(size_t);
    }

    // Submit reservation to DataCenter and send 1-byte status reply
    int res = datacenter_reserve(dc, &res_req);

    char result = (res == 0) ? 0 : 1;

    if (write(resp_fd, &result, sizeof(char)) == -1) {
        perror("write");
        return 1;
    }

    return 0;
}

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
int handle_exe(DataCenter* dc, int req_fd, int resp_fd) {
    
    char reservation_id[MAX_STRING_SIZE];
    memset(reservation_id, 0, MAX_STRING_SIZE);

    // Read 40-byte reservation ID from request FIFO
    if (read(req_fd, reservation_id, sizeof(reservation_id)) == -1) {
        perror("read");
        return 1;
    }

    reservation_id[MAX_STRING_SIZE - 1] = "\0";

    // Launch reservation VMs and send 1-byte status reply
    int res = datacenter_execute(dc, reservation_id);

    char result = (res == 0) ? 0 : 1;

    if (write(resp_fd, &result, sizeof(char)) == -1) {
        perror("write");
        return 1;
    }

    return 0;
}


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
int handle_list(DataCenter* dc, int resp_fd) {

    pthread_mutex_lock(&dc->lock);

    size_t num_servers = dc->num_servers;

    // Count total allocated VMs across all servers
    size_t num_vms = 0;
    for (size_t idx = 0; idx < num_servers; idx++) {
        num_vms += dc->servers[idx].num_hosted_vms;
    }

    char msg[1 + sizeof(size_t)];
    memset(msg, 0, sizeof(msg));

    msg[0] = 0;
    memcpy(msg + 1, &num_vms, sizeof(size_t));

    // Send response header (0 = success, total VM count)
    if (write(resp_fd, msg, sizeof(msg)) == -1) {
        perror("write");
        pthread_mutex_unlock(&dc->lock);
        return 1;
    }

    if (num_vms == 0) {
        pthread_mutex_unlock(&dc->lock);
        return 0;
    }

    char vms_info[num_vms * (MAX_VM_ID_STRING + MAX_STRING_SIZE + sizeof(int) + sizeof(size_t) + 1)];

    // Serialize all VM entries into a contiguous buffer
    size_t off_set = 0;
    for (size_t idx = 0; idx < num_servers; idx++) {
        size_t num_server_vms = dc->servers[idx].num_hosted_vms;
        for (size_t server_idx = 0; server_idx < num_server_vms; server_idx++) {
            VM* vm = dc->servers[idx].hosted_vms[server_idx];

            strncpy(vms_info + off_set, vm->id, MAX_VM_ID_STRING);
            off_set += MAX_VM_ID_STRING;
            strncpy(vms_info + off_set, vm->type->id, MAX_STRING_SIZE);
            off_set += MAX_STRING_SIZE;
            memcpy(vms_info + off_set, &vm->client_id, sizeof(int));
            off_set += sizeof(int);
            memcpy(vms_info + off_set, &dc->servers[idx].id, sizeof(size_t));
            off_set += sizeof(size_t);
            vms_info[off_set++] = vm->state;
        }
    }

    if (write(resp_fd, vms_info, sizeof(vms_info)) == -1) {
        perror("write");
        pthread_mutex_unlock(&dc->lock);
        return 1;
    }

    pthread_mutex_unlock(&dc->lock);

    return 0;
}

int main(int argc, char **argv){
    // Ignore SIGPIPE so abrupt client disconnects return EPIPE instead of crashing the server
    signal(SIGPIPE, SIG_IGN);

    DataCenter dc;
    if(datacenter_init(&dc)) {
       return 1;
    }

    int result = 1;
    if (argc != 8 ) {
        fprintf(stderr, "Usage: %s <servers> <ram> <disk> <cpus> <num_cores> <max_clients> <register_fifo_path>\n", argv[0]);
        goto cleanup;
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
            num_cores == 0 || max_clients == 0) {
        fprintf(stderr, "Invalid command line arguments.\n");
        result = 1;
        goto cleanup;
    }

    register_fifo_path = argv[7];

    unlink(register_fifo_path);
    if (mkfifo(register_fifo_path, 0666) == -1) {
        perror("mkfifo");
        result = 1;
        goto cleanup;
    }

    Resources resources = {
    .ram = ram,
    .disk = disk,
    .cpu = cpu
    };

    if (datacenter_setup(&dc, servers, &resources, num_cores) != 0) {
        fprintf(stderr, "Failed to configure Data Center.\n");
        goto cleanup;
    }

    // Open registration FIFO to listen for incoming client connections
    int reg_fd = -1;
    if ((reg_fd = open(register_fifo_path, O_RDONLY)) == -1) {
        perror("open");
        result = 1;
        goto cleanup;
    }

    while (1) {
        char msg[1 + 2 * MAX_STRING_SIZE + sizeof(unsigned int)];
        ssize_t read_bytes;
        if ((read_bytes = read(reg_fd, msg, sizeof(msg))) == -1) {
            perror("read");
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

            if ((reg_fd = open(register_fifo_path, O_RDONLY)) == -1) {
                perror("open");
                result = 1;
                goto cleanup;
            }

            continue;
        }

        if (msg[0] == CONNECT) {
            char req_pipe[MAX_STRING_SIZE], resp_pipe[MAX_STRING_SIZE];
            unsigned int client_id;

            // Extract client FIFO paths and client_id from CONNECT request
            memcpy(req_pipe, msg + 1, MAX_STRING_SIZE);
            memcpy(resp_pipe, msg + 1 + MAX_STRING_SIZE, MAX_STRING_SIZE);
            memcpy(&client_id, msg + 1 + 2 * MAX_STRING_SIZE, sizeof(unsigned int));

            // Open response pipe first (O_WRONLY) then request pipe (O_RDONLY) to avoid deadlock
            int resp_fd = -1;
            if ((resp_fd = open(resp_pipe, O_WRONLY)) == -1) {
                perror("open");
                result = 1;
                goto cleanup;
            }

            int req_fd = -1;
            if ((req_fd = open(req_pipe, O_RDONLY)) == -1) {
                close(resp_fd);
                perror("open");
                result = 1;
                goto cleanup;
            }

            // Send DataCenter specifications back to the client
            char resp[1 + 3 * sizeof(size_t) + sizeof(double)];
            memset(resp, 0, sizeof(resp));

            resp[0] = 0;
            memcpy(resp + 1, &servers, sizeof(size_t));
            memcpy(resp + 1 + sizeof(size_t), &ram, sizeof(size_t));
            memcpy(resp + 1 + 2 * sizeof(size_t), &disk, sizeof(size_t));
            memcpy(resp + 1 + 3 * sizeof(size_t), &cpu, sizeof(double));

            if (write(resp_fd, resp, sizeof(resp)) == -1) {
                close(resp_fd);
                close(req_fd);
                perror("write");
                result = 1;
                goto cleanup;
            }

            // Session loop: process client commands until DISCONNECT or EOF
            char op_code;
            while ((read_bytes = read(req_fd, &op_code, sizeof(char))) > 0) {
                if (op_code == DISCONNECT) {
                    break;
                } else if (op_code == DEFINE) {
                    if (handle_define(&dc, req_fd, resp_fd) == 1) {
                        close(resp_fd);
                        close (req_fd);
                        result = 1;
                        goto cleanup;
                    }
                } else if (op_code == RESERVE) {
                    if (handle_reserve(&dc, req_fd, resp_fd) == 1) {
                        close(resp_fd);
                        close(req_fd);
                        result = 1;
                        goto cleanup;
                    }
                } else if (op_code == EXE) {
                    if (handle_exe(&dc, req_fd, resp_fd) == 1) {
                        close(resp_fd);
                        close(req_fd);
                        result = 1;
                        goto cleanup;
                    }
                } else if (op_code == LIST) {
                    if (handle_list(&dc, resp_fd) == 1) {
                        close(resp_fd);
                        close(req_fd);
                        result = 1;
                        goto cleanup;
                    }
                } else {
                    close(resp_fd);
                    close(req_fd);
                    result = 1;
                    goto cleanup;
                }

            }

            if (read_bytes == -1) {
                close(resp_fd);
                close(req_fd);
                perror("read");
                goto cleanup;
            }

            if (close(resp_fd) == -1) {
                close(req_fd);
                perror("close");
                goto cleanup;
            }
            if (close(req_fd) == -1) {
                perror("close");
                goto cleanup;
            }
        } 

    }

    result = 0;

cleanup:
    // Stop the waiter and release Data Center resources on every exit path.
    datacenter_destroy(&dc);
    return result;
}