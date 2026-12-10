# Pulse

[![build](https://github.com/Sharksfire/pulse/actions/workflows/ci.yml/badge.svg)](https://github.com/Sharksfire/pulse/actions/workflows/ci.yml)

Pulse measures how long a message round trip takes between two processes on QNX Neutrino. A server and a client talk through the native MsgSend and MsgReply calls, and Pulse times each round trip with the two processes on the same CPU, on different CPUs, and unpinned.

## At a glance

- **What it is:** a small C++17 server and client that time native QNX message passing (MsgSend, MsgReceive, MsgReply), and a set of tests for what happens when things go wrong.
- **What it found**, in a QNX 8.0 VM under QEMU, so these are relative numbers and not real-hardware numbers:
  - A same-CPU round trip had a median of about 1.3 us. Putting the client and server on different CPUs made it about 45x slower (55 - 63 us).
  - A fixed-priority server let a busy lower-priority thread push the mean up about 6x and the max to about 10 ms, while the median and p99 did not move.
  - A 4-thread server gave higher latency per client than a 1-thread server with 2, 4 and 8 clients. I don't know why yet.
  - Six fault cases (missing process, bad channel, killed server, frozen server, malformed messages) all ended with a clear error and no hang. No fixes were needed.
- **Try it:** see Build and run. The core logic has unit tests that run on Linux, and CI runs them on every push.
- **Not shown:** anything about real hardware or hard real-time guarantees. See Limits.

## Why I made it

QNX is built around processes sending messages to each other, and I'd never worked with an OS like that. Most of what I've written is web and desktop software, where IPC is hidden inside a library. I wanted to use the real calls directly and see what they cost, so I wrote a small server and client and measured it instead of just reading about it.

QNX Neutrino is a real-time operating system, used where software has to respond predictably, like in cars, medical devices and industrial equipment. It's a microkernel, so drivers, file systems and networking run as normal processes and talk to each other by messages. That's why message-passing speed matters, and why I measured it.

## How it works

```
client --MsgSend--> server (explicit channel)
client <-MsgReply-- server
```

- The server prints its PID and channel ID when it starts.
- The client connects to that PID and channel, sends messages, and times each round trip with a monotonic clock.
- There's no name registry. The channel is passed on the command line.
- The core logic is in `src/core.cpp` and `include/pulse/core.hpp`, so the portable parts can be unit tested on Linux with CMake.

Each run starts with 100 warm-up exchanges that aren't counted. The timeout is set before the clock starts, so only the MsgSend call itself is timed.

## Results

<!-- Numbers come from results/bench-20261207-082859/summary.csv. Update this table if I rerun the benchmark. -->

![Round-trip latency by configuration](docs/results.svg)

Measured in a QNX VM under QEMU, 5 runs per configuration, 100,000 round trips each. Times are round trips in microseconds, and the ranges are the min and max across the 5 runs. Percentiles use nearest rank.

| Config | Median | p95 | p99 (worst run) | Max |
|---|---|---|---|---|
| unpinned | 1.6 - 1.8 | 26 - 32 | 45 | 1397 |
| same CPU (0,0) | 1.3 | 1.3 - 1.6 | 1.7 | 847 |
| different CPUs (0,1) | 55 - 63 | 78 - 103 | 146 | 2715 |

Putting the client and server on different CPUs made a round trip about 45x slower in this VM. My guess is it's the cost of waking an idle virtual CPU through the hypervisor, but I inferred that and didn't measure it directly.

Maximums close to or above a millisecond show up in every configuration, including pinned ones, so they come from VM or host scheduling, not from the IPC path. These results say nothing about hard real-time guarantees, and I haven't tested on bare metal.

Raw data is in `results/`. The method and caveats are in `docs/benchmarks.md`. Each run's `meta.json` records the commit and target it used.

### Latency distribution

![Latency histogram and cumulative curve, unpinned](docs/latency-unpinned.png)

This is one unpinned run of 100,000 round trips, drawn from the client's `--csv` output by `scripts/plot_latency.py`. The top panel is a histogram with log-spaced buckets, and the bottom panel is the cumulative curve with the median, p95, p99 and max marked.

The distribution is not one peak. There are several separate clusters, from about 1 to 2 us up to about 40 us, plus a thin tail beyond that. A median and a p95 on their own hide that shape. I haven't worked out what causes the clusters, so I'm not claiming a reason.

### Priority experiment

![Latency by scenario for the priority experiment](docs/priority.png)

A server can be created with `_NTO_CHF_FIXED_PRIORITY`, which turns off priority inheritance. I wanted to see what that does to a client when a busy lower-priority thread is on the same CPU. I ran four scenarios, all pinned to CPU 0, with the server at priority 10, a hog at 20 and the client at 30. The hog spins for 9 ms, then sleeps for 1 ms, and repeats. Each scenario is 5 runs of 100,000 round trips, and the chart shows the worst of the 5 runs for each metric.

| Scenario | Median | p99 | Mean | Max |
|---|---|---|---|---|
| baseline | 1.687 us | 2.543 us | 1.844 us | 873 us |
| fixed-no-hog | 1.669 us | 2.356 us | 1.805 us | 828 us |
| hog-inherit | 1.593 us | 2.316 us | 1.707 us | 1000 us |
| hog-fixed-priority | 1.553 us | 2.392 us | 10.613 us | 10309 us |

With the normal server, the hog changed nothing I could measure. With the fixed-priority server, the mean went up about 6x and the max reached about 10 ms. That is consistent with the server sometimes waiting out one of the hog's 9 ms bursts, although I didn't trace individual stuck round trips.

The median and p99 didn't move, because fewer than 1% of round trips got stuck. Only the mean and the max show it. A summary that stopped at the median or p99 would have missed this completely.

This ran in the same VM as everything else, so it shows that the effect exists, not how big it would be on real hardware. I changed one setup, so I can't say how it varies with other priorities or burst lengths. The script is `scripts/Run-Priority.ps1`.

### Server threads and clients

![Latency per client for a 1-thread and a 4-thread server, with 1, 2, 4 and 8 clients](docs/scaling.png)

`--threads N` starts N worker threads that all receive on the same channel, so the server can work on several requests at once. I measured a server with 1 thread and a server with 4 threads, with 1, 2, 4 and 8 clients all running at the same time. Nothing was pinned, and the VM has 4 virtual CPUs. Each combination is 5 runs, each client sends 20,000 round trips, and the chart and table show the worst value across all runs and clients. Times are in microseconds.

| Server threads | Clients | Median | p99 | Mean | Max |
|---|---|---|---|---|---|
| 1 | 1 | 1.441 - 1.832 | 47.151 | 8.85 | 681.996 |
| 1 | 2 | 1.414 - 2.029 | 55.993 | 7.597 | 747.942 |
| 1 | 4 | 5.072 - 5.805 | 83.899 | 14.381 | 752.983 |
| 1 | 8 | 17.999 - 22.399 | 116.499 | 28.625 | 1243.441 |
| 4 | 1 | 1.431 - 1.58 | 41.148 | 6.188 | 806.024 |
| 4 | 2 | 2.324 - 3.014 | 95.68 | 11.346 | 789.622 |
| 4 | 4 | 29.476 - 36.899 | 144.97 | 45.316 | 1073.026 |
| 4 | 8 | 55.224 - 68.797 | 220.392 | 77.698 | 1660.548 |

The median column is the range across runs and clients. The other columns are the worst value.

Latency per client went up with the number of clients in both setups. With 1 client the thread count made no difference. With 2, 4 and 8 clients the 4-thread server had higher latency than the 1-thread server, for example a median of about 30 us against about 5 us with 4 clients. I expected the opposite.

I haven't found the reason. One possible cause is that spreading requests over several threads wakes idle virtual CPUs, which was expensive in the earlier cross-CPU test, but I didn't test that. These numbers are latency per client. I didn't measure total requests per second, so I can't say whether the 4-thread server finishes more work overall. Maximums above a millisecond look like VM scheduling noise again. This is one VM, so it says nothing about real hardware. The script is `scripts/Run-Scaling.ps1` and the chart is drawn by `scripts/plot_scaling.py`.

## Fault handling

The benchmarks only cover the case where everything works. I also wanted to know what the client and server do when something goes wrong, so I tried six situations on the VM with `scripts/Run-Faults.ps1`. For each one it starts a fresh server, runs the situation, and records what the client printed and its exit code. Every case ended with a clear message and no hang, so none of the server or client code needed fixing. The only code I added was the `--malformed` option, so that the bad-message case could be tested at all.

| Situation | What the client printed | Exit code |
|---|---|---|
| PID that doesn't exist | `ConnectAttach: No such process` | 1 |
| Real server, channel that doesn't exist | `ConnectAttach: No such process` | 1 |
| `--count` above the 100000 limit | `Value outside allowed range` | 1 |
| Server killed while clients run back to back | `MsgSend: No such process` for the client that was running, then `ConnectAttach: No such process` for each later one | - |
| Server frozen with SIGSTOP, client timeout 500 ms | `MsgSend: Connection timed out` | 1 |
| Client sends a message that is too short (4 bytes), too long (12 bytes) or has the wrong signature, then a good request | Each bad message refused with EINVAL, then the good request answered | 0 |

What this showed:

- When the server dies, a client that is waiting in MsgSend gets an error straight away instead of hanging.
- A frozen server never replies, so the only thing that stops the client is the timeout it sets before each MsgSend. It stopped after about the 500 ms I gave it. In a separate manual run, once I unfroze the server it answered the leftover request and shut down cleanly.
- The server refuses a malformed message with `MsgError(EINVAL)`, which makes the sender's MsgSend fail with EINVAL. A refused message is not counted: after the test the server reported handling 1 request, the good one.

The results are in `results/faults-20261209-222241`. Its `meta.json` records commit `4f8fb06`, a clean working tree and Pulse 0.9.0.

## Limits

What Pulse does not show:

- Everything ran in one QEMU VM with 4 virtual CPUs on a Windows host. I haven't run it on bare metal or a real board, so the numbers are relative and say nothing about hard real-time guarantees.
- Maximums near or above a millisecond appear in every configuration, including pinned ones, so they look like VM or host scheduling and not the IPC path. I didn't confirm that.
- Several results have a guess next to them that I did not test: why different CPUs were about 45x slower, what causes the clusters in the latency histogram, and why 4 threads were slower than 1.
- I measured latency per client, not total requests per second, so I can't say whether more threads finish more work overall.
- The priority experiment used one set of priorities and one burst length.
- Every message is 8 bytes. I didn't compare message sizes.
- For fault handling, I did not test a client being killed in the middle of a request, or a server that crashes by itself instead of being killed. A wrong PID and a wrong channel give the same message, so the client can't say which one was wrong.

## Build and run

You need the QNX SDP and a QNX target (I use a VM under QEMU). The SDK and images aren't in this repo. Get them from QNX under their license terms.

Set the SDP environment (`QNX_HOST` and `QNX_TARGET`), then cross-compile with the toolchain file:

```
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-x86_64.cmake
cmake --build build
```

On the QNX target:

```
/tmp/pulse --server
/tmp/pulse --client PID CHANNEL --count 1000 --timeout-ms 1000
```

`--server --threads N` (1 to 64, default 1) starts N worker threads that all receive on the same channel.

Use the PID and channel the server prints. `--count` is how many round trips to time (1 to 100000, default 100) and `--timeout-ms` is how long to wait for a reply (1 to 60000, default 1000). Add `--histogram` for a latency histogram, or `--json` or `--csv` for machine-readable output. You can use only one of those three at a time. `/tmp/pulse --help` lists everything. The older form, `--client PID CHANNEL 1000 1000`, still works.

`--client PID CHANNEL --malformed` doesn't measure anything. It sends three bad messages (too short, too long, wrong signature), then one good one. It exits with 0 only if the server refused each bad message with EINVAL and answered the good one.

The histogram uses log-spaced buckets with four buckets per doubling and fixed edges, so two runs can be compared bucket for bucket. Only buckets that have samples are printed.

Stop the server with Ctrl+C or `kill`. It prints `Server stopped`, then how many requests each worker handled, and cleans up its channel.

To draw a plot, save the CSV output and give it to the script. You need Python 3 with matplotlib:

```
/tmp/pulse --client PID CHANNEL --count 100000 --csv > latency.csv
python3 scripts/plot_latency.py latency.csv -o latency.png --title "my run"
```

From Windows PowerShell, the scripts in `scripts/` build, deploy and run it: `Build-Pulse.ps1`, `Deploy-Pulse.ps1`, `Run-Pulse.ps1`, `Run-Benchmark.ps1`, `Run-Priority.ps1`, `Run-Scaling.ps1` and `Run-Faults.ps1`. Pass your VM address with `-Target`, because the default is a placeholder.

The core tests also build on Linux without QNX, and CI runs them on every push:

```
cmake -S . -B build-linux
cmake --build build-linux
ctest --test-dir build-linux
```

## Tested on

<!-- Update this if I change the QNX version or my setup. -->

QNX SDP 8.0, in an x86_64 VM under QEMU on a Windows host. Built with CMake and Ninja. The plot script was run with Python 3 and matplotlib on Ubuntu 24.04 under WSL. The priority experiment sets thread priorities with `pthread_setschedprio`, which works for the unprivileged `qnxuser` account on this image. The multi-threaded server uses pthreads, and wakes its waiting workers at shutdown with `MsgSendPulse`.

## What I learned

- MsgSend blocks. The client waits there until the server calls MsgReply, so a round trip is one synchronous exchange.
- A client needs the server's PID and channel ID to connect, which is why the server prints both when it starts.
- I time with a monotonic clock because wall-clock time can jump and would throw off a measurement.
- The median looked great, but p95, p99 and max showed the spikes. For real-time work the tail matters more than the average.
- A histogram shows more than percentiles do. On a log time axis the unpinned run has several separate clusters, which a single median or p95 can't show.
- Moving the client and server to different CPUs made the same code about 45x slower.
- I saw outliers close to a millisecond even when everything was pinned, so a VM can't back up real-time claims. I wrote down what these numbers don't prove.
- Cross-compiling for QNX needed a CMake toolchain file that reads `QNX_HOST` and `QNX_TARGET`.
- A signal makes a blocked MsgReceive return with EINTR, so that's how a waiting server notices Ctrl+C and can shut down cleanly.
- With a fixed-priority server, a higher-priority client can get stuck behind a lower-priority thread that is hogging the CPU. The median and p99 didn't change, and the mean and max did.
- Setting thread priorities on QNX uses `pthread_setschedprio`, and these calls return an error number instead of setting `errno`.
- Several threads can call MsgReceive on the same channel, and QNX shares the messages between them. In a test with 4 clients, 4 workers each handled about a quarter of 80,400 requests, and none were lost.
- A signal only reaches one thread, so it can't wake every worker that is waiting in MsgReceive. The server blocks the signals, waits for them in the main thread, then sends one pulse to wake each worker.
- More server threads did not make each client faster here. With 4 clients the median was about 5 us with 1 thread and about 30 us with 4. I don't know why yet.
- A server can refuse a message with MsgError, which makes the sender's MsgSend fail with that error code and no reply. I used EINVAL for malformed messages, and the server doesn't count them as handled.
- A client can't tell a dead server from a frozen one until it times out. When the server is killed MsgSend fails at once, but a frozen server only ends the wait through the timeout the client sets before each MsgSend.
- A test script can pass for the wrong reason. My first fault run was done before I had committed anything, so its `meta.json` said the working tree was dirty and the version was 0.8.0. I committed, bumped the version and reran it, so the saved results match the code they came from.

## What's next

<!-- Remove things from this list when they're done. -->

- Run the same tests on real hardware to see how much of the cross-CPU cost is the VM.
- Measure total requests per second, not just latency per client, to see whether the extra threads help overall.
- Pin the server threads and clients to chosen CPUs to test my guess about why more threads were slower.
- Compare message sizes.
- Make the client say whether the PID or the channel was wrong.
- Test a client being killed in the middle of a request.
- Add a config file.

## License

MIT, see `LICENSE`.