# Real-Time WiFi Link-Health Analyzer — ESP32 + FreeRTOS

![CI](https://github.com/Ruka8d/wifi_link_health_analyzer_with_mqtt/actions/workflows/ci.yml/badge.svg)

Firmware (ESP-IDF / FreeRTOS) for the ESP32 that measures WiFi **link health in
real time** — capturing frames, aggregating PHY/link metrics, and publishing
them over **MQTT** to a **web dashboard**. It is a *Real-Time Systems* (UERGS)
coursework project whose goal is to exercise and demonstrate, in a working
system, the core RT concepts: **Deadline Monotonic priority assignment**, periodic
tasks, an **aperiodic server**, WCET bounding, mutual exclusion, and schedulability.

> **Scope:** an authorized link-analysis tool for the author's own / lab network.
> It captures PHY/link metrics (RSSI, SNR, noise floor, channel, size, class,
> FCS), the **transmitter MAC**, and the source/destination **IPs** of data
> frames. It does **not** decode the payload beyond the IP header.

---

## Architecture

```mermaid
flowchart LR
  subgraph Producers
    SIM[Frame simulator]
    SNIFF[802.11 promiscuous callback]
  end
  SIM & SNIFF -->|non-blocking push| Q[[Bounded frame queue<br/>len 64 + drop counter]]
  Q -->|drain up to 32/cycle| AN[AnalysisTask 50 ms]
  AN --> NS[(network_stats<br/>mutex-protected)]
  NS --> MQ[MqttTask 200 ms]
  MQ -->|JSON over TLS| BR{{MQTT broker}}
  BR -->|WebSocket| DASH[Web dashboard]
  BTN[BOOT button ISR] -. debounced signal .-> AS[AperiodicServerTask 20 ms]
  AS -. mode change .-> NS
```

### Real-time task set (Deadline Monotonic)

Shortest deadline → highest priority. In FreeRTOS a **higher number = higher
priority** (see [ARCHITECTURE.md](ARCHITECTURE.md) for why this ordering matters).

**On the scheduler.** *Deadline Monotonic* is a **priority-assignment policy**,
not a scheduler. The scheduler is FreeRTOS's own **fixed-priority preemptive**
one: it always runs the highest-priority ready task and preempts as soon as a
higher-priority task is released. FreeRTOS's **round-robin** time-slicing
(`configUSE_TIME_SLICING`, the setting its docs describe) applies **only between
tasks of equal priority** — here every task has a **distinct** priority, so
time-slicing never triggers and the DM order alone determines what runs.

| Task | Period | Priority | Role |
|------|--------|----------|------|
| `AperiodicServerTask` | 20 ms (5 ms budget) | highest (`configMAX_PRIORITIES-1`) | Polling server for the button (debounced) |
| `AcquisitionTask` | 50 ms | high | Producer in simulator mode; idle in sniffer mode |
| `AnalysisTask` | 50 ms | med-high | Drains the bounded queue (≤32/cycle), updates stats |
| `MqttTask` | 200 ms | med | Publishes the JSON snapshot |
| `DisplayTask` | 500 ms | lowest | LEDs + periodic RTOS run-time stats |

---

## Getting started

### 1. Credentials (out of source)
```bash
cp main/secrets.h.example main/secrets.h   # then edit main/secrets.h
```
`main/secrets.h` is git-ignored. **Never commit real credentials.**

### 2. Build & flash (ESP-IDF v5.x)
```bash
idf.py set-target esp32 && idf.py build && idf.py -p <PORT> flash monitor
```

### 3. Switch modes with the BOOT button (runtime cycle)
- **SIMULATOR** (green LED) — synthetic frames; demoes the system with no radio.
- **SNIFFER_WIFI** (red LED) — 802.11 promiscuous capture on the AP's channel.
- **SNIFFER_ETH** (red+green) — captures the **wired** network via a W5500 module
  (optional); the MQTT uplink stays on WiFi.

### 4. Open the dashboard
Open [dashboard/index.html](dashboard/index.html) (subscribes to `/rt_monitor`
over WebSocket/TLS). Fill in your broker host + credentials at the top of the
file. Status turns "Connected ✅" ~13 s after boot (WiFi association + TLS).

---

## Tests & CI

- **Host unit tests** for the pure aggregation logic (no ESP32 toolchain needed):
  ```bash
  make -C test/host run
  ```
- **CI** ([.github/workflows/ci.yml](.github/workflows/ci.yml)): host tests +
  ESP-IDF firmware build + `cppcheck` static analysis on every push.

---

## Reading the data

The dashboard and the published JSON (`/rt_monitor`) carry:

| Field | How to read it |
|-------|----------------|
| **mode** | active source (Simulator / Sniffer WiFi / Sniffer Ethernet) |
| **frames/s** | capture rate over a ~1 s rolling window |
| **total / mgmt / ctrl / data** | **cumulative** per-class counters (reset on mode change). `mgmt` dominates (beacons); `ctrl ≈ 0` is normal for the ESP32 promiscuous path |
| **FCS (%)** | rate of frames with an invalid checksum — **link integrity**; above the threshold the blue LED blinks |
| **dropped** | frames lost to a **full queue** = an RT overload indicator (0 = the pipeline kept up) |
| **RSSI (dBm)** | signal strength (more negative = weaker). `min/avg/max` |
| **SNR (dB)** | per-frame signal-to-noise = RSSI − noise. Prefer the **average** (extremes are noisy) |
| **devices** | distinct MACs seen (capped at 32) + the **top 5** with their details |
| **src/dst IP** | appear only on **unencrypted** traffic. On **WPA2** WiFi they show `"-"`; on the wire they appear |

**WiFi vs wired:** toggle the modes and watch the comparison — the wire tends to
show ~0 FCS errors and exposes IPs; WiFi shows RSSI and FCS errors. It is the
difference between a **shared medium** (radio) and a **switched** one (cable).

---

## Documentation

- `docs/` — unified technical doc (RT theory + explicit FreeRTOS mapping + the
  formula for every metric + architecture + physical wiring), plus the test plan.
- **[ARCHITECTURE.md](ARCHITECTURE.md)** — the design **decisions and their
  rationale** (the "why", for readers evaluating the engineering).

---

## Security

Credentials live in `main/secrets.h` (git-ignored, generated from
[secrets.h.example](main/secrets.h.example)). **Never commit real credentials**,
and rotate any secret that was ever pushed — it persists in the Git history until
that history is rewritten.

## License

MIT — see [LICENSE](LICENSE).
