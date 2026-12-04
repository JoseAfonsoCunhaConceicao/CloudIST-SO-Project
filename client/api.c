#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <time.h>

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
 *    containing both client FIFO paths (40 bytes each) and the client_id.
 * 3. Opens the session FIFOs (response for reading, request for writing) and
 *    reads the server's reply with the DataCenter specifications.
 *
 * @return 0 on success, 1 on error or if the server rejects the connection.
 */
int cloudIst_connect(char const* req_pipe_path, char const* resp_pipe_path, char const* server_pipe_path, unsigned int client_id) {

    unlink(req_pipe_path);
    if (mkfifo(req_pipe_path, 0666) == -1) {
        return 1;
    }
    strncpy(req_pipe, req_pipe_path, 39);

    unlink(resp_pipe_path);
    if (mkfifo(resp_pipe_path, 0666) == -1) {
        return 1;
    }
    strncpy(resp_pipe, resp_pipe_path, 39);

    int server_fd;
    if ((server_fd = open(server_pipe_path, O_WRONLY)) == -1) {
        return 1;
    }

    // Serialize CONNECT message into a contiguous byte buffer to avoid struct padding
    char msg[1 + 40 + 40 + sizeof(unsigned int)];
    memset(msg, 0, sizeof(msg)); // Fills the whole vector with '\0'
    msg[0] = CONNECT;
    strncpy(msg + 1, req_pipe_path, 39);
    strncpy(msg + 41, resp_pipe_path, 39);
    memcpy(msg + 81, &client_id, sizeof(unsigned int));

    if (write(server_fd, msg, sizeof(msg)) == -1) {
        close(server_fd);
        return 1;
    }
    
    close(server_fd);

    // Open response pipe first (O_RDONLY) then request pipe (O_WRONLY) to match server order
    if ((resp_fd = open(resp_pipe_path, O_RDONLY)) == -1) {
        return 1;
    }
    if ((req_fd = open (req_pipe_path, O_WRONLY)) == -1) {
        close(resp_fd);
        return 1;
    }

    char resp[1 + 3 * sizeof(size_t) + sizeof(double)];
    if (read(resp_fd, resp, sizeof(resp)) == -1) {
        close(resp_fd);
        close(req_fd);
        return 1;
    }

    // Deserialize server specifications from the response buffer
    char result = resp[0];
    if (result != 0) {
        close(resp_fd);
        close(req_fd);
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


int cloudIst_disconnect(void){
    //TODO close pipes
    char op_code = DISCONNECT;
    if (write(req_fd, &op_code, sizeof(char)) == -1) {
        close(req_fd);
        close(resp_fd);
        return 1;
    }
    
    if (close(req_fd) == -1 || close(resp_fd) == -1) {
        return 1;
    }
    
    req_fd = -1;
    resp_fd = -1;

    if (unlink(req_pipe) == -1 || unlink(resp_pipe) == -1) {
        return 1;
    }

    return 0;
}

int cloudIst_define(VMType vm_type) {
    (void) vm_type;
    //TODO: send define command to the server (through the request pipe) and wait for the response (through the response pipe)
    printf("Implement me pls\n");
    return 0;
}

int cloudIst_reserve(Reservation reservation) {
    (void) reservation;
    //TODO: send reserve command to the server (through the request pipe) and wait for the response (through the response pipe)
    printf("Implement me pls\n");
    return 0;
}

int cloudIst_run(char *reservation_id) {
    (void) reservation_id;
    //TODO: send run/arranca command to the server (through the request pipe) and wait for the response (through the response pipe)
    printf("Implement me pls\n");
    return 0;
}

int cloudIst_list_vms() {
    //TODO: send List command to the server (through the request pipe) and wait for the response (through the response pipe)
    printf("Implement me pls\n");

    //TODO: dont forget to print output to stdout using the format from function print_vm()
    return 0;
}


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
                printf("show list");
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