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

| Key | Type | Required | Default | Description |
|-----|------|----------|---------|-------------|
| `id` | ID | yes | - | Hub ID (referenced by covers) |
| `spi_id` | ID | yes | - | SPI bus ID from `spi:` block |
| `cs_pin` | pin | yes | - | CC1101 chip select GPIO |
| `gdo0_pin` | pin | yes | - | CC1101 GDO0 GPIO (clear channel / TX ready) |
| `gdo2_pin` | pin | yes | - | CC1101 GDO2 GPIO (RX interrupt, must support interrupts) |
| `remote_address` | list[uint8] | yes | - | 3-byte virtual remote address |
| `retransmit` | uint8 | no | 3 | Number of times each command is sent |

### Cover Configuration (`cover: - platform: elero`)

| Key | Type | Required | Default | Description |
|-----|------|----------|---------|-------------|
| `name` | string | yes | - | Cover name in Home Assistant |
| `address` | list[uint8] | yes | - | 3-byte blind address |
| `channel` | uint8 | yes | - | Blind channel number (1-255) |

## Finding Blind Addresses

Blind addresses and channels are specific to your Elero installation. To discover them:

1. Use the original [eleropy](https://github.com/yourname/eleropy) MicroPython code with raw tracing enabled (`rawTrace = True`)
2. Watch the serial output while operating your existing physical remotes
3. Note the 3-byte addresses and channel numbers that appear
4. Alternatively, put blinds in async programming mode and use the serial output to capture new addresses

The `remote_address` is a virtual remote address you choose. The last remote in the original eleropy configuration was the virtual one — you can use that same address or create a new one and train your blinds to it.

## Cover State Mapping

Elero blinds report their state via the 868MHz protocol. The component maps these states to ESPHome cover states:

| Elero State | ESPHome State |
|-------------|---------------|
| Top | Open |
| Bottom | Closed |
| Intermediate | Open |
| Tilt | Open |
| Moving Up | Opening |
| Moving Down | Closing |
| Stopped | No position change |
| Blocking / Overheated / Timeout | Closed |
| Unknown / Off / On | No update |

## Supported Commands

The cover entity supports three commands from Home Assistant:

- **Open** — sends the "Up" command to the blind
- **Close** — sends the "Down" command to the blind
- **Stop** — sends the "Stop" command to the blind

## Credits

Based on the [eleropy](https://github.com/yourname/eleropy) MicroPython implementation, which itself builds on the work of [QuadCorei8085](https://github.com/QuadCorei8085/elero_protocol) who reverse-engineered the Elero protocol and message encryption.
