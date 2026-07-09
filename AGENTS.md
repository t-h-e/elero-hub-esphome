# AGENTS.md

## Project

ESPHome external component for Elero tubular motor blinds via CC1101 868MHz RF transceiver on ESP32-C6 (esp-idf framework). Exposes blinds as native Home Assistant `cover` entities.

## Component structure

- `components/elero/` — ESPHome external component (loaded via `external_components: source: type: local, path: components`)
  - `__init__.py` — hub schema + codegen (`EleroHub`, `AUTO_LOAD = ["cover", "button"]`)
  - `cover.py` — cover schema + codegen; auto-creates 5 training `EleroButton`s when `trained_remote_address` is set
  - `elero.h` / `elero.cpp` — `EleroHub`: SPI radio driver, TX queue, polling, training sequencer (P1→P2→P3)
  - `EleroCover.h` / `EleroCover.cpp` — `EleroCover`: cover entity, position tracking, command queue
  - `EleroButton.h` / `EleroButton.cpp` — `EleroButton`: training buttons (enter prog mode, start training, train up/down, delete)
  - `eleroProtocol.h` / `eleroProtocol.cpp` — `EleroProtocol`: frame encoding/decoding, encryption (flash tables, XOR, R20 nibble arithmetic)
  - `cc1101.h` / `cc1101.cpp` — `CC1101`: low-level CC1101 SPI register programming, TX/RX, GDO2 interrupt

## Build & flash

The `esphome` CLI is installed locally and can validate configs and compile/flash:

```sh
esphome config elero-home.yaml    # validate config (no compile)
esphome compile elero-home.yaml   # compile only (no flash)
esphome run elero-home.yaml       # compile and flash
esphome run elero-home2.yaml
```

There are no tests, no linter, no typecheck commands in this repo.

## Key conventions

- All code lives under `components/elero/` — standard ESPHome external component layout
- C++ namespace: `elero`
- ESPHome component dependencies: `spi` (required), `cover` and `button` (auto-loaded)
- SPI config: MSB first, CPOL low, CPHA leading, 5 MHz
- Training buttons are auto-generated in `cover.py` — never add them manually to YAML
- `trained_remote_address` and `trained_channel` must both be set or both omitted (validated in `cover.py:_trained_fields`)
- The `Pdone` ack on `0xD4` receipt is auto-handled in `elero.cpp` loop — no button or user action needed
- Training sequencer is non-blocking (driven by `millis()` deadlines in `EleroHub::loop()`) — never use blocking delays
- `gdo2_pin` must support interrupts (used for RX packet detection)
- CC1101 must be powered at 3.3V, not 5V

## Architecture notes

- `EleroHub` owns the CC1101 radio and serializes all TX through a `std::deque<PendingTx>`; `loop()` drains RX first, then TX, then advances the training sequencer, then polls covers
- `EleroCover` queues commands locally (`commands_to_send_`) and forwards them to the hub in its own `loop()` via `handle_commands()`
- `send_command_with_source` allows overriding the source address/channel (used by `EleroCover::send_command_to_hub()` when `override_remote_address` is set, and by the "Enter Programming Mode" button to send `Async` from the trained remote's address)
- The `g_index_` counter increments per frame and wraps at 255 — it's shared across all TX, matching eleropy behavior
- `interpret_msg` only processes frames of 20+ bytes; only `0xCA` (status broadcast) and `0xD4` (programming complete) are acted upon
- `register_cover` rejects duplicate blind addresses

## YAML config files

- `example.yaml` — minimal reference config (no wifi/api/ota)
- `elero-home.yaml`, `elero-home2.yaml` — production configs for two ESP32-C6 devices
- `esphome-test.yaml` — test/dev config
- `secrets.yaml` is gitignored — WiFi/API/OTA credentials live there

## Protocol reference

Based on reverse-engineered Elero protocol from [QuadCorei8085](https://github.com/QuadCorei8085/elero_protocol). The original MicroPython implementation is [eleropy](https://github.com/stanleypa/eleropy). Frame encoding uses flash tables (nibble substitution), XOR with first two bytes, and R20 nibble arithmetic. The `0xD4` response frame has destination `[00 00 00]`.
