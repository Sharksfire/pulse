# Pulse IPC benchmarks (preliminary)

Round-trip latency of a native QNX MsgSend -> MsgReceive -> MsgReply exchange between two processes
on the same node. Preliminary measurements from a virtual machine; **not** a real-time guarantee.

## Conditions
- Date: 2026-12-06 (Methods A and B), 2026-12-07 (CPU placement runs)
- Target: QNX SDP 8.0.0, x86pc, run under QEMU/KVM inside WSL2 (4 vCPUs, 4 GB RAM, `--cpu host`)
- Build: Debug, QCC 12.2.0; 8-byte request and 8-byte reply
- Server and client started over SSH, default priority, no CPU pinning
- Clock: steady_clock (CLOCK_MONOTONIC); host CPU model not recorded
- Percentiles: nearest-rank (median of an even count = lower middle value)

## Method A (v0.3.0-preview): timed region includes TimerTimeout, no warm-up
| Samples | Min us | Median us | P95 us | P99 us | Max us | Mean us |
|---:|---:|---:|---:|---:|---:|---:|
| 1,000 | 1.590 | 2.078 | 40.609 | 54.448 | 128.174 | 9.242 |
| 10,000 | 1.468 | 2.284 | 41.954 | 58.758 | 163.531 | 11.398 |
| 100,000 | 1.434 | 1.963 | 38.613 | 54.320 | 710.987 | 9.216 |

## Method B (branch step-c1-cleanup): MsgSend only, 100 warm-up exchanges
| Samples | Min us | Median us | P95 us | P99 us | Max us | Mean us |
|---:|---:|---:|---:|---:|---:|---:|
| 1,000 | 1.350 | 1.591 | 24.548 | 40.345 | 120.239 | 5.952 |
| 10,000 | 1.297 | 2.118 | 40.614 | 66.673 | 396.667 | 9.244 |
| 100,000 | 1.297 | 2.163 | 40.254 | 65.456 | 843.921 | 9.911 |

## Observations from the first single runs
- Removing TimerTimeout from the timed region did not change the median or P95 materially.
- Median ~2 us but mean ~9 us means a minority of exchanges is much slower than the rest.

## CPU placement experiment (v0.5.0)
5 repetitions x 100,000 samples per configuration, run with `scripts/Run-Benchmark.ps1`.
Raw per-run data and metadata: `results/bench-20261207-082859/` (runs.csv, summary.csv, meta.json).
Pinning uses the QNX `on -C <cpu>` utility. Ranges are min-max across the 5 repetitions.

| Configuration | Median us | P95 us | P99 us (worst run) | Max us (worst run) |
|---|---:|---:|---:|---:|
| Unpinned | 1.638 - 1.812 | 26.196 - 31.590 | 45.407 | 1396.574 |
| Same CPU (server 0, client 0) | 1.260 - 1.268 | 1.284 - 1.611 | 1.696 | 846.616 |
| Different CPUs (server 0, client 1) | 54.750 - 62.665 | 77.743 - 103.365 | 145.828 | 2714.593 |

### Findings
- With both processes on one CPU the tail disappears: P95 was at most 1.61 us in all five runs.
- With the processes on different CPUs every exchange is slow (median 55-63 us).
- Unpinned runs are a mixture of the two cases, which produces the bimodal distribution seen earlier.
- This is consistent with a cross-vCPU wake-up cost inside the VM (an idle vCPU must be woken through the
  hypervisor). That mechanism is inferred, not directly measured, and was not tested on bare metal.
- Maxima close to or above a millisecond occur in every configuration, including pinned, so they come from VM or host
  scheduling rather than from the IPC path. These results say nothing about worst-case (hard real-time) guarantees.
- The runs were taken on a clean working tree at commit f1bf770 (see meta.json).