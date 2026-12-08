# OS Signal Handling Engine

A complete Operating Systems project demonstrating **asynchronous signal handling, kernel signal vector tables, critical section signal masking (`sigprocmask`), async-signal-safe ring buffers, and inter-process signaling (`kill`/`sigqueue`)**.

Includes both:
1. **Systems C Implementation (`src/signal_engine.c`, `src/main.c`)** — Uses POSIX `sigaction`, `SA_SIGINFO`, `sigprocmask`, `fork()`, and `alarm()` for Linux, macOS, and Windows (WSL/MinGW).
2. **Cross-Platform Python Implementation (`src/signal_engine.py`)** — Runs out-of-the-box on **Windows, macOS, and Linux** inside VS Code with zero C compiler setup required.

---

## Core OS Concepts Implemented
- **Signal Vector & Policy Table**: Dynamically maps signals (`SIGINT`, `SIGTERM`, `SIGHUP`, `SIGUSR1`, `SIGUSR2`, `SIGALRM`) to policies (`DEFAULT`, `IGNORE`, `CUSTOM_HANDLER`, `GRACEFUL_SHUTDOWN`).
- **Async-Signal-Safe Deferred Execution**: Hardware/kernel signal handlers only write `siginfo_t` metadata into a lock-free ring buffer (`volatile sig_atomic_t`) to prevent deadlocks and non-reentrant function hazards (`printf`/`malloc` inside signal handlers).
- **Critical Section Protection (Signal Masking)**: Blocks specified signals using `sigprocmask(SIG_BLOCK, ...)` during critical operations so signals remain pending in the kernel until `SIG_UNBLOCK` is called.
- **IPC Signal Delivery**: Demonstrates parent-child process signaling via `fork()` and `kill()`.

---

## How to Run in VS Code

1. **Extract the ZIP file** and open the `signal_handling_engine` folder in **VS Code** (`File -> Open Folder...`).
2. Open the VS Code integrated terminal (`Ctrl + ~` or `Terminal -> New Terminal`).

### Option A: Run the C Version (Linux / macOS / WSL / MinGW)
```bash
make
./signal_engine
```
*(Or pass `-d` to run the automated demo immediately: `./signal_engine -d`)*

### Option B: Run the Python Version (Works on Windows, macOS, Linux)
```bash
python src/signal_engine.py
```
*(Or pass `--demo` for the automated demo: `python src/signal_engine.py --demo`)*

### Option C: One-Click Run via VS Code Debugger (`F5`)
- Press **`F5`** in VS Code and choose either:
  - **Run/Debug Python Signal Engine (Windows/macOS/Linux)**
  - **Run/Debug C Signal Engine (Linux/macOS/WSL)**
