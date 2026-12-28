# Spec Delta

## ADDED Requirements

### Requirement: Weighted parallel pre-fader and post-fader mixer sends
The system SHALL allow any mixer insert strip (`1..16`) to route weighted parallel sends (with independent linear/dB send level and pre-fader or post-fader tap point) to multiple downstream insert buses and the Master Bus while continuing to reject cyclic graphs.

#### Scenario: Routing a parallel reverb send alongside the dry bus
- **WHEN** Insert 01 routes to Master at `0 dB` AND sends post-fader to Insert 05 (a wet reverb bus routed to Master) at `-6 dB`
- **THEN** both dry and wet paths sum cleanly at Master, adjusting Insert 01's fader scales the post-fader send proportionally (while a pre-fader send remains independent of Insert 01's fader), and longest-path PDC aligns both branches sample-accurately

### Requirement: Auxiliary sidechain bus routing into effect plugins
The system SHALL allow routing a mixer insert strip's audio as a zero-gain auxiliary sidechain key input into a downstream insert strip's effect plugins without summing the key signal directly into the target insert's main audio bus.

#### Scenario: Sidechaining a bass insert from a kick insert
- **WHEN** Insert 01 (Kick) is routed as a sidechain input to Insert 04 (Bass) via `:sidechain ins1 ins4`
- **THEN** Insert 04's FX plugins receive Insert 01's delay-aligned stereo audio on their auxiliary sidechain input slice while Insert 01's audio does not bleed into Insert 04's main output sum
