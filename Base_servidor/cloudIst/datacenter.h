#ifndef DATACENTER__H
#define DATACENTER__H

#include <stdio.h>
#include <sys/types.h>
#include <pthread.h>

#include "resources.h"
#include "../common/constants.h"
#include "../common/filesystem.h"
#include "../common/common.h"


typedef struct DataCenter {
    Server *servers;                 // List of Servers.
    size_t num_servers;              // Number of Servers.

    pthread_mutex_t lock;     // Protects shared DataCenter state, including running.

    VMType vm_types[MAX_VM_TYPES];
    size_t num_vm_types;

    Reservation reservations[MAX_RESERVATIONS];
    size_t num_reservations;

    int running;                 
    pthread_t waiter_tid;

    size_t local_cores;

    pthread_cond_t reached_timeout;
    pthread_t timeout_tid;

} DataCenter;
/**
 * Thread-safe printf: prints to stdout while holding the print lock
 * and flushes stdout before returning.
 *
 * Must not be called by a child process after fork().
 *
 * @param format printf-style format string.
 */
void datacenter_printf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

/**
 * Event-driven timeout monitor thread (no polling or sleep).
 *
 * Uses pthread_cond_timedwait on dc->reached_timeout to sleep until the
 * earliest reservation deadline:
 * - Phase 1 (RES_STATE_RUNNING expired): sends SIGTERM to running VMs,
 *   transitions to RES_STATE_TERMINATING, and sets deadline to now + 2s.
 * - Phase 2 (RES_STATE_TERMINATING expired): sends SIGKILL to surviving VMs,
 *   marks RES_STATE_FINISHED, and notifies the client with SIGUSR1.
 *
 * @param arg Pointer to the DataCenter.
 * @return NULL on shutdown.
 */
void *datacenter_timeout(void *arg);

/**
 * Initializes a Data Center.
 *
 * @param dc DataCenter being initialized.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_init(DataCenter *dc);

/**
 * Stops the VM waiter, waits for running VMs to finish, and frees the
 * Data Center's allocated resources.
 *
 * @param dc DatacCenter being destroyed.
 */
void datacenter_destroy(DataCenter *dc);

/**
 * Configures the DataCenter servers and local core count without
 * processing local .conf files.
 *
 * @param dc Pointer to an initialized DataCenter.
 * @param num_servers Number of simulated servers to allocate.
 * @param resources Resource capacity (RAM, disk, CPU) per server.
 * @param local_cores Number of local machine cores available.
 * @return 0 on success, 1 on invalid configuration or allocation failure.
 */
int datacenter_setup(DataCenter* dc, size_t num_servers, Resources* resources, size_t local_cores);

/**
 * Defines a VM for the Data Center
 *
 * @param dc Pointer to a Data Center.
 * @param type Pointer to VM type.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_define_VM(DataCenter *dc, struct VMType *type);

/**
 * Reserves a set of VMs for a given reservation.
 *
 * @param dc Pointer to a Data Center.
 * @param reservation Pointer to a Reservation.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_reserve(DataCenter *dc, Reservation *reservation);

/**
 * Lists the current state of the Data Center.
 *
 * @param dc Pointer to a Data Center.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_list(DataCenter *dc);

/**
 * Executes a reservation, launching the VMs.
 *
 * @param dc Pointer to a Data Center.
 * @param reservation_id ID of the reservation to execute.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_execute(DataCenter *dc, const char *reservation_id);

/**
 * Executes a delay command.
 * 
 * @param delay_ms Delay in ms.
 */
void datacenter_wait(unsigned int delay_ms);

/**
 * Cleans up all pending reservations belonging to a disconnecting client,
 * freeing their allocated VMs and returning their resources to the hosting servers.
 * Running reservations are left untouched.
 *
 * @param dc Pointer to a Data Center.
 * @param client_id Logical session ID of the client whose pending reservations will be removed.
 */
void datacenter_cleanup_pending_reservations(DataCenter *dc, unsigned int client_id);

#endif // DATACENTER__H