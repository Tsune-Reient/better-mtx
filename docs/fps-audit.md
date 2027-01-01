# High-FPS timing follow-up

This is a follow-up to the integrated unlock in #5. It does not include
the PS2 rendering changes in #6, the Xbox research in #7, a standalone
companion, or game assets. The original 60 Hz simulation and the original
24/30 riding draw caps remain the default behavior.

## Confirmed engine dependencies

| Original executable VA | Fix |
| --- | --- |
| 0x4BAD7E (brake age +0xADC) | Consume age zero when the reverse-tap kick actually fires, not when a press is first observed. A press can start in a donut and reach the kick later in the same native tick. |
| 0x4BABE7 | Preserve the full native-tick donut impulse. Fractional pushes used to stall at the yaw threshold instead of moving through it. |
| 0x48B872 → 0x4AB4F0 | Run the track oscillator once per native tick, preserving height and discrete direction reversal. |
| 0x597FC0 (slots 0x6349FC, 0x634A30, 0x634A64) | Scale list movement by elapsed game time and keep the original 10000 snap-to-selection sentinel. Restore the original speed field after the call. |
| 0x4B270E | Scale the local crash-camera blend decay by elapsed time, as the remote path already does at 0x4B766B. |

## Frame-dependent BetterMTX systems

- A game-time, time-spaced motion history maintains approximately 80–120 ms
  of camera/rider samples once populated even above 1000 FPS; resets on
  discontinuities. Record the rider's position before advancing its clock.
- Camera, dirt, rain, fog and photo-mode motion no longer discard positive
  sub-millisecond deltas. Remote-rider sampling accumulates time until its
  minimum useful sampling interval instead of losing it.
- Camera warmup, first-person arm visibility, ground fog update phases,
  mouse button repetition and Photo Mode input release use native ticks.
- Rut response loses the artificial half-tick minimum above 120 FPS;
  small horizontal wheel movements accumulate until a meaningful strip,
  and shade smoothing is elapsed-time based.

## Validation

The mapped retail-executable harness now runs real control paths on both sides
with reverse taps during and after a donut. Both old standalone and integrated
implementations produced absolute kicks of 1.5, 15.0 and 34.5 at 60, 700 and
1500 FPS respectively; the corrected impulse is 1.5 at all three rates.
Other checks call the original oscillator, list and crash-camera routines;
test motion history across 24/30/60/144/700/1000/1500 and mixed rates, menu
press repeat/reset/tick wrap, and retain prior scheduler/networking coverage.

In controlled real-game Compound runs using the combined local build,
Proton/DXVK on RX 7800 XT, steady donut angular speed was -4.857,
-4.907 and -4.562 rad/s at 60, 700 and 1500 targets respectively
(approximately 1% and 6% magnitude variance relative to 60). The new
kick path no longer ran away in this scripted scenario. These are not
identical trajectories: manual reverse-tap and mixed-rate parity are open.

Additional smoke tests in the same combined build:
- 1500 target: measured 1063.7 FPS, world photo and normal exit.
- 700 target: measured 697.6 FPS during menu navigation,
  Pause → Trick Book → Pause, normal exit.
- Final native-engine pass: 577.9 FPS measured first ten-second interval
  including loading, Compound ride and world photo, normal exit.

These actual game runs used a local combination with the PS2 preset; the
rendering source stays separate in #6. It is not a claim that every scene
or every high-FPS effect has been verified. Native Windows and real online
multiplayer remain untested; observed landing animation jitter remains open.
The native engine scans found candidate patterns, not an exhaustive
proof that every update has been corrected.

The isolated FPS-only branch was cross-built with the MSVC-compatible clang-cl
toolchain. The complete mapped harness passed both loader orders under Wine
on a rerun without parallel compilation. Earlier loaded-machine attempts
failed existing real-time pacing thresholds; no test tolerance was weakened.
