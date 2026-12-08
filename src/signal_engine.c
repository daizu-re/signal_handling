#include "signal_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>

static SignalDescriptor signal_table[MAX_SIGNALS];
static AsyncSafeRingBuffer event_queue;
static volatile sig_atomic_t keep_running = 1;

static uint64_t get_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

static const char* get_signal_name(int signum) {
    switch (signum) {
        case SIGINT:  return "SIGINT (Interrupt)";
        case SIGTERM: return "SIGTERM (Terminate)";
        case SIGHUP:  return "SIGHUP (Hangup / Reload)";
        case SIGUSR1: return "SIGUSR1 (User Defined 1)";
        case SIGUSR2: return "SIGUSR2 (User Defined 2)";
        case SIGALRM: return "SIGALRM (Timer Alarm)";
        case SIGCHLD: return "SIGCHLD (Child Status)";
        default:      return "UNKNOWN";
    }
}

// Async-Signal-Safe Handler (only uses volatile sig_atomic_t & async-safe ops)
static void async_signal_handler(int signum, siginfo_t *info, void *ucontext) {
    (void)ucontext;
    int next_head = (event_queue.head + 1) % RING_BUFFER_SIZE;
    if (next_head == event_queue.tail) {
        event_queue.dropped_count++;
        return;
    }

    event_queue.events[event_queue.head].signum = signum;
    event_queue.events[event_queue.head].sender_pid = info ? info->si_pid : 0;
    event_queue.events[event_queue.head].sender_uid = info ? info->si_uid : 0;
    event_queue.events[event_queue.head].si_code = info ? info->si_code : 0;
    event_queue.events[event_queue.head].timestamp_ms = 0; // Populated safely or via monotonic if safe

    event_queue.head = next_head;
}

int engine_init(void) {
    memset(signal_table, 0, sizeof(signal_table));
    memset(&event_queue, 0, sizeof(event_queue));

    int managed_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGUSR1, SIGUSR2, SIGALRM, SIGCHLD};
    int count = sizeof(managed_signals) / sizeof(managed_signals[0]);

    for (int i = 0; i < count; i++) {
        int sig = managed_signals[i];
        if (sig < MAX_SIGNALS) {
            signal_table[sig].signum = sig;
            signal_table[sig].name = get_signal_name(sig);
            signal_table[sig].policy = ACTION_DEFAULT;
            signal_table[sig].received_count = 0;
            signal_table[sig].handled_count = 0;
            signal_table[sig].is_blocked = false;
        }
    }
    keep_running = 1;
    return 0;
}

int engine_register_signal(int signum, SignalPolicy policy) {
    if (signum <= 0 || signum >= MAX_SIGNALS || signum == SIGKILL || signum == SIGSTOP) {
        fprintf(stderr, "[ERROR] Signal %d cannot be caught or is out of range.\n", signum);
        return -1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    // Block other managed signals during handler execution to prevent reentrancy hazards
    sigaddset(&sa.sa_mask, SIGINT);
    sigaddset(&sa.sa_mask, SIGTERM);
    sigaddset(&sa.sa_mask, SIGUSR1);
    sigaddset(&sa.sa_mask, SIGUSR2);

    if (policy == ACTION_DEFAULT) {
        sa.sa_handler = SIG_DFL;
    } else if (policy == ACTION_IGNORE) {
        sa.sa_handler = SIG_IGN;
    } else {
        sa.sa_sigaction = async_signal_handler;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
    }

    if (sigaction(signum, &sa, NULL) == -1) {
        perror("[ERROR] sigaction failed");
        return -1;
    }

    signal_table[signum].signum = signum;
    signal_table[signum].name = get_signal_name(signum);
    signal_table[signum].policy = policy;
    printf("[ENGINE] Registered %-25s -> Policy: %d\n", signal_table[signum].name, policy);
    return 0;
}

int engine_block_signal(int signum) {
    if (signum <= 0 || signum >= MAX_SIGNALS || signum == SIGKILL || signum == SIGSTOP) {
        return -1;
    }
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, signum);

    if (sigprocmask(SIG_BLOCK, &mask, NULL) == -1) {
        perror("[ERROR] sigprocmask(SIG_BLOCK) failed");
        return -1;
    }
    signal_table[signum].is_blocked = true;
    printf("[MASK]   Blocked %s (Signals will remain pending in kernel)\n", signal_table[signum].name);
    return 0;
}

int engine_unblock_signal(int signum) {
    if (signum <= 0 || signum >= MAX_SIGNALS) {
        return -1;
    }
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, signum);

    printf("[MASK]   Unblocking %s (Delivering any pending signals)...\n", signal_table[signum].name);
    if (sigprocmask(SIG_UNBLOCK, &mask, NULL) == -1) {
        perror("[ERROR] sigprocmask(SIG_UNBLOCK) failed");
        return -1;
    }
    signal_table[signum].is_blocked = false;
    return 0;
}

int engine_dispatch_pending(void) {
    int processed = 0;
    while (event_queue.tail != event_queue.head) {
        SignalEvent ev = event_queue.events[event_queue.tail];
        ev.timestamp_ms = get_monotonic_ms();
        event_queue.tail = (event_queue.tail + 1) % RING_BUFFER_SIZE;

        int sig = ev.signum;
        if (sig > 0 && sig < MAX_SIGNALS) {
            signal_table[sig].received_count++;
            signal_table[sig].handled_count++;

            printf("\n[DISPATCH] Caught %-24s | Sender PID: %d | Code: %d | Time: %llu ms\n",
                   signal_table[sig].name, ev.sender_pid, ev.si_code, (unsigned long long)ev.timestamp_ms);

            if (signal_table[sig].policy == ACTION_GRACEFUL_SHUTDOWN) {
                printf("[SHUTDOWN] Graceful shutdown triggered by %s. Cleaning up resources...\n",
                       signal_table[sig].name);
                keep_running = 0;
            } else if (sig == SIGHUP) {
                printf("[RELOAD]   Reloading engine configuration tables... Done.\n");
            } else if (sig == SIGUSR1) {
                printf("[HANDLER]  Executing custom diagnostic dump task (SIGUSR1).\n");
            } else if (sig == SIGUSR2) {
                printf("[HANDLER]  Toggling telemetry verbosity mode (SIGUSR2).\n");
            } else if (sig == SIGALRM) {
                printf("[TIMER]    Periodic watchdog timer expired (SIGALRM).\n");
            }
        }
        processed++;
    }
    return processed;
}

void engine_print_status(void) {
    printf("\n================================================================================\n");
    printf("                     OS SIGNAL HANDLING ENGINE - STATUS TABLE                   \n");
    printf("================================================================================\n");
    printf("%-8s | %-25s | %-12s | %-8s | %-10s\n",
           "SIGNUM", "SIGNAL NAME", "POLICY", "BLOCKED", "HANDLED");
    printf("--------------------------------------------------------------------------------\n");

    const char *policy_names[] = {"DEFAULT", "IGNORE", "CUSTOM", "SHUTDOWN"};
    int managed_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGUSR1, SIGUSR2, SIGALRM, SIGCHLD};
    int count = sizeof(managed_signals) / sizeof(managed_signals[0]);

    for (int i = 0; i < count; i++) {
        int sig = managed_signals[i];
        SignalDescriptor *desc = &signal_table[sig];
        printf("%-8d | %-25s | %-12s | %-8s | %-10llu\n",
               desc->signum,
               desc->name,
               policy_names[desc->policy],
               desc->is_blocked ? "YES" : "NO",
               (unsigned long long)desc->handled_count);
    }
    printf("================================================================================\n");
    printf("Queue Dropped Events: %d | Process PID: %d\n\n",
           event_queue.dropped_count, getpid());
}

void engine_send_test_signal(pid_t target_pid, int signum, int payload_val) {
    union sigval value;
    value.sival_int = payload_val;
    if (sigqueue(target_pid, signum, value) == -1) {
        // Fallback to standard kill() if sigqueue is unsupported on platform
        if (kill(target_pid, signum) == -1) {
            perror("[ERROR] Failed to send signal");
        }
    }
}

bool engine_is_running(void) {
    return keep_running == 1;
}

void engine_shutdown(void) {
    keep_running = 0;
}
