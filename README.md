# Lifeline: self-healing infusion pump demo on QNX 8.0

A simulation for learning and demonstration. **Not a medical device.**

Lifeline runs three QNX processes: a simulated pressure **sensor**, a **pump** controller and a **supervisor**. The sensor sends readings to the pump with QNX message passing. Both send heartbeats to the supervisor. If a process crashes or goes silent, the supervisor detects it, restarts it and prints the measured detection and recovery times. While the pump is down, the flow is shown as stopped.

**Category:** Robotics & Medical

## Demo
The demo video shows `lifeline` running on QNX 8.0 in QEMU, with a crash and a freeze injected into each process.
Demo video: https://youtu.be/eLBnS-KD21E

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
ssh-keygen -t ed25519 -f ~/.ssh/id_ed25519   # skip if you already have a key
mkdir ~/qnxvm && cd ~/qnxvm
mkqnximage --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub --build
```
Add the SSH helper files, then rebuild:
```sh
cd ~/qnxvm
cat >> local/snippets/ifs_env.custom <<'EOF'
procmgr_symlink /system/bin/sshd-session /usr/libexec/sshd-session
procmgr_symlink /system/bin/sshd-auth /usr/libexec/sshd-auth
EOF
cat >> local/snippets/system_files.custom <<'EOF'
bin/sshd-auth=usr/libexec/sshd-auth
EOF
mkqnximage --build
```

Boot QNX in QEMU from `~/qnxvm` (SSH is forwarded to port 2222; press Ctrl-A then X to stop it):
```sh
qemu-system-x86_64 -smp 2 --cpu max -m 1G \
  -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
  -netdev user,id=net0,hostfwd=tcp::2222-:22 \
  -device virtio-net-pci,netdev=net0,mac=52:54:00:ff:98:86 \
  -pidfile output/qemu.pid -nographic -kernel output/ifs.bin -serial mon:stdio \
  -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0
```

At the QNX `#` prompt, paste this to start the SSH server (adapted from step 5 of https://dev.to/adedayoke/run-qnx-80-on-windows-with-wsl2-and-capture-your-first-kernel-trace-5ekg):
```sh
cat > /data/home/root/sshd_nopam.conf <<'EOF'
HostKey /data/var/ssh/ssh_host_ed25519_key
UsePAM no
PasswordAuthentication no
PidFile none
AuthorizedKeysFile .ssh/authorized_keys
Subsystem sftp /system/bin/sftp-server
SshdSessionPath /system/bin/sshd-session
PermitUserEnvironment yes
EOF
cat > /data/home/root/.ssh/environment <<'EOF'
PATH=/proc/boot:/system/bin
EOF
chmod 600 /data/home/root/.ssh/environment
cat > /data/home/root/start_ssh.sh <<'EOF'
/system/bin/sshd -D -e -f /data/home/root/sshd_nopam.conf > /tmp/sshd.log 2>&1 &
EOF
sh /data/home/root/start_ssh.sh
```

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
