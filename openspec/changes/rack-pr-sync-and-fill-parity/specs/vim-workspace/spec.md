# Spec Delta

## ADDED Requirements

### Requirement: FL-exact fill menu and palette entries
The Channel Rack right-click menu SHALL list exactly FL Studio's Fill each 2 steps / Fill each 4 steps / Fill each 8 steps presets, and the fuzzy palette SHALL offer Fill every 2/4/8 steps plus Clear Channel Steps for the focused channel. Keyboard fill surfaces (`F`, `<count>F`, `gF`, Visual range fill) and the `:fill` command grammar SHALL remain available as Vim-native extensions; whole-pattern fills SHALL replace (hits from step 1, non-hits off) wherever FL defines the behavior.

#### Scenario: Palette offers FL preset intervals only
- **WHEN** the user opens the `/` palette and searches "fill"
- **THEN** entries exist for every 2, every 4, and every 8 steps plus Clear — and no every-1 or every-3 palette entries
