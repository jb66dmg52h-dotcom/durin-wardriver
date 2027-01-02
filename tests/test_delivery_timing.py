#!/usr/bin/env python3
"""Deterministic slow-SD model for the five peer slots of the master writer.

The model mirrors activeWrites: a retry for a key already accepted by the
writer gets QUEUED and renews its lease, but never allocates another job.
"""
from collections import deque

QUEUE_DEPTH = 5  # Five peer slots. The local block has its own sixth slot.
SERVICE_MS = 3000       # deliberately slow SD write
LEASE_MS = 10_000
KEYS = tuple(range(QUEUE_DEPTH))
EXTRA_KEYS = (QUEUE_DEPTH, QUEUE_DEPTH + 1)

queue = deque()
accepted = {}
finish_at = {}
now = 0
enqueues = 0
renewals = 0
full_nacks = 0
saved = set()
max_queue = 0

def service_until(deadline):
    global now, max_queue
    while queue and now + SERVICE_MS <= deadline:
        now += SERVICE_MS
        key = queue.popleft()
        saved.add(key)
        accepted.pop(key, None)
        finish_at.pop(key, None)
        if queue:
            finish_at[queue[0]] = now + SERVICE_MS
        max_queue = max(max_queue, len(queue))
    now = deadline

for key in KEYS:
    assert len(queue) < QUEUE_DEPTH
    queue.append(key)
    accepted[key] = now
    enqueues += 1
    if len(queue) == 1:
        finish_at[key] = now + SERVICE_MS
    max_queue = max(max_queue, len(queue))

# Two more observations arrive while all five writer slots are occupied.
# They get WRITER_FULL, not a hidden queue allocation.
for key in EXTRA_KEYS:
    if len(queue) >= QUEUE_DEPTH:
        full_nacks += 1
    else:
        queue.append(key)
        accepted[key] = now
        enqueues += 1

# Every job is still represented by activeWrites at the lease boundary. The
# last two jobs are not saved yet, but their retries must not enqueue copies.
service_until(LEASE_MS)
for key in KEYS:
    if key not in saved:
        assert key in accepted
        renewals += 1

# Once the first three writes drain, the full-NACK observations can be
# admitted normally; their earlier NACKs did not amplify the queue.
for key in EXTRA_KEYS:
    if key not in accepted:
        queue.append(key)
        accepted[key] = now
        enqueues += 1
        max_queue = max(max_queue, len(queue))

service_until(30_000)
assert enqueues == QUEUE_DEPTH + len(EXTRA_KEYS), (enqueues, max_queue)
assert full_nacks == len(EXTRA_KEYS)
assert len(saved) == QUEUE_DEPTH + len(EXTRA_KEYS), saved
assert max_queue <= QUEUE_DEPTH
assert renewals >= 1
print("Delivery timing: 3s/job slow-SD model held peer slots at 5, renewed leases, and bounded full-queue retries")
