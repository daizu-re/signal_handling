#include "signal_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>

static void run_automated_demo(void) {
    printf("\n>>> STARTING AUTOMATED OS SIGNAL ENGINE DEMONSTRATION <<<\n");
    pid_t my_pid = getpid();
    printf("[INFO] Main Engine Process PID: %d\n\n", my_pid);

    // 1. Register policies
    engine_register_signal(SIGUSR1, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGUSR2, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGHUP,  ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGALRM, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGINT,  ACTION_GRACEFUL_SHUTDOWN);
    engine_register_signal(SIGTERM, ACTION_GRACEFUL_SHUTDOWN);

    // 2. Test immediate signal delivery via IPC (fork child sending signals to parent)
    printf("\n--- Phase 1: Inter-Process Signal Delivery (Child -> Parent) ---\n");
    pid_t child = fork();
    if (child == 0) {
        usleep(100000);
        kill(my_pid, SIGUSR1);
        usleep(100000);
        kill(my_pid, SIGHUP);
        _exit(0);
    } else if (child > 0) {
        usleep(300000);
        engine_dispatch_pending();
        waitpid(child, NULL, 0);
    }

    // 3. Test Signal Masking (Critical Section Protection)
    printf("\n--- Phase 2: Signal Masking & Deferred Delivery (Critical Section) ---\n");
    engine_block_signal(SIGUSR2);
    printf("[WORK] Entering critical section. Sending SIGUSR2 while blocked...\n");
    kill(my_pid, SIGUSR2);
    usleep(100000);
    int dispatched = engine_dispatch_pending();
    printf("[WORK] Events dispatched during critical section: %d (Expected: 0)\n", dispatched);

    printf("[WORK] Exiting critical section...\n");
    engine_unblock_signal(SIGUSR2);
    usleep(50000);
    engine_dispatch_pending();

    // 4. Test Kernel Timer Alarm (SIGALRM)
    printf("\n--- Phase 3: Kernel Interval Timer (SIGALRM) ---\n");
    printf("[TIMER] Scheduling alarm(1) second...\n");
    alarm(1);
    sleep(2);
    engine_dispatch_pending();

    // 5. Display final telemetry table
    engine_print_status();
    printf(">>> AUTOMATED DEMONSTRATION COMPLETE <<<\n\n");
}

static void print_menu(void) {
    printf("\n--- Signal Handling Engine Interactive Console (PID: %d) ---\n", getpid());
    printf("1. Run Automated OS Signal Demo (IPC, Masking, Timer)\n");
    printf("2. Send SIGUSR1 (Diagnostic Dump)\n");
    printf("3. Send SIGUSR2 (Toggle Telemetry)\n");
    printf("4. Send SIGHUP  (Reload Config)\n");
    printf("5. Block SIGUSR1 (Enter Critical Section)\n");
    printf("6. Unblock SIGUSR1 (Exit Critical Section)\n");
    printf("7. Trigger SIGALRM in 1 second\n");
    printf("8. View Signal Status & Telemetry Table\n");
    printf("9. Trigger SIGINT (Graceful Shutdown)\n");
    printf("0. Exit\n");
    printf("Select option: ");
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    if (engine_init() != 0) {
        return EXIT_FAILURE;
    }

    // Support non-interactive mode via CLI flag
    if (argc > 1 && argv[1][0] == '-' && argv[1][1] == 'd') {
        run_automated_demo();
        return EXIT_SUCCESS;
    }

    engine_register_signal(SIGUSR1, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGUSR2, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGHUP,  ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGALRM, ACTION_CUSTOM_HANDLER);
    engine_register_signal(SIGINT,  ACTION_GRACEFUL_SHUTDOWN);
    engine_register_signal(SIGTERM, ACTION_GRACEFUL_SHUTDOWN);

    int choice = -1;
    while (engine_is_running()) {
        engine_dispatch_pending();
        print_menu();
        if (scanf("%d", &choice) != 1) {
            // Clear invalid input or handle EINTR from signal interruption
            clearerr(stdin);
            int c;
            while ((c = getchar()) != '\n' && c != EOF);
            engine_dispatch_pending();
            continue;
        }

        switch (choice) {
            case 1: run_automated_demo(); break;
            case 2: kill(getpid(), SIGUSR1); break;
            case 3: kill(getpid(), SIGUSR2); break;
            case 4: kill(getpid(), SIGHUP); break;
            case 5: engine_block_signal(SIGUSR1); break;
            case 6: engine_unblock_signal(SIGUSR1); break;
            case 7: printf("[TIMER] Alarm set for 1s...\n"); alarm(1); sleep(2); break;
            case 8: engine_print_status(); break;
            case 9: kill(getpid(), SIGINT); break;
            case 0: engine_shutdown(); break;
            default: printf("[WARN] Invalid choice.\n"); break;
        }
        usleep(50000);
        engine_dispatch_pending();
    }

    engine_print_status();
    printf("Engine terminated cleanly.\n");
    return EXIT_SUCCESS;
}
