# Pulse IPC benchmarks (preliminary)

Round-trip latency of a native QNX MsgSend -> MsgReceive -> MsgReply exchange between two processes
on the same node. Preliminary measurements from a virtual machine; **not** a real-time guarantee.

## Conditions
- Date: 2026-12-06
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

## Observations (not yet explained)
- Removing TimerTimeout from the timed region did not change the median or P95 materially.
- Median ~2 us but mean ~9 us suggests a second mode near 40 us holding roughly 1 in 5 exchanges.
  Hypothesis: cross-vCPU wake-ups in the VM. To be tested by pinning both processes to one CPU.