*This project has been created as part of the 42 curriculum by hgoda.*

# Codexion

## Description

Codexion is a C simulation of coders sharing USB dongles around a circular table. Each coder runs in a POSIX thread and repeatedly compiles, debugs, and refactors. Compiling requires both adjacent dongles; debugging and refactoring require neither. Released dongles must cool down before reuse.

The project explores shared memory, resource ownership, synchronization, and request scheduling. A separate monitor detects burnout. The simulation stops when a coder burns out or every coder completes the required number of compiles. These actions simulate elapsed time; they do not invoke a compiler or process source files.

## Instructions

### Build

Use a POSIX environment with a C compiler, Make, and pthread support. Development and the recorded validation were performed on macOS. No additional library or installation step is required; Libft is not used.

```sh
make
```

The Makefile uses `cc -Wall -Wextra -Werror -pthread` and tracks header dependencies. Available targets are `all`, `clean`, `fclean`, and `re`.

### Run

All eight positional arguments are mandatory:

```text
./codexion number_of_coders time_to_burnout time_to_compile time_to_debug time_to_refactor number_of_compiles_required dongle_cooldown scheduler
```

| Argument | Meaning |
|---|---|
| `number_of_coders` | Number of coders and dongles; at least 1 |
| `time_to_burnout` | Maximum interval from simulation start or the coder's last compile start to their next compile start |
| `time_to_compile` | Compile duration while holding both dongles |
| `time_to_debug` | Debug duration after compiling |
| `time_to_refactor` | Refactor duration before the next request |
| `number_of_compiles_required` | Completed compiles required from every coder |
| `dongle_cooldown` | Minimum unavailable time after a dongle is released |
| `scheduler` | Exactly `fifo` or `edf` |

All durations are in milliseconds. Numeric arguments must be decimal digits in the range `0` to `INT_MAX`, except the coder count must be positive. Signs, whitespace, fractional values, empty values, and leading zeros other than the single digit `0` are rejected. Accepted counts remain subject to available memory and OS thread limits.

Invalid arguments produce a common diagnostic and usage information on standard error:

```text
Error: invalid arguments.
Usage: ./codexion number_of_coders time_to_burnout time_to_compile time_to_debug time_to_refactor number_of_compiles_required dongle_cooldown scheduler
Numbers: 0 to 2147483647, coders must be at least 1.
Use digits only, with no leading zeros or signs.
Scheduler: fifo or edf.
```

The program exits with status `1` without starting the simulation. The message does not distinguish the argument or the specific reason for rejection.

Configuration values and action durations are stored as `int`. Integer millisecond timestamps and burnout deadlines use `long long`; request sequence numbers use `unsigned long long`. Exact wait deadlines use `struct timespec`.

Zero durations are accepted. A required compile count of `0` produces a successful, silent exit after validating every argument, without creating threads. A single coder is accepted but cannot obtain two distinct dongles, so burns out when the deadline is exceeded.

Examples:

```sh
./codexion 5 1000 20 10 10 5 5 edf
./codexion 4 1000 20 10 10 5 5 fifo
./codexion 1 30 5 5 5 1 0 edf
./codexion 5 1000 20 10 10 0 5 edf
```

The program writes state changes to standard output:

```text
timestamp_in_ms X has taken a dongle
timestamp_in_ms X is compiling
timestamp_in_ms X is debugging
timestamp_in_ms X is refactoring
timestamp_in_ms X burned out
```

Timestamps are elapsed integer milliseconds and coder IDs are `1` through `N`. Each successful acquisition prints two dongle messages. Log ordering between different coders depends on execution timing.

Completing the quota or detecting burnout is a normal simulation termination with exit status `0`. Invalid arguments and detected initialization or runtime errors produce a diagnostic on standard error and exit status `1`. A coder who reaches their own quota continues participating until the whole simulation stops. Debugging and refactoring after the final required compile are not required for global completion.

## Blocking cases handled

### Deadlock prevention and Coffman's conditions

The four Coffman conditions are mutual exclusion, hold and wait, no preemption, and circular wait. Dongles remain exclusive resources, and ownership is relinquished through release rather than taken away during a compile. A coder is granted both adjacent dongles together or neither. A coder never keeps one dongle while waiting for the other.

For state access, the lock order is the simulation mutex, dongle mutexes in ascending dongle ID order, then the log mutex when needed. Dongle mutexes are released in reverse order before waiting on a condition variable. This ordering prevents a circular lock dependency. Mutex ownership is separate from dongle ownership: a compile retains the dongles through their `holder_id` fields without keeping the dongle mutexes locked for the entire action.

### Arbitration and starvation prevention

Each dongle has a request heap of capacity two, corresponding to its two adjacent coders. Each coder owns one request object referenced by both adjacent heaps.

- **FIFO:** earlier arrival number first, then lower coder ID.
- **EDF:** earlier burnout deadline first, then earlier arrival number, then lower coder ID. Before the first compile, the deadline is based on simulation start.

A grant requires the coder's request to be first in both heaps. A later request cannot bypass an earlier one on either dongle. The first requests are registered in odd-ID order followed by even-ID order; second requests wait until every initial request has been registered. Subsequent registration follows actual request arrival.

The EDF requirement is continued progress when parameters are feasible. The implementation combines deadline priority, initial request ordering, and targeted wakeups to address starvation and avoid unnecessary contention. The latest validation completed all 270 EDF runs, including the previously failing large populations. This is finite validation, not a proof for every parameter set or OS execution order. Infeasible workloads can still burn out.

### Cooldown and burnout detection

Cooldown deadlines are stored as `struct timespec`. Acquisition compares the exact current time against the later of the two dongles' deadlines. Waiting uses the same absolute deadline, avoiding the early reuse caused by rounding a release time down to integer milliseconds.

The monitor checks the earliest burnout deadline and sleeps until it must check again. Compile admission also checks the deadline under the simulation mutex before replacing the previous start time. Equality is accepted: a coder burns out when the current integer millisecond is strictly greater than the deadline. The monitor therefore waits until deadline plus 1 ms.

Action waits use absolute deadlines and recheck after notifications. `CLOCK_REALTIME` matches the default condition-variable clock; `gettimeofday` supplies the simulation start time. The implementation targets the required 10 ms burnout reporting precision. OS scheduling, clock adjustments, and output load affect actual timing; recorded measurements and their limits are documented below.

### Logging and shutdown

All simulation logs use `printf` under the log mutex while the simulation mutex keeps state checks and output consistent. The monitor records burnout and stops the simulation before releasing the simulation mutex, preventing later ordinary state messages.

Global stop wakes every waiting channel. Threads cancel pending requests and release held dongles, and the main thread joins created threads before destroying synchronization objects and freeing arrays. Partial initialization tracks successful resources so cleanup destroys only initialized objects.

## Thread synchronization mechanisms

There are `N` coder threads and one monitor thread in addition to the main thread. There is no separate scheduler thread: coders check request priority while holding the shared locks.

| Primitive | Responsibility |
|---|---|
| `sim->mutex` | Shared start/stop/error state, coder state and progress, deadlines, request numbering, and compound resource operations |
| Each dongle's `mutex` | Holder, cooldown deadline, and request heap; accessed under the simulation mutex as well |
| `sim->log_mutex` | Serialization of complete log messages |
| `sim->condition` | Simulation start/stop, action-duration waits, monitor deadlines, and waiting for global stop |
| `sim->initial_condition` | Initial request registration order and completion barrier |
| Each coder's `resource_condition` | That coder's dongle availability and cooldown waits |

Every condition wait uses `sim->mutex`. There is no custom event primitive. Condition waits release that mutex while sleeping and reacquire it before returning; predicates are checked in loops because a notification does not guarantee that resources are available.

For example, if coder 3 releases both dongles in a five-coder ring, only coders 2 and 4 receive a resource `signal`. They recheck both queue priorities, both holders, and both cooldowns under the same mutex. One coder cannot pass a check while another changes the checked state. With two coders, the same neighbor is signaled only once.

The monitor reads deadlines under that mutex, and coders update compile start times under it. A compile start extends its deadline, so the monitor may safely wake at the previously calculated earlier deadline and recalculate. Initial registration uses its own broadcasts; global stop broadcasts to the shared channels and all initialized coder resource channels. Conditions are initialized before thread creation and destroyed after joins.

## Validation and project documentation

Build and run the simulation with `make`; Python is needed only for the optional development checks. Sanitizer checks also require compiler/runtime support for AddressSanitizer, UndefinedBehaviorSanitizer, or ThreadSanitizer.

```sh
python3 tests/neighbor_condition_check.py
python3 tests/boundary_check.py --repetitions 1
python3 tests/concurrency_check.py --repetitions 1
python3 tests/edf_progress_check.py
python3 tests/time_check.py --repetitions 3
```

These checks write artifacts under `/tmp`. Run timing suites sequentially rather than alongside other tests. Some earlier comparison scripts target the source layout before the notification change; use the current commands in the [validation report](docs/neighbor-notification-validation.md).

The application sources pass Norminette 3.3.60. Regression validation after the refactor completed 160 EDF runs, 32 FIFO/EDF ordering checks, 50 ThreadSanitizer whole-program runs, 30 lock-order audits, and 86 injected-failure runs. Learning comments moved outside function bodies during the Norm refactor were later removed at the author's request; their original text remains archived in the documentation.

Timing remains an open validation item. After the refactor, detailed instrumentation measured a maximum `printf` completion delay of 10.050 ms, exceeding a strict 10 ms threshold in 34 of 54 intentional burnouts. Minimal observation measured a maximum receipt delay of 11.471 ms. An alternating comparison reproduced similar delays in both the pre-refactor and current implementations. Receipt and output completion measurements differ; these finite observations do not establish a timing guarantee. See the [Norm refactor report](docs/norm-validation.md) for conditions and results.

See the [documentation index](docs/README.md) for requirements, design decisions, validation reports, and remaining work. The development notes are primarily in Japanese. The application source and header files pass Norminette 3.3.60 (`norminette src includes`). See the [Norm refactor report](docs/norm-validation.md) for the source split and regression results. Development-only test/trial files still need a submission decision, and final submission checks remain separate.

## Resources

- [Apple: pthread_create manual](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_create.3.html) — thread creation and routine execution.
- [Apple: pthread_mutex_lock manual](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_mutex_lock.3.html) — mutex locking.
- [Apple: pthread_cond_wait manual](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_cond_wait.3.html) — condition waiting with a mutex.
- [Operating Systems: Three Easy Pieces](https://pages.cs.wisc.edu/~remzi/OSTEP/) — concurrency chapters on threads, locks, and condition variables.
- [OSTEP: Common Concurrency Problems](https://pages.cs.wisc.edu/~remzi/OSTEP/threads-deadlock.pdf) — deadlock conditions and prevention.

### AI use

OpenAI ChatGPT/Codex was used throughout development for explanations of processes, threads, memory, mutexes, and condition variables; discussion of data ownership, scheduling, timing, and shutdown; and assistance writing and revising C code across argument parsing, initialization, thread lifecycle, actions, dongle access, request heaps, monitoring, and logging.

It also assisted with test harnesses, sanitizer and failure-injection checks, contention and timing experiments, interpreting results, extracting and translating the assignment, and writing design notes and this README. Design choices were discussed with the author and changes were reviewed incrementally. Remaining code-understanding and submission checks are tracked in the development task list; AI assistance does not replace that review.
