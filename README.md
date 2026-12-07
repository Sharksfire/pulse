# Pulse 0.3.0 development preview
Overlay this package on the existing Pulse checkout. Keep .git and v0.1.0. No SDK files included. Windows PowerShell: run scripts/Build-Pulse.ps1, Deploy-Pulse.ps1 and Run-Pulse.ps1 with execution policy Bypass scoped to a separate process if needed. Keep QEMU open; Start-QNX is only for when it is stopped. Target defaults to the local VM IP; override with -Target. SSH prompts are intentional.

Native IPC experiment: in a QNX shell run `/tmp/pulse --server` and record the printed PID and channel. In a second QNX shell (or SSH session as the same user) run `/tmp/pulse --client PID CHANNEL 1000 1000` replacing PID and CHANNEL with numbers. Stop the server with Ctrl+C. Use the same account for both processes. Test an invalid PID and invalid count. Results are round-trip timings including timer setup, not hardware guarantees. Percentiles use nearest rank; median is nearest rank. Server uses an explicit channel rather than a name registry. No GUI yet. Configuration is CLI-only; no persistent config or graceful server shutdown yet.

Portable core tests can run on Linux via CMake; native IPC requires QNX. Do not publish QNX SDK or target images. Review original source and licensing before public release.
# Pulse

Pulse measures how long a message round trip takes between two processes on QNX Neutrino. A server and a client talk using the native MsgSend and MsgReply calls, and Pulse records the timings with the two processes placed on different CPUs.

## Why I made it

QNX is built around processes sending messages to each other, and I had never worked with an OS like that. Most of what I've written is web and desktop software, where IPC is hidden inside a library. I wanted to use the real calls directly and see what they cost, so I wrote a small server and client and measured them instead of only reading about it.

Some background: QNX Neutrino is a real-time operating system, used where software has to respond predictably, like cars, medical devices and industrial equipment. It is a microkernel, so drivers, file systems and networking run as normal processes and talk to each other by messages. That is why the speed of message passing matters, and why I measured it.

## How it works

```
client --MsgSend--> server (explicit channel)
client <-MsgReply-- server
```

- The server prints its PID and channel ID when it starts.
- The client connects to that PID and channel, sends messages, and times each round trip with a monotonic clock.
- There is no name registry. The channel is passed on the command line.
- The core logic is in `src/core.cpp` and `include/pulse/core.hpp`, so the portable parts can be unit tested on Linux with CMake.

## Results

Measured in a QNX VM under QEMU, 5 runs per configuration. Times are round trips in microseconds, and the ranges are the min and max across the 5 runs. Percentiles use nearest rank.

| Config | Median | p95 | p99 (worst run) | Max |
|---|---|---|---|---|
| unpinned | 1.6 - 1.7 | 31 - 34 | 56 | 644 |
| same CPU (0,0) | 1.2 - 1.8 | 1.4 - 2.4 | 2.9 | 1445 |
| different CPUs (0,1) | 62 - 69 | 114 - 133 | 217 | 2789 |

Putting the client and server on different CPUs made a round trip about 40x slower in this VM. My guess is the cost of waking an idle virtual CPU through the hypervisor, but I inferred that and did not measure it directly.

Millisecond-scale maximums show up in every configuration, including pinned ones, so they come from VM or host scheduling and not from the IPC path. These results say nothing about hard real-time guarantees, and I have not tested on bare metal.

Raw data is in `results/`. The method and caveats are in `docs/benchmarks.md`. Each run's `meta.json` records the commit and target it used.

## Build and run

You need the QNX SDP and a QNX target (I use a VM under QEMU). The SDK and images are not in this repo. Get them from QNX under their license terms.

Set the SDP environment (`QNX_HOST` and `QNX_TARGET`), then cross-compile with the toolchain file:

```
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-x86_64.cmake
cmake --build build
```

On the QNX target:

```
/tmp/pulse --server
/tmp/pulse --client PID CHANNEL 1000 1000
```

Use the PID and channel the server prints. The argument order is in `src/main.cpp`.

From Windows PowerShell, the scripts in `scripts/` build, deploy and run it: `Build-Pulse.ps1`, `Deploy-Pulse.ps1`, `Run-Pulse.ps1` and `Run-Benchmark.ps1`. Pass your VM address with `-Target`, because the default is a placeholder.

The core tests also build on Linux without QNX:

```
cmake -S . -B build-linux
cmake --build build-linux
ctest --test-dir build-linux
```

## Tested on

A QNX Neutrino x86_64 VM under QEMU on a Windows host.

## What I learned

- **MsgSend blocks.** The client stops at MsgSend until the server calls MsgReply, so a round trip is one synchronous exchange, not two separate messages.
- **A connection needs a channel.** The server creates a channel and the client attaches to it by PID and channel ID. That is why Pulse prints both when the server starts.
- **A monotonic clock is the right clock for timing.** Wall-clock time can jump, for example when it is synced, and that would corrupt a measurement.
- **Averages hide the interesting part.** The median looked great, but p95, p99 and max showed the spikes. For a real-time system the tail matters more than the average.
- **Where the processes run matters a lot.** The same code was about 40x slower with the two processes on different CPUs.
- **A VM can't make real-time promises.** Millisecond outliers appeared even when everything was pinned, so I wrote down what these numbers do not prove.
- **Cross-compiling needs a toolchain file.** I used CMake with `QNX_HOST` and `QNX_TARGET` so one build setup works for the QNX target.
- **Bad input has to be handled.** I tested an invalid PID and an invalid count so the client fails cleanly.

## What's next

- Run the same tests on real hardware to see how much of the cross-CPU cost is the VM.
- Compare message counts and sizes, and look at priority inheritance between client and server.
- Add a graceful server shutdown and a config file.

## License

MIT, see `LICENSE`.