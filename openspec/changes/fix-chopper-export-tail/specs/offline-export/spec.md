## ADDED Requirements
### Requirement: Export aligns plugin latency
Offline export SHALL discard leading PDC/plugin latency frames so rendered content matches live timing.
#### Scenario: Latent plugin instrument
- **WHEN** a plugin instrument reports latency L and the project is exported
- **THEN** the first L rendered frames are trimmed and output length equals the project length
