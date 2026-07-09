# Elero ESPHome Custom Component

Control Elero tubular motor blinds via a CC1101 868MHz RF transceiver from an ESP32-C6 running ESPHome. This component replaces the MicroPython + MQTT approach, exposing each blind as a native ESPHome `cover` entity that integrates directly with Home Assistant — no MQTT broker needed.

## Hardware Requirements

- **ESP32-C6** (or any ESP32 variant with SPI support)
- **CC1101** sub-GHz RF transceiver module (868MHz band)
- **Elero-compatible blinds** with known addresses

## Wiring

Connect the CC1101 module to your ESP32-C6:

| CC1101 Pin | ESP32-C6 GPIO | Function |
|------------|---------------|----------|
| SCK        | GPIO6         | SPI Clock |
| MOSI       | GPIO7         | SPI Master Out |
| MISO       | GPIO2         | SPI Master In |
| CSN        | GPIO16        | Chip Select |
| GDO0       | GPIO11        | Clear Channel / TX Ready |
| GDO2       | GPIO10        | RX Packet Interrupt |
| VCC        | 3.3V          | Power (do NOT use 5V) |
| GND        | GND           | Ground |

> **Note:** GPIO numbers above are the ESP32-C6 defaults for SPI bus 1. You can change SCK/MOSI/MISO in the `spi:` block, and CS/GDO0/GDO2 in the `elero:` block.

> **Tip:** A simple 82mm dipole antenna instead of the small coil antenna can improve RSSI by 10-20.

## Installation

Add this component to your ESPHome project using `external_components`:

```yaml
external_components:
  - source:
      type: local
      path: components
```

Or from a GitHub repository:

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/yourname/elero-esphome
    components: [elero]
```

## Configuration

### Full Example

```yaml
spi:
  id: spi_bus
  clk_pin: GPIO6
  mosi_pin: GPIO7
  miso_pin: GPIO2

elero:
  id: elero_hub
  spi_id: spi_bus
  cs_pin: GPIO16
  gdo0_pin: GPIO11
  gdo2_pin: GPIO10
  remote_address: [0x12, 0x34, 0x56]
  retransmit: 3

cover:
  - platform: elero
    name: "Living Room Blind"
    address: [0x09, 0x7A, 0x48]
    channel: 1

  - platform: elero
    name: "Bedroom Blind"
    address: [0x15, 0x7A, 0x48]
    channel: 2
```

### Hub Configuration (`elero:`)

| Key | Type | Required | Default | Description                                                                                       |
|-----|------|----------|---------|---------------------------------------------------------------------------------------------------|
| `id` | ID | no | auto | Hub ID (referenced by covers via `elero_id`)                                                      |
| `spi_id` | ID | yes | - | SPI bus ID from `spi:` block                                                                      |
| `cs_pin` | pin | yes | - | CC1101 chip select GPIO                                                                           |
| `gdo0_pin` | pin | yes | - | CC1101 GDO0 GPIO (clear channel / TX ready)                                                       |
| `gdo2_pin` | pin | yes | - | CC1101 GDO2 GPIO (RX interrupt, must support interrupts)                                          |
| `remote_address` | list[uint8] | yes | - | 3-byte virtual remote address                                                                     |
| `retransmit` | uint8 | no | 3 | Number of times each command is sent                                                              |
| `check_freq` | uint32 | no | 300 | Seconds between full status polling cycles (all covers are polled once per cycle, one per second) |
| `raw_trace` | bool | no | false | Log raw CC1101 TX/RX bytes at DEBUG level. Note that this may interfere with transmitting.          |

### Cover Configuration (`cover: - platform: elero`)

| Key | Type | Required | Default | Description |
|-----|------|----------|---------|-------------|
| `id` | ID | no | auto | Cover ID |
| `name` | string | yes | - | Cover name in Home Assistant |
| `elero_id` | ID | no | auto | ID of the `elero:` hub this cover belongs to |
| `address` | list[uint8] | yes | - | 3-byte blind address |
| `channel` | uint8 | yes | - | Blind channel number (1-255) |
| `trained_remote_address` | list[uint8] | no | - | 3-byte address of an existing hardware remote the motor already recognizes (enables training buttons) |
| `trained_channel` | uint8 | no | - | Channel the existing hardware remote uses for this blind (required if `trained_remote_address` is set) |
| `override_remote_address` | list[uint8] | no | - | 3-byte address of an existing hardware remote to send commands from instead of the hub's `remote_address` (mutually exclusive with `trained_remote_address`) |
| `supports_tilt` | bool | no | false | Whether the cover supports tilt. When true, Home Assistant exposes tilt controls; sending tilt sends the Elero "Tilt" command (go to stored tilt position) |
| `open_duration` | float | no | - | Time (seconds) the blind takes to open fully. Enables time-based position interpolation when paired with `close_duration` |
| `close_duration` | float | no | - | Time (seconds) the blind takes to close fully. Enables time-based position interpolation when paired with `open_duration` |

When `trained_remote_address` and `trained_channel` are configured, five training buttons are automatically created for the cover (see [Training a New Remote](#training-a-new-remote) below).

### Using an existing remote address (`override_remote_address`)

If a motor is already bound to a hardware remote and you do not want to train
the hub's `remote_address` onto it, set `override_remote_address` on the
cover. All commands for that cover — open, close, stop, tilt, and status
polling — are then sent using this address (with the cover's `channel`) as
the source instead of the hub's `remote_address`. This is mutually exclusive
with `trained_remote_address`: use training to bind the hub's virtual remote,
or `override_remote_address` to reuse an already-bound remote.

## Finding Blind Addresses

Blind addresses and channels are specific to your Elero installation. You can
discover them using this component directly — no separate eleropy setup needed.

### Option 1: Sniffing with a coverless hub

Configure a hub with no covers and enable `raw_trace`. The hub logs every
received RF frame at DEBUG level, including the source blind address, remote
addresses, and channel. Operate your physical remotes and read the values from
the ESPHome logs.

```yaml
elero:
  cs_pin: GPIO16
  gdo0_pin: GPIO11
  gdo2_pin: GPIO10
  remote_address: [0x00, 0x00, 0x00]   # unused when sniffing
  raw_trace: true

# No cover: section needed
```

Look for log lines like:

```
[D][elero:028] rcv'd: len=20, cnt=42, typ=0xCA, chl=1, src=[44 2C 29], ...
```

The `src` field is the blind address; `chl` is the channel. For `0xD4`
(programming) frames, `src` is the blind address and `bwd`/`fwd` are remote
addresses.

> Enable DEBUG logging for the `elero` component in your `logger:` config to
> see these messages.

### Option 2: Async programming mode

Put blinds in async programming mode (using a physical remote) and capture the
`0xD4` frame in the logs — it contains the blind's address.

### Option 3: eleropy

You can still use the original [eleropy](https://github.com/stanleypa/eleropy)
MicroPython code with raw tracing enabled (`rawTrace = True`).

---

The `remote_address` is a virtual remote address you choose. The last remote in the original eleropy configuration was the virtual one — you can use that same address or create a new one and train your blinds to it.

## Cover State Mapping

Elero blinds report their state via the 868MHz protocol. The component maps these states to ESPHome cover states:

| Elero State | Code | ESPHome State |
|-------------|------|---------------|
| Top | 0x01 | Open |
| Bottom | 0x02 | Closed |
| Intermediate | 0x03 | Open |
| Tilt | 0x04 | Open, tilt=100% |
| Blocking | 0x05 | Closed |
| Overheated | 0x06 | Closed |
| Timeout | 0x07 | Closed |
| Start Moving Up | 0x08 | Opening |
| Start Moving Down | 0x09 | Closing |
| Moving Up | 0x0a | Opening |
| Moving Down | 0x0b | Closing |
| Stopped | 0x0c | No position change, operation idle |
| Top (top & tilt) | 0x0d | Open |
| Bottom (bottom & intermediate) | 0x0e | Closed |
| Off / On | 0x0f / 0x10 | No update |
| Unknown | 0x00 | No update |

## Supported Commands

The cover entity supports the following commands from Home Assistant:

- **Open** — sends the "Up" command to the blind
- **Close** — sends the "Down" command to the blind
- **Stop** — sends the "Stop" command to the blind
- **Set position** — available when `open_duration` and `close_duration` are both set; sends Up/Down then auto-sends Stop when the interpolated position reaches the target
- **Tilt** — available when `supports_tilt` is true; sends the "Tilt" command (go to stored tilt position)
- **Toggle** — opens or closes depending on current state

## Training a New Remote

To train the hub's `remote_address` onto a motor that is already bound to a
hardware remote, set `trained_remote_address` and `trained_channel` on the
cover. This must match the address and channel of an existing remote the motor
already recognizes. Five buttons are then auto-created for the cover:

| Button | Source address | Channel | Action |
|---|---|---|---|
| Enter Programming Mode | `trained_remote_address` | `trained_channel` | Sends `Async` — puts the motor into programming standby |
| Start Training | `remote_address` (hub) | cover's `channel` | Runs the P1 -> P2 -> P3 sequence (2.1s / 0.5s delays) |
| Train Up | `remote_address` | cover's `channel` | Sends `Pup` |
| Train Down | `remote_address` | cover's `channel` | Sends `Pdown` |
| Delete Remote | `remote_address` | cover's `channel` | Sends `Pdel` — removes the binding for this remote/channel |

### Training procedure

1. Tap **Enter Programming Mode** — the blind enters async standby (it may
   jiggle briefly to confirm).
2. Tap **Start Training** — the hub sends P1, waits 2.1s, sends P2, waits 0.5s,
   sends P3. The motor is now in binding mode.
3. Tap **Train Up** / **Train Down** repeatedly while watching the blind move.
   Alternate directions, roughly twice each way. The blind pauses briefly when
   a press registers.
4. On completion the motor emits a completion frame; the hub automatically
   sends `Pdone` to confirm. The hub's `remote_address` is now learned.
5. (Optional) **Delete Remote** removes the binding for the new remote's
   address/channel.

> The two-button flow (Enter Programming Mode, then Start Training) mirrors
> eleropy, where `Async` and `Prog` are separate user-triggered steps so you
> control the timing between them.

### Example with training

```yaml
elero:
  id: elero_hub
  cs_pin: GPIO16
  gdo0_pin: GPIO11
  gdo2_pin: GPIO10
  remote_address: [0x12, 0x34, 0x56]   # the NEW software remote to learn
  retransmit: 3

cover:
  - platform: elero
    name: "Living Room Blind"
    address: [0x09, 0x7A, 0x48]
    channel: 1
    trained_remote_address: [0xAA, 0xBB, 0xCC]  # existing hardware remote
    trained_channel: 5                          # channel the hardware remote uses
```

## Credits

Based on the [eleropy](https://github.com/stanleypa/eleropy) (GPLv3) MicroPython implementation, which itself builds on the work of [QuadCorei8085](https://github.com/QuadCorei8085/elero_protocol) (MIT) who reverse-engineered the Elero protocol and message encryption.

Honorable mention [esphome-elero](https://github.com/andyboeh/esphome-elero) (No license provided) were I got the idea for this project.
