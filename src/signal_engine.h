#ifndef SIGNAL_ENGINE_H
#define SIGNAL_ENGINE_H

#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/types.h>

#define MAX_SIGNALS 32
#define RING_BUFFER_SIZE 64

typedef enum {
    ACTION_DEFAULT = 0,
    ACTION_IGNORE,
    ACTION_CUSTOM_HANDLER,
    ACTION_GRACEFUL_SHUTDOWN
} SignalPolicy;

typedef struct {
    int signum;
    pid_t sender_pid;
    uid_t sender_uid;
    int si_code;
    uint64_t timestamp_ms;
} SignalEvent;

typedef struct {
    SignalEvent events[RING_BUFFER_SIZE];
    volatile sig_atomic_t head;
    volatile sig_atomic_t tail;
    volatile sig_atomic_t dropped_count;
} AsyncSafeRingBuffer;

typedef struct {
    int signum;
    const char *name;
    SignalPolicy policy;
    uint64_t received_count;
    uint64_t handled_count;
    bool is_blocked;
} SignalDescriptor;

// Engine API
int engine_init(void);
int engine_register_signal(int signum, SignalPolicy policy);
int engine_block_signal(int signum);
int engine_unblock_signal(int signum);
int engine_dispatch_pending(void);
void engine_print_status(void);
void engine_send_test_signal(pid_t target_pid, int signum, int payload_val);
bool engine_is_running(void);
void engine_shutdown(void);

#endif // SIGNAL_ENGINE_H
