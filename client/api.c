#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>

#include "filesystem.h"
#include "api.h"
#include "parser.h"

static int req_fd = -1;
static int resp_fd = -1;
static char req_pipe[MAX_STRING_SIZE] = {0};
static char resp_pipe[MAX_STRING_SIZE] = {0};


void pretty_print_cloud_specs(size_t num_servers, size_t ram, size_t disk, double cpus) {
    printf("╔══════════════════════════════════════════╗\n");
    printf("║         CloudIST - Connected!            ║\n");
    printf("╠══════════════════════════════════════════╣\n");
    printf("║                                          ║\n");
    printf("║  Servers       : %-24zu║\n", num_servers);
    printf("║  RAM / Server  : %-24zu║\n", ram);
    printf("║  Disk / Server : %-24zu║\n", disk);
    printf("║  CPUs / Server : %-24.2f║\n", cpus);
    printf("║                                          ║\n");
    printf("╚══════════════════════════════════════════╝\n");
    printf("\n");
}

char *convert_vm_state_to_string(VMState state) {
    switch (state) {
        case VM_STATE_RESERVED:   return "RESERVED";
        case VM_STATE_RUNNING:    return "RUNNING";
        case VM_STATE_TERMINATED: return "TERMINATED";
        default:                  return "UNKNOWN";
    }
}

void print_vm(char * vm_id, char * vm_type_id, size_t server_id, char vm_state) {
    printf("VM ID : %s | VM Type: %s | Server ID: %zu | State: %s\n",
                vm_id,
                vm_type_id,
                server_id,
                convert_vm_state_to_string((VMState) vm_state));
}

/**
 * Establishes a session with the CloudIST server via named pipes (FIFOs).
 *
 * 1. Creates the client's request and response FIFOs (unlinking any stale ones).
 * 2. Sends a CONNECT request (OP_CODE = 1) to the server's registration FIFO
 *    containing both client FIFO paths (40 bytes each), client_id, and client PID.
 * 3. Opens the session FIFOs (response for reading, request for writing) and
 *    reads the server's reply with the DataCenter specifications.
 *
 * @return 0 on success, 1 on error or if the server rejects the connection.
 */
int cloudIst_connect(char const* req_pipe_path, char const* resp_pipe_path, char const* server_pipe_path, unsigned int client_id) {

    if (req_pipe_path == NULL || resp_pipe_path == NULL || server_pipe_path == NULL)
        return 1;

    if (req_pipe_path[0] == '\0' || resp_pipe_path[0] == '\0' || server_pipe_path[0] == '\0')
        return 1;

    if (strlen(req_pipe_path) >= MAX_PIPE_PATH_LENGTH || strlen(resp_pipe_path) >= MAX_PIPE_PATH_LENGTH || strcmp(req_pipe_path, resp_pipe_path) == 0)
        return 1;

    unlink(req_pipe_path);
    if (mkfifo(req_pipe_path, 0666) == -1) {
        return 1;
    }
    strncpy(req_pipe, req_pipe_path, 39);

    unlink(resp_pipe_path);
    if (mkfifo(resp_pipe_path, 0666) == -1) {
        unlink(req_pipe_path);
        return 1;
    }
    strncpy(resp_pipe, resp_pipe_path, 39);

    int server_fd;
    if ((server_fd = open(server_pipe_path, O_WRONLY)) == -1) {
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        return 1;
    }

    // Serialize CONNECT message into a contiguous byte buffer to avoid struct padding
    char msg[1 + 40 + 40 + sizeof(unsigned int) + sizeof(pid_t)];
    memset(msg, 0, sizeof(msg)); // Fills the whole vector with '\0'
    msg[0] = CONNECT;
    strncpy(msg + 1, req_pipe_path, 39);
    strncpy(msg + 1 + MAX_STRING_SIZE, resp_pipe_path, 39);
    memcpy(msg + 1 + 2*MAX_STRING_SIZE, &client_id, sizeof(unsigned int));

    pid_t pid = getpid();
    memcpy(msg + 1 + 2*MAX_STRING_SIZE + sizeof(unsigned int), &pid, sizeof(pid_t));

    if (write_all(server_fd, msg, sizeof(msg)) != 1) {
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        close(server_fd);
        return 1;
    }
    
    close(server_fd);

    // Open response pipe first (O_RDONLY) then request pipe (O_WRONLY) to match server order
    if ((resp_fd = open(resp_pipe_path, O_RDONLY)) == -1) {
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        return 1;
    }
    if ((req_fd = open (req_pipe_path, O_WRONLY)) == -1) {
        close(resp_fd);
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        return 1;
    }

    char resp[1 + 3 * sizeof(size_t) + sizeof(double)];
    if (read_all(resp_fd, resp, sizeof(resp)) != 1) {
        close(resp_fd);
        close(req_fd);
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        return 1;
    }

    // Deserialize server specifications from the response buffer
    char result = resp[0];
    if (result != 0) {
        close(resp_fd);
        close(req_fd);
        unlink(req_pipe_path);
        unlink(resp_pipe_path);
        return 1;
    }
    
    size_t num_servers, ram, disk;
    memcpy(&num_servers, resp + 1, sizeof(size_t));
    memcpy(&ram, resp + 1 + sizeof(size_t), sizeof(size_t));
    memcpy(&disk, resp + 1 + 2 * sizeof(size_t), sizeof(size_t));
    
    double cpus;
    memcpy(&cpus, resp + 1 + 3 * sizeof(size_t), sizeof(double));

    //Print server's specifications to stdout
    pretty_print_cloud_specs(num_servers, ram, disk, cpus);
    return 0;
}

/**
 * Terminates the active session with the CloudIST server.
 *
 * Sends a DISCONNECT request (OP_CODE = 2) over the request FIFO (no reply
 * is expected), closes both session file descriptors, and unlinks the client FIFOs.
 *
 * @return 0 on success, 1 if writing, closing, or unlinking fails.
 */
int cloudIst_disconnect(void) {

    if (req_fd == -1 || resp_fd == -1) {
        req_fd = -1;
        resp_fd = -1;
        return 1;
    }

    char op_code = DISCONNECT;
    // Notify the server of disconnection (no response is expected)
    if (write_all(req_fd, &op_code, sizeof(char)) != 1) {
        close(req_fd);
        close(resp_fd);
        unlink(req_pipe);
        unlink(resp_pipe);
        req_fd = -1;
        resp_fd = -1;
        return 1;
    }
    
    // Close session file descriptors and reset them to invalid (-1)
    if (close(req_fd) == -1 || close(resp_fd) == -1) {
        unlink(req_pipe);
        unlink(resp_pipe);
        req_fd = -1;
        resp_fd = -1;
        return 1;
    }
    
    req_fd = -1;
    resp_fd = -1;

    // Remove client FIFO files from the filesystem
    if (unlink(req_pipe) == -1 || unlink(resp_pipe) == -1) {
        return 1;
    }

    return 0;
}

/**
 * Sends a DEFINE request (OP_CODE = 3) to register a new VM type on the server.
 *
 * Serializes the VMType fields into a contiguous byte buffer, writes it to the
 * request FIFO, and waits for a 1-byte result code on the response FIFO.
 *
 * @param vm_type Struct containing the VM type ID, paths, and resource requirements.
 * @return 0 on success, 1 on communication error or if the server rejects the definition.
 */
int cloudIst_define(VMType vm_type) {

    if (req_fd == -1 || resp_fd == -1)
        return 1;

    char msg[1 + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE + 2 * sizeof(size_t) + sizeof(double)];

    // Serialize DEFINE message into a contiguous byte buffer to avoid struct padding
    // Pack string fields with null-termination guaranteed
    memset(msg, 0, sizeof(msg));
    msg[0] = DEFINE;
    strncpy(msg + 1, vm_type.id, MAX_STRING_SIZE - 1);
    strncpy(msg + 1 + MAX_STRING_SIZE, vm_type.input_folder, MAX_PATH_SIZE - 1);
    strncpy(msg + 1 + MAX_STRING_SIZE + MAX_PATH_SIZE, vm_type.exec_path, MAX_PATH_SIZE - 1);
    memcpy(msg + 1 + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE, &vm_type.required.ram, sizeof(size_t));
    memcpy(msg + 1 + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE + sizeof(size_t), &vm_type.required.disk, sizeof(size_t));
    memcpy(msg + 1 + MAX_STRING_SIZE + 2 * MAX_PATH_SIZE + 2 * sizeof(size_t), &vm_type.required.cpu, sizeof(double));

    // Send serialized DEFINE request to the server
    if (write_all(req_fd, msg, sizeof(msg)) != 1) {
        return 1;
    }

    // Wait for 1-byte operation status (0 = success)
    char result;
    if (read_all(resp_fd, &result, sizeof(char)) != 1) {
        return 1;
    }

    return result == 0 ? 0 : 1;
}

/**
 * Sends a RESERVE request (OP_CODE = 4) to create a VM reservation on the server.
 *
 * Validates the item count, serializes the reservation header (ID, count, timeout) and items
 * sequentially into a byte buffer, writes it to the request FIFO, and waits
 * for a 1-byte result code on the response FIFO.
 *
 * @param reservation Struct containing the reservation ID and requested VM items.
 * @return 0 on success, 1 on invalid item count, communication error, or server rejection.
 */
int cloudIst_reserve(Reservation reservation) {

    if (req_fd == -1 || resp_fd == -1)
        return 1;

    if (reservation.items_count > MAX_RESERVATIONS_ITEMS || reservation.items_count == 0) {
        return 1;
    }
    
    char msg[1 + MAX_STRING_SIZE + sizeof(size_t) + reservation.items_count * (MAX_STRING_SIZE + 2 * sizeof(size_t)) + sizeof(unsigned int)];

    // Serialize RESERVE header (OP_CODE, reservation ID, items_count, timeout)
    memset(msg, 0, sizeof(msg));
    msg[0] = RESERVE;

    strncpy(msg + 1, reservation.id, MAX_STRING_SIZE);
    memcpy(msg + 1 + MAX_STRING_SIZE, &reservation.items_count, sizeof(size_t));

    memcpy(msg + 1 + MAX_STRING_SIZE + sizeof(size_t), &reservation.timeout, sizeof(unsigned int));

    // Serialize each reservation item using a running byte offset
    size_t off_set = 1 + MAX_STRING_SIZE + sizeof(size_t) + sizeof(unsigned int);
    for (size_t i = 0; i < reservation.items_count; i++) {
        memcpy(msg + off_set, reservation.items[i].vm_type_id, MAX_STRING_SIZE - 1);
        off_set += MAX_STRING_SIZE;
        memcpy(msg + off_set, &reservation.items[i].amount, sizeof(size_t));
        off_set += sizeof(size_t);
        memcpy(msg + off_set, &reservation.items[i].server_id, sizeof(size_t));
        off_set += sizeof(size_t);
    }

    // Send serialized RESERVE request to the server
    if (write_all(req_fd, msg, sizeof(msg)) != 1) {
        return 1;
    }

    // Wait for 1-byte operation status (0 = success)
    char result;
    if (read_all(resp_fd, &result, sizeof(char)) != 1) {
        return 1;
    }

    return result == 0 ? 0 : 1;
}

/**
 * Sends an EXE/RUN request (OP_CODE = 5) to start a reserved set of VMs.
 *
 * Serializes the reservation ID into a fixed-size buffer, writes it to the
 * request FIFO, and waits for a 1-byte result code on the response FIFO.
 *
 * @param reservation_id String identifying the reservation to run.
 * @return 0 on success, 1 on communication error or if the server rejects the request.
 */
int cloudIst_run(char *reservation_id) {

    if (req_fd == -1 || resp_fd == -1 || reservation_id == NULL)
        return 1;

    char msg[1 + MAX_STRING_SIZE];

    // Serialize EXE request (OP_CODE + 40-byte reservation ID)
    memset(msg, 0, sizeof(msg));

    msg[0] = EXE;
    strncpy(msg + 1, reservation_id, MAX_STRING_SIZE - 1);

    // Send serialized EXE request to the server
    if (write_all(req_fd, msg, sizeof(msg)) != 1) {
        return 1;
    }

    // Wait for 1-byte operation status (0 = success)
    char result;
    if (read_all(resp_fd, &result, sizeof(char)) != 1) {
        return 1;
    }

    return result == 0 ? 0 : 1;
}

/**
 * Sends a LIST request (OP_CODE = 6) to retrieve all VMs allocated on the server.
 *
 * Reads the response header (result + num_vms), then reads each VM entry
 * sequentially and prints it to stdout using print_vm().
 *
 * @return 0 on success, 1 on communication error or server failure.
 */
int cloudIst_list_vms() {

    if (req_fd == -1 || resp_fd == -1)
        return 1;
    
    char msg = LIST;

    // Send LIST request (OP_CODE = 6) to the server
    if (write_all(req_fd, &msg, sizeof(char)) != 1) {
        return 1;
    }

    // Read response header (1-byte result + num_of_vms)
    char resp[1 + sizeof(size_t)];
    if (read_all(resp_fd, resp, sizeof(resp)) != 1) {
        return 1;
    }

    if (resp[0] != 0) {
        return 1;
    }

    
    size_t num_of_vms;
    memcpy(&num_of_vms, resp + 1, sizeof(size_t));

    if (num_of_vms == 0) {
        return 0;
    }

    // Read all VM entries in bulk from the response FIFO
    char vms_info[num_of_vms * (MAX_VM_ID_STRING + MAX_STRING_SIZE + sizeof(int) + sizeof(size_t) + sizeof(char))];
    if (read_all(resp_fd, vms_info, sizeof(vms_info)) != 1) {
        return 1;
    }

    char vm_id[MAX_VM_ID_STRING], vm_type_id[MAX_STRING_SIZE], vm_state;
    int client_id;
    size_t server_id;

    // Deserialize each VM entry and print it to stdout
    size_t off_set = 0;
    for (size_t i = 0; i < num_of_vms; i++) {
        strncpy(vm_id, vms_info + off_set, MAX_VM_ID_STRING - 1);
        vm_id[MAX_VM_ID_STRING - 1] = '\0';
        off_set += MAX_VM_ID_STRING;
        strncpy(vm_type_id, vms_info + off_set, MAX_STRING_SIZE - 1);
        vm_type_id[MAX_STRING_SIZE- 1] = '\0';
        off_set += MAX_STRING_SIZE;
        memcpy(&client_id, vms_info + off_set, sizeof(int));
        off_set += sizeof(int);
        memcpy(&server_id, vms_info + off_set, sizeof(size_t));
        off_set += sizeof(size_t);
        vm_state = vms_info[off_set];
        off_set += sizeof(char);

        print_vm(vm_id, vm_type_id, server_id, vm_state);
    }
    
    return 0;
}

/**
 * Dispatches a parsed command either to the remote CloudIST server via the
 * client API or locally (CMD_WAIT / 'E' runs nanosleep on the client side).
 *
 * @param cmd Pointer to the parsed command.
 * @return 0 to continue processing commands, 1 to stop on invalid/EOC.
 */
int send_command(ParsedCommand *cmd) {

    switch (cmd->type) {
        case CMD_DEFINE:
            if (cloudIst_define(cmd->data.vmtype)) {
                fprintf(stderr, "Error defining VM type %s\n", cmd->data.vmtype.id);
            } else {
                fprintf(stdout, "Defined VM %s\n", cmd->data.vmtype.id);
            }
            break;

        case CMD_RESERVE:
            if (cloudIst_reserve(cmd->data.reservation)) {
                fprintf(stderr, "Error making reservation %s\n", cmd->data.reservation.id);
            } else {
                fprintf(stdout, "Reserved %s\n", cmd->data.reservation.id);
            }
            break;

        case CMD_EXECUTE:
            if (cloudIst_run(cmd->data.id)) {
                fprintf(stderr, "Failed to execute reservation %s.\n", cmd->data.id);
            } else {
                printf("Running reservation %s\n", cmd->data.id);
            }
            break;

        case CMD_LIST:
            if (cloudIst_list_vms()) {
                fprintf(stderr, "Failed to list VMs.\n");
            } else {
                printf("show list\n");
            }
            break;

        case CMD_WAIT:
            if (cmd->data.delay > 0) {
                printf("Waiting...\n");
                struct timespec delay = {
                    .tv_sec = (time_t)(cmd->data.delay / 1000U),
                    .tv_nsec = (long)(cmd->data.delay % 1000U) * 1000000L
                };
                nanosleep(&delay, NULL);
            }
            break;
            
        case CMD_EMPTY:
            break;

        case CMD_HELP: 
            break;

        case CMD_INVALID:
            return 1;

        case EOC:
            return 1;

    }

    return 0;
}