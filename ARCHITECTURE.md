# Architecture & design decisions

This document explains **why** the system is built the way it is. Each decision
lists the trade-off it makes and how you can verify it on real hardware. The goal
is that a reader can evaluate the engineering, not just run the code.

The data path is a classic producer → bounded buffer → consumer pipeline:

```
producer (sniffer callback | simulator) → frame_queue → AnalysisTask
      → network_stats (mutex) → MqttTask → broker → dashboard
```

---

## 1. Deadline Monotonic priority assignment

**Decision.** Priorities are assigned by deadline: the shorter the deadline, the
higher the priority. Deadlines are implicit (equal to each task's period), so DM
coincides with Rate Monotonic here. In FreeRTOS a **higher number is a higher
priority**, so the aperiodic server (20 ms) gets `configMAX_PRIORITIES-1` and the
display (500 ms) gets the lowest. DM is only the *assignment policy*; the
scheduler is FreeRTOS's fixed-priority preemptive one. Its round-robin
time-slicing applies only among **equal-priority** tasks, and every task here has
a **distinct** priority — so it never triggers.

**Why.** DM/RM is the optimal *fixed-priority* assignment for periodic tasks with
deadline ≤ period. It gives a simple, analyzable system whose schedulability you
can check with the Liu & Layland utilization bound and, more precisely, with
response-time analysis.

**Trade-off.** Fixed priorities are less CPU-efficient than EDF, but they are
deterministic, easy to reason about, and natively supported by the RTOS.

**Verify.** Enable FreeRTOS run-time stats (`RT_TRACE_ENABLED`) and confirm each
task meets its period without the lower-priority ones starving. The classic
pitfall — giving the *slow* display task a high priority — is explicitly avoided;
re-introducing it would show up as jitter on the fast tasks.

---

## 2. Aperiodic **polling server** for the button

**Decision.** The button is serviced by a periodic *polling server* task (20 ms
period, 5 ms budget), not directly in the ISR and not by a sporadic server.

**Why.** An aperiodic event (a human press) must not be able to inject unbounded
work at high priority. A polling server bounds the interference the event can
cause to a known budget per period, which keeps the schedulability analysis of
the periodic tasks valid.

**Trade-off.** Worst-case response latency to a press is one server period; in
exchange the interference is bounded and predictable. For a mode-switch button,
20 ms latency is irrelevant.

**Verify.** Hold/press the button under load and confirm the fast tasks keep
their cadence (run-time stats), i.e. the button cannot steal more than its
budget.

---

## 3. Bounded queue + drop counter (backpressure)

**Decision.** `frame_queue` is a fixed-length (64) queue with a **non-blocking**
push; on overflow it drops the record and increments `dropped_records` instead of
blocking.

**Why.** In a burst (RF storm), a blocking or unbounded queue would either stall
the producer (a promiscuous callback that must return fast) or grow memory without
limit. Bounding it turns overload into a **measurable statistic** rather than a
deadline miss or an out-of-memory crash.

**Trade-off.** Under sustained overload you lose frames — but you *know* you lost
them (the counter), which is exactly the RT-correct behavior: preserve timing,
account for the loss.

**Verify.** Raise the input rate (or enable `FAULT_INJECTION`) and watch
`dropped` climb on the dashboard while task periods stay stable.

---

## 4. Bounded work per analysis cycle

**Decision.** `AnalysisTask` drains at most `MAX_FRAMES_PER_ANALYSIS_CYCLE` (32)
frames per 50 ms cycle; the rest wait in the queue (or are dropped and counted).

**Why.** This bounds the task's **WCET**. Without a cap, a single burst could make
one analysis cycle run arbitrarily long and overrun its deadline, cascading into
the lower-priority tasks. The cap makes the worst case computable.

**Trade-off.** A backlog drains over several cycles instead of instantly — the
correct choice when the alternative is a deadline miss.

**Verify.** Measure the analysis cycle time (run-time stats) under burst; it stays
bounded regardless of input rate.

---

## 5. Single owner of the statistics, mutex with priority inheritance

**Decision.** `LinkStats` is owned exclusively by `network_stats` and every access
goes through an internal mutex. Producers never touch it directly.

**Why.** `AnalysisTask` writes while `MqttTask` and `DisplayTask` read — a classic
shared-state race. A single owner + mutex gives a consistent snapshot. FreeRTOS
mutexes implement **priority inheritance**, which bounds priority inversion (a
low-priority reader holding the lock temporarily inherits the blocked
high-priority task's priority).

**Trade-off.** A short critical section on every access, in exchange for
correctness and bounded inversion. A lock-free scheme would be faster but far
harder to get right for the modest rates here.

**Verify.** `NetworkStatsGetSnapshot` always returns internally consistent
counters (e.g. `mgmt + ctrl + data ≤ total`), even under concurrent updates.

---

## 6. Numerically stable incremental means

**Decision.** RSSI/SNR/noise/length averages use the incremental update
`avg += (x - avg) / n` instead of keeping a running sum divided by count.

**Why.** O(1) memory and no risk of a 32-bit sum overflowing after millions of
frames. It is the same idea as Welford's method.

**Trade-off.** A division per frame — negligible at these rates.

**Verify.** The host unit test (`test/host`) checks that two frames at −50 and −70
dBm produce an average of exactly −60.

---

## 7. Bounded device table (determinism over completeness)

**Decision.** The unique-device count uses a fixed table (`DEVICE_TABLE_SIZE`, 32)
and the detailed list is capped at `DEVICE_LIST_SIZE` (5).

**Why.** An unbounded, high-cardinality structure (e.g. a growing hash set of
every MAC ever seen) would make memory and per-frame time non-deterministic —
unacceptable in an RT task. A bounded table keeps both constant.

**Trade-off.** In a very dense environment the count saturates at the cap; that is
an accepted, documented limit for a deterministic system.

---

## 8. Deferred interrupt for the button

**Decision.** The button ISR only records a debounced signal; the actual work
(mode change, stats reset) runs later in the aperiodic server.

**Why.** Keep ISRs short and non-blocking; do the real work in task context under
a budget. This is the standard "deferred interrupt" pattern.

**Verify.** Bouncy presses do not produce spurious mode changes (software debounce
window `BUTTON_DEBOUNCE_MS`).

---

## 9. Coupling points to keep in sync

These are the places where two parts must agree — the most likely source of
"silent" bugs:

- **JSON keys ↔ dashboard.** The keys emitted by `MqttPublisherPublishStats` must
  match what `dashboard/index.html` reads (`frames_per_sec`,
  `fcs_error_rate_percent`, `rssi_avg`, `mgmt/ctrl/data_frames`, …).
- **`FrameClass` ↔ ESP-IDF.** The enum order mirrors
  `wifi_promiscuous_pkt_type_t` (mgmt=0, ctrl=1, data=2, misc=3) so the callback
  can cast directly. Changing the order silently misclassifies frames.
- **Pins.** LEDs (25/26/27) must not collide with the W5500 SPI pins
  (18/23/19/5/4).

---

## How to prove it works (demo checklist)

1. **Timing:** run-time stats show every task on its period; no starvation.
2. **Backpressure:** raise the load → `dropped` rises, periods stay put.
3. **Mutual exclusion:** snapshots stay internally consistent under load.
4. **Aperiodic bound:** hammering the button does not disturb the fast tasks.
5. **Schedulability:** compute total utilization and compare with the Liu &
   Layland bound for 5 tasks — see `docs/`.
