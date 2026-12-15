# Lifeline: self-healing infusion pump demo on QNX 8.0

A simulation for learning and demonstration. **Not a medical device.**

A supervisor watches a sensor process and a pump process. If either crashes or
freezes, it detects this, restarts the process and reports the measured times.
While the pump process is down, the simulated flow is shown as stopped.

**Category:** Robotics & Medical

## How it uses QNX 8.0
- Synchronous message passing: `MsgSend`, `MsgReceive`, `MsgReply`
- Pulses for heartbeats and the periodic tick: `MsgSendPulse`, `SIGEV_PULSE_INIT`
- Name service: `name_attach`, `name_open`
- Bounded blocking: `TimerTimeout`
- Separate processes on the microkernel, scheduled with `SCHED_FIFO` priorities

## Build and run
- Version: QNX SDP 8.0
- Target: QEMU x86_64 image built with `mkqnximage`
- Toolchain: `qcc -Vgcc_ntox86_64`
- Host: Ubuntu 22.04 on WSL2

```sh
source ~/qnx800/qnxsdp-env.sh
make
```

Copy `lifeline` to the running QNX target, then as root:

## Results
Tested on QNX SDP 8.0 on x86_64 under QEMU software emulation, so the times show behavior, not hard real-time performance.

| Fault injected | Detected after | Back to normal after |
|---|---|---|
| Pump crash | 11 to 15 ms | 42 to 44 ms |
| Sensor crash | 16 ms | 42 ms |
| Pump freeze | 216 ms | 245 ms |
| Sensor freeze | 196 ms | 223 ms |

Freezes take longer because the supervisor waits 200 ms without a heartbeat before acting.

## Where QNX is used
Message passing (`run_sensor`, `run_pump`), pulses and timers (`run_supervisor`), the name service (`name_attach`/`name_open`), `TimerTimeout`, and `SCHED_FIFO` priorities, all in `lifeline.c`.
```sh
chmod +x lifeline
./lifeline
```

Type a key and press Enter: `1` crash pump, `2` freeze pump, `3` crash sensor,
`4` freeze sensor, `q` quit.
