# Blurred System Monitor

> **Note:** Blurred System Monitor is currently in **alpha**. While core features and automated tests are in place, please report any compositor-specific quirks or edge cases via GitHub Issues.

Live system telemetry and process manager for the **Blurred Desktop Suite** on Wayfire/Wayland.

## Features
- **Live 60-Second Cairo Sparkline Graphs:** Real-time **CPU Utilization**, **Memory & Swap**, and **Network Throughput** (`RX/TX`) rendered with gradient area fills synced to `~/.config/blurred/theme.ini`.
- **Hardware & Storage Overview:** Live host, kernel, uptime, thread count, load average, and root disk capacity.
- **Interactive Process Manager:** Search/filter by name or PID, sort by CPU or RAM, and terminate processes with one click.

## Build & Install
```bash
make
sudo make install
```
