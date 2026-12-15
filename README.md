# Lifeline: self-healing infusion pump demo on QNX 8.0

A simulation for learning and demonstration. **Not a medical device.**

Lifeline runs three QNX processes: a simulated pressure **sensor**, a **pump** controller and a **supervisor**. The sensor sends readings to the pump with QNX message passing. Both send heartbeats to the supervisor. If a process crashes or goes silent, the supervisor detects it, restarts it and prints the measured detection and recovery times. While the pump is down, the flow is shown as stopped.

**Category:** Robotics & Medical

## Demo
The demo video shows `lifeline` running on QNX 8.0 in QEMU, with a crash and a freeze injected into each process.

## How it uses QNX 8.0
All of this is in `lifeline.c`:
- Message passing between sensor and pump: `MsgSend`, `MsgReceive`, `MsgReply` (`run_sensor`, `run_pump`)
- Heartbeats and the periodic tick as pulses: `MsgSendPulse`, `SIGEV_PULSE_INIT` (`run_supervisor`)
- Name service: `name_attach`, `name_open`
- Bounded blocking with `TimerTimeout`
- Separate processes on the microkernel, with `SCHED_FIFO` priorities

## Requirements
- QNX SDP 8.0 (free QNX Everywhere licence), installed to `~/qnx800`. Version used: QNX SDP 8.0 with the latest 8.0.x package updates (kernel build 2026/10/30, reported by uname as "QNX 8.0.0")
- Host: Ubuntu 22.04 on WSL2
- Target: QNX 8.0 x86_64 image run in QEMU
- Toolchain: `qcc -Vgcc_ntox86_64`

## Build the program
```sh
source ~/qnx800/qnxsdp-env.sh
make
```

## Build and boot the QNX image
```sh
sudo apt install -y qemu-system-x86 bridge-utils
mkdir ~/qnxvm && cd ~/qnxvm
mkqnximage --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub --build
```
Add the SSH helper files and rebuild, then boot with a QEMU command that forwards port 2222 to the guest's SSH port. We followed this guide for both: https://dev.to/adedayoke/run-qnx-80-on-windows-with-wsl2-and-capture-your-first-kernel-trace-5ekg (steps 4 to 6).

## Run
From a second terminal, copy the program to the target:
```sh
scp -P 2222 lifeline root@localhost:/data/home/root/
```
Then in the QNX console, as root:
```sh
cd /data/home/root
chmod +x lifeline
./lifeline
```
Type a key and press Enter: `1` crash pump, `2` freeze pump, `3` crash sensor, `4` freeze sensor, `q` quit.

## Results
Run on QNX SDP 8.0 (x86_64) under QEMU software emulation, so these times show behaviour, not hard real-time performance.

| Fault injected | Detected after | Back to normal after |
|---|---|---|
| Pump crash | 11 to 15 ms | 42 to 44 ms |
| Sensor crash | 16 ms | 42 ms |
| Pump freeze | 216 ms | 245 ms |
| Sensor freeze | 196 ms | 223 ms |

Freezes take longer because the supervisor waits 200 ms without a heartbeat before acting.

## Limitations
- Sensor readings and pump flow are simulated; there is no real hardware.
- Tested only in QEMU, not on a physical board.
- Not a certified or medical-grade system.

## Licence
MIT. See `LICENSE`.
