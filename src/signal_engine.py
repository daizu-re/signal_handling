#!/usr/bin/env python3
"""
Cross-Platform OS Signal Handling Engine (Python Implementation)
--------------------------------------------------------------
Works natively on Windows, Linux, and macOS in VS Code.
Implements:
- Signal Vector Table & Policy Management (DEFAULT, IGNORE, CUSTOM, SHUTDOWN)
- Async-Safe Event Queue (Deferred Execution Pattern)
- Critical Section Signal Masking (Simulated Kernel Pending Bitmask)
- Inter-Process / Multi-threaded Signal Dispatching
- Real OS Signal Integration (SIGINT, SIGTERM, SIGABRT, SIGUSR1/SIGBREAK)
"""

import os
import sys
import time
import signal
import threading
from enum import Enum
from collections import deque
from dataclasses import dataclass
from typing import Dict, Set, Optional


class SignalPolicy(Enum):
    DEFAULT = "DEFAULT"
    IGNORE = "IGNORE"
    CUSTOM = "CUSTOM"
    GRACEFUL_SHUTDOWN = "SHUTDOWN"


@dataclass
class SignalEvent:
    signum: int
    name: str
    sender_pid: int
    timestamp_ms: float
    deferred: bool = False


class SignalHandlingEngine:
    def __init__(self, max_queue_size: int = 64):
        self.pid = os.getpid()
        self.running = True
        self._lock = threading.Lock()
        self._event_queue: deque[SignalEvent] = deque(maxlen=max_queue_size)
        self._dropped_events = 0

        # Signal Masking (Critical Section support)
        self._blocked_signals: Set[int] = set()
        self._pending_masked_signals: deque[SignalEvent] = deque()

        # Register supported cross-platform signals
        self.supported_signals: Dict[int, str] = {
            signal.SIGINT: "SIGINT (Interrupt)",
            signal.SIGTERM: "SIGTERM (Terminate)",
        }
        if hasattr(signal, "SIGHUP"):
            self.supported_signals[signal.SIGHUP] = "SIGHUP (Hangup / Reload)"
        if hasattr(signal, "SIGUSR1"):
            self.supported_signals[signal.SIGUSR1] = "SIGUSR1 (User Defined 1)"
            self.supported_signals[signal.SIGUSR2] = "SIGUSR2 (User Defined 2)"
        else:
            # Windows equivalents for user signals
            self.supported_signals[signal.SIGBREAK] = "SIGBREAK (Ctrl-Break / User 1)"
            self.supported_signals[signal.SIGILL] = "SIGILL (Simulated User 2)"

        self.policies: Dict[int, SignalPolicy] = {
            sig: SignalPolicy.DEFAULT for sig in self.supported_signals
        }
        self.stats: Dict[int, Dict[str, int]] = {
            sig: {"received": 0, "handled": 0} for sig in self.supported_signals
        }

    def register_signal(self, signum: int, policy: SignalPolicy) -> bool:
        if signum not in self.supported_signals:
            print(f"[ERROR] Signal {signum} not supported on this OS.")
            return False

        self.policies[signum] = policy
        try:
            if policy == SignalPolicy.DEFAULT:
                signal.signal(signum, signal.SIG_DFL)
            elif policy == SignalPolicy.IGNORE:
                signal.signal(signum, signal.SIG_IGN)
            else:
                signal.signal(signum, self._os_trap_handler)
        except (ValueError, OSError):
            # Fallback for simulated signals
            pass

        print(f"[ENGINE] Registered {self.supported_signals[signum]:<30} -> Policy: {policy.value}")
        return True

    def _os_trap_handler(self, signum: int, frame) -> None:
        """Low-level trap handler: enqueues event safely without heavy I/O."""
        self.enqueue_signal(signum, sender_pid=self.pid)

    def enqueue_signal(self, signum: int, sender_pid: Optional[int] = None) -> None:
        if signum not in self.supported_signals:
            return

        policy = self.policies.get(signum, SignalPolicy.DEFAULT)
        if policy == SignalPolicy.IGNORE:
            return

        event = SignalEvent(
            signum=signum,
            name=self.supported_signals[signum],
            sender_pid=sender_pid or self.pid,
            timestamp_ms=round(time.monotonic() * 1000, 2),
        )

        with self._lock:
            self.stats[signum]["received"] += 1
            if signum in self._blocked_signals:
                event.deferred = True
                self._pending_masked_signals.append(event)
                return

            if len(self._event_queue) == self._event_queue.maxlen:
                self._dropped_events += 1
            else:
                self._event_queue.append(event)

    def block_signal(self, signum: int) -> None:
        with self._lock:
            self._blocked_signals.add(signum)
        name = self.supported_signals.get(signum, str(signum))
        print(f"[MASK]   Blocked {name} (Incoming signals held in pending bitmask)")

    def unblock_signal(self, signum: int) -> None:
        name = self.supported_signals.get(signum, str(signum))
        print(f"[MASK]   Unblocking {name} (Flushing pending kernel signals)...")
        with self._lock:
            self._blocked_signals.discard(signum)
            remaining = deque()
            while self._pending_masked_signals:
                ev = self._pending_masked_signals.popleft()
                if ev.signum == signum:
                    self._event_queue.append(ev)
                else:
                    remaining.append(ev)
            self._pending_masked_signals = remaining

    def dispatch_pending(self) -> int:
        processed = 0
        while True:
            with self._lock:
                if not self._event_queue:
                    break
                ev = self._event_queue.popleft()

            self.stats[ev.signum]["handled"] += 1
            policy = self.policies[ev.signum]
            deferred_tag = " [DEFERRED FROM MASK]" if ev.deferred else ""

            print(
                f"\n[DISPATCH] Caught {ev.name:<28} | Sender PID: {ev.sender_pid} "
                f"| Time: {ev.timestamp_ms} ms{deferred_tag}"
            )

            if policy == SignalPolicy.GRACEFUL_SHUTDOWN:
                print(f"[SHUTDOWN] Graceful shutdown initiated by {ev.name}. Releasing locks...")
                self.running = False
            elif ev.signum in (getattr(signal, "SIGUSR1", -1), getattr(signal, "SIGBREAK", -1)):
                print("[HANDLER]  Executed custom diagnostic memory & thread dump.")
            elif ev.signum in (getattr(signal, "SIGUSR2", -1), getattr(signal, "SIGILL", -1)):
                print("[HANDLER]  Toggled kernel scheduler telemetry tracing.")
            elif ev.signum == getattr(signal, "SIGHUP", -1):
                print("[RELOAD]   Reloaded engine configuration table.")

            processed += 1
        return processed

    def print_status(self) -> None:
        print("\n" + "=" * 86)
        print("                 OS SIGNAL HANDLING ENGINE - KERNEL VECTOR TABLE")
        print("=" * 86)
        print(f"{'SIGNUM':<8} | {'SIGNAL NAME':<30} | {'POLICY':<10} | {'BLOCKED':<8} | {'HANDLED':<8}")
        print("-" * 86)
        for sig, name in self.supported_signals.items():
            pol = self.policies[sig].value
            blk = "YES" if sig in self._blocked_signals else "NO"
            hnd = self.stats[sig]["handled"]
            print(f"{int(sig):<8} | {name:<30} | {pol:<10} | {blk:<8} | {hnd:<8}")
        print("=" * 86)
        print(f"Dropped Events: {self._dropped_events} | Active Process PID: {self.pid}\n")


def run_automated_demo(engine: SignalHandlingEngine) -> None:
    print("\n>>> STARTING AUTOMATED OS SIGNAL ENGINE DEMONSTRATION <<<")
    usr1 = getattr(signal, "SIGUSR1", getattr(signal, "SIGBREAK", signal.SIGINT))
    usr2 = getattr(signal, "SIGUSR2", getattr(signal, "SIGILL", signal.SIGTERM))

    engine.register_signal(usr1, SignalPolicy.CUSTOM)
    engine.register_signal(usr2, SignalPolicy.CUSTOM)
    engine.register_signal(signal.SIGINT, SignalPolicy.GRACEFUL_SHUTDOWN)
    engine.register_signal(signal.SIGTERM, SignalPolicy.GRACEFUL_SHUTDOWN)

    print("\n--- Phase 1: Asynchronous Signal Trap & Dispatch ---")
    os.kill(engine.pid, usr1)
    time.sleep(0.1)
    engine.dispatch_pending()

    print("\n--- Phase 2: Critical Section Masking & Deferred Delivery ---")
    engine.block_signal(usr2)
    print("[WORK] Entering critical section; raising signal while masked...")
    engine.enqueue_signal(usr2, sender_pid=engine.pid)
    count = engine.dispatch_pending()
    print(f"[WORK] Dispatched during critical section: {count} (Expected: 0)")

    print("[WORK] Exiting critical section...")
    engine.unblock_signal(usr2)
    engine.dispatch_pending()

    print("\n--- Phase 3: Signal Ignore Policy (SIG_IGN) ---")
    engine.register_signal(usr1, SignalPolicy.IGNORE)
    os.kill(engine.pid, usr1)
    count = engine.dispatch_pending()
    print(f"[INFO] Dispatched ignored signal count: {count} (Expected: 0)")
    engine.register_signal(usr1, SignalPolicy.CUSTOM)

    engine.print_status()
    print(">>> AUTOMATED DEMONSTRATION COMPLETE <<<\n")


def main() -> None:
    engine = SignalHandlingEngine()
    if "--demo" in sys.argv:
        run_automated_demo(engine)
        return

    usr1 = getattr(signal, "SIGUSR1", getattr(signal, "SIGBREAK", signal.SIGINT))
    usr2 = getattr(signal, "SIGUSR2", getattr(signal, "SIGILL", signal.SIGTERM))

    engine.register_signal(usr1, SignalPolicy.CUSTOM)
    engine.register_signal(usr2, SignalPolicy.CUSTOM)
    engine.register_signal(signal.SIGINT, SignalPolicy.GRACEFUL_SHUTDOWN)
    engine.register_signal(signal.SIGTERM, SignalPolicy.GRACEFUL_SHUTDOWN)

    while engine.running:
        engine.dispatch_pending()
        print(f"\n--- OS Signal Handling Engine (PID: {engine.pid}) ---")
        print("1. Run Automated OS Signal Demo")
        print("2. Raise User Signal 1 (Diagnostic Dump)")
        print("3. Raise User Signal 2 (Toggle Telemetry)")
        print("4. Block User Signal 1 (Enter Critical Section)")
        print("5. Unblock User Signal 1 (Exit Critical Section)")
        print("6. View Signal Vector & Telemetry Table")
        print("7. Raise SIGINT (Graceful Shutdown)")
        print("0. Exit")

        try:
            choice = input("Select option: ").strip()
        except (EOFError, KeyboardInterrupt):
            engine.enqueue_signal(signal.SIGINT)
            engine.dispatch_pending()
            break

        if choice == "1":
            run_automated_demo(engine)
        elif choice == "2":
            os.kill(engine.pid, usr1)
        elif choice == "3":
            engine.enqueue_signal(usr2)
        elif choice == "4":
            engine.block_signal(usr1)
        elif choice == "5":
            engine.unblock_signal(usr1)
        elif choice == "6":
            engine.print_status()
        elif choice == "7":
            os.kill(engine.pid, signal.SIGINT)
        elif choice == "0":
            engine.running = False
        else:
            print("[WARN] Invalid option.")

        time.sleep(0.05)
        engine.dispatch_pending()

    engine.print_status()
    print("Engine terminated cleanly.")


if __name__ == "__main__":
    main()
