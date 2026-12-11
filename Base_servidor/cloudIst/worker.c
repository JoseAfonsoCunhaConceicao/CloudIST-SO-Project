#include "worker.h"

#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include "../common/filesystem.h"

int handle_define(DataCenter* dc, int req_fd, int resp_fd) {
    char msg[MAX_STRING_SIZE + 2 * (MAX_PATH_SIZE + sizeof(size_t)) + sizeof(double)];

    // Read serialized VMType payload (excluding OP_CODE)
    if (read_all(req_fd, msg, sizeof(msg)) != 1) {
        perror("read_all");
        return 1;
    }

    // Deserialize VMType fields into struct
    VMType vm_type;
    memset(&vm_type, 0, sizeof(vm_type));

    strncpy(vm_type.id, msg, MAX_STRING_SIZE - 1);
    strncpy(vm_type.input_folder, msg + MAX_STRING_SIZE, MAX_PATH_SIZE - 1);
    strncpy(vm_type.exec_path, msg + MAX_STRING_SIZE + MAX_PATH_SIZE, MAX_PATH_SIZE - 1);
    memcpy(&vm_type.required.ram, msg + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE, sizeof(size_t));
    memcpy(&vm_type.required.disk, msg + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE + sizeof(size_t), sizeof(size_t));
    memcpy(&vm_type.required.cpu, msg + MAX_STRING_SIZE + 2 * (MAX_PATH_SIZE + sizeof(size_t)), sizeof(double));

    // Register VM type in DataCenter and send 1-byte status reply
    int res = datacenter_define_VM(dc, &vm_type);

    char result = (res == 0) ? 0 : 1;

    if (write_all(resp_fd, &result, sizeof(char)) != 1) {
        perror("write_all");
        return 1;
    }

    return 0;
}

int handle_reserve(DataCenter* dc, int req_fd, int resp_fd, unsigned int client_id, pid_t client_pid, int *has_reserved) {
    char msg[MAX_STRING_SIZE + sizeof(size_t) + sizeof(unsigned int)];
    memset(msg, 0, sizeof(msg));

    // Read reservation header (reservation ID + items_count + timeout)
    if (read_all(req_fd, msg, sizeof(msg)) != 1) {
        perror("read_all");
        return 1;
    }

    Reservation res_req;
    memset(&res_req, 0, sizeof(res_req));

    strncpy(res_req.id, msg, MAX_STRING_SIZE - 1);
    memcpy(&res_req.items_count, msg + MAX_STRING_SIZE, sizeof(size_t));

    if (res_req.items_count > MAX_RESERVATIONS_ITEMS || res_req.items_count == 0) {
        return 1;
    }

    memcpy(&res_req.timeout, msg + MAX_STRING_SIZE + sizeof(size_t), sizeof(unsigned int));

    // Read all reservation items payload
    char items_req[MAX_RESERVATIONS_ITEMS * (MAX_STRING_SIZE + 2 * sizeof(size_t))];
    if (read_all(req_fd, items_req, res_req.items_count * (MAX_STRING_SIZE + 2 * sizeof(size_t))) != 1) {
        perror("read_all");
        return 1;
    }

    // Deserialize each reservation item using a running byte offset
    size_t off_set = 0;
    for (size_t i = 0; i < res_req.items_count; i++) {
        strncpy(res_req.items[i].vm_type_id, items_req + off_set, MAX_STRING_SIZE - 1);
        off_set += MAX_STRING_SIZE;
        memcpy(&res_req.items[i].amount, items_req + off_set, sizeof(size_t));
        off_set += sizeof(size_t);
        memcpy(&res_req.items[i].server_id, items_req + off_set, sizeof(size_t));
        off_set += sizeof(size_t);
    }
    res_req.client_pid = client_pid;
    res_req.client_id = (int) client_id;

    int res = 1;
    if (!(*has_reserved)) {
        // Submit reservation to DataCenter and send 1-byte status reply
        res = datacenter_reserve(dc, &res_req);
        if (res == 0) {
            *has_reserved = 1;
        }
    }

    char result = (res == 0) ? 0 : 1;

    if (write_all(resp_fd, &result, sizeof(char)) != 1) {
        perror("write_all");
        return 1;
    }

    return 0;
}

int handle_exe(DataCenter* dc, int req_fd, int resp_fd) {
    
    char reservation_id[MAX_STRING_SIZE];
    memset(reservation_id, 0, MAX_STRING_SIZE);

    // Read 40-byte reservation ID from request FIFO
    if (read_all(req_fd, reservation_id, sizeof(reservation_id)) != 1) {
        perror("read_all");
        return 1;
    }

    reservation_id[MAX_STRING_SIZE - 1] = '\0';

    // Launch reservation VMs and send 1-byte status reply
    int res = datacenter_execute(dc, reservation_id);

    char result = (res == 0) ? 0 : 1;

    if (write_all(resp_fd, &result, sizeof(char)) != 1) {
        perror("write_all");
        return 1;
    }

    return 0;
}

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

    
    if (num_vms == 0) {
        pthread_mutex_unlock(&dc->lock);
        if (write_all(resp_fd, msg, sizeof(msg)) != 1) {
            perror("write_all");
            return 1;
        }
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
            vms_info[off_set++] = (char) vm->state;
        }
    }
    
    pthread_mutex_unlock(&dc->lock);

    // Send response header (0 = success, total VM count)
    if (write_all(resp_fd, msg, sizeof(msg)) != 1) {
        perror("write_all");
        return 1;
    }
    
    if (write_all(resp_fd, vms_info, sizeof(vms_info)) != 1) {
        perror("write_all");
        return 1;
    }


    return 0;
}

void* worker_thread(void* arg) {
    WorkerArgs* args = (WorkerArgs*) arg;

    int req_fd = -1;
    int resp_fd = -1;

    SessionRequest req;

    while (1) {
        
        // Block until a client SessionRequest is available
        if (buffer_pop(args->buffer, &req) != 0) {
            break;
        }
        
        // Open session FIFOs with O_CLOEXEC to prevent FD leaks into forked VM children
        // Open response pipe first (O_WRONLY) then request pipe (O_RDONLY) to avoid deadlock
        if ((resp_fd = open(req.resp_pipe, O_WRONLY | O_CLOEXEC)) == -1) {
            perror("open");
            continue;
        }

        if ((req_fd = open(req.req_pipe, O_RDONLY | O_CLOEXEC)) == -1) {
            close(resp_fd);
            perror("open");
            continue;
        }

        // Send DataCenter specifications back to the client
        char resp[1 + 3 * sizeof(size_t) + sizeof(double)];
        memset(resp, 0, sizeof(resp));

        resp[0] = 0;
        memcpy(resp + 1, &args->dc->num_servers, sizeof(size_t));
        memcpy(resp + 1 + sizeof(size_t), &args->dc->servers[0].total.ram, sizeof(size_t));
        memcpy(resp + 1 + 2 * sizeof(size_t), &args->dc->servers[0].total.disk, sizeof(size_t));
        memcpy(resp + 1 + 3 * sizeof(size_t), &args->dc->servers[0].total.cpu, sizeof(double));

        if (write_all(resp_fd, resp, sizeof(resp)) != 1) {
            close(resp_fd);
            close(req_fd);
            perror("write_all");
            continue;
        }

        // Session loop: process client commands until DISCONNECT or EOF
        int has_reserved = 0;
        char op_code;
        while (read_all(req_fd, &op_code, sizeof(char)) == 1) {
            if (op_code == DISCONNECT) {
                break;
            } else if (op_code == DEFINE) {
                if (handle_define(args->dc, req_fd, resp_fd) == 1) {
                    break;
                }
            } else if (op_code == RESERVE) {
                if (handle_reserve(args->dc, req_fd, resp_fd, req.client_id, req.client_pid, &has_reserved) == 1) {
                    break;
                }
            } else if (op_code == EXE) {
                if (handle_exe(args->dc, req_fd, resp_fd) == 1) {
                    break;
                }
            } else if (op_code == LIST) {
                if (handle_list(args->dc, resp_fd) == 1) {
                    break;
                }
            } else {
                break;
            }
        }

        // Clean up any PENDING reservations left by this client before closing session
        datacenter_cleanup_pending_reservations(args->dc, req.client_pid);

        // Close session FIFOs before picking up the next client
        if (close(resp_fd) == -1) {
                perror("close");
            }
            
        if (close(req_fd) == -1) {
            perror("close");
        }
    }

    return NULL;
}