# Pulse

[![build](https://github.com/Sharksfire/pulse/actions/workflows/ci.yml/badge.svg)](https://github.com/Sharksfire/pulse/actions/workflows/ci.yml)

Pulse measures how long a message round trip takes between two processes on QNX Neutrino. A server and a client talk through the native MsgSend and MsgReply calls, and Pulse times each round trip with the two processes on the same CPU, on different CPUs, and unpinned.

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

Use the PID and channel the server prints. `--count` is how many round trips to time (1 to 100000, default 100) and `--timeout-ms` is how long to wait for a reply (1 to 60000, default 1000). Add `--histogram` for a latency histogram, or `--json` or `--csv` for machine-readable output. You can use only one of those three at a time. `/tmp/pulse --help` lists everything. The older form, `--client PID CHANNEL 1000 1000`, still works.

The histogram uses log-spaced buckets with four buckets per doubling and fixed edges, so two runs can be compared bucket for bucket. Only buckets that have samples are printed.

Stop the server with Ctrl+C or `kill`. It prints `Server stopped` and cleans up its channel.

To draw a plot, save the CSV output and give it to the script. You need Python 3 with matplotlib:

```
/tmp/pulse --client PID CHANNEL --count 100000 --csv > latency.csv
python3 scripts/plot_latency.py latency.csv -o latency.png --title "my run"
```

From Windows PowerShell, the scripts in `scripts/` build, deploy and run it: `Build-Pulse.ps1`, `Deploy-Pulse.ps1`, `Run-Pulse.ps1` and `Run-Benchmark.ps1`. Pass your VM address with `-Target`, because the default is a placeholder.

The core tests also build on Linux without QNX, and CI runs them on every push:

```
cmake -S . -B build-linux
cmake --build build-linux
ctest --test-dir build-linux
```

## Tested on

<!-- Update this if I change the QNX version or my setup. -->

QNX SDP 8.0, in an x86_64 VM under QEMU on a Windows host. Built with CMake and Ninja. The plot script was run with Python 3 and matplotlib on Ubuntu 24.04 under WSL. The priority experiment sets thread priorities with `pthread_setschedprio`, which works for the unprivileged `qnxuser` account on this image.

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

## What's next

<!-- Remove things from this list when they're done. -->

- Run the same tests on real hardware to see how much of the cross-CPU cost is the VM.
- Compare message counts and sizes, and look at priority inheritance between client and server.
- Add a config file.
- Compare message counts and sizes.
- Make the server multi-threaded and measure it with several clients at once.

## License

MIT, see `LICENSE`.