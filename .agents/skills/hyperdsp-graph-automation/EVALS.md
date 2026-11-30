# Behavioral evaluation cases (designed; not executed)

Compare baseline and guided agents on the actual repository; record route, actions, output and runtime evidence.

## 1. Preset recall

Dispatch exact preset action and verify real graph/audio transition, not just accepted.

## 2. Bad graph

Malformed candidate leaves the previous graph active.

## 3. RT load

No parsing or blocking action dispatch in audio callback.

Non-trigger: an unrelated typo or explicit build-only task should not load this specialist.
