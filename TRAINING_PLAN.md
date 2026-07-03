# Plan: Train a new remote via ESPHome buttons

## Goal

Allow training a new software "remote" (the hub's `remote_address`) onto an Elero
motor that is already bound to a hardware remote, using buttons that appear in
Home Assistant. The reference implementation is eleropy (`/home/the/git/eleropy`),
which drives the same CC1101 radio protocol.

## Address model (mirrors eleropy's `getTarget` first-vs-last logic)

- Hub `remote_address` (existing) = the NEW software remote to be **learned**.
  Used as the frame source address for `P1`/`P2`/`P3`/`Pup`/`Pdown`/`Pdel`.
- Cover `trained_remote_address` (new, optional) = the EXISTING hardware remote
  the motor already recognizes. Used as the frame source address for the
  `Async` command that puts the motor into programming standby.
- Cover `trained_channel` (new, optional) = the channel the existing hardware
  remote uses for this blind. The Elero frame carries a single channel byte
  (the source remote's channel), so `Async` must be sent with
  `trained_channel` while the P-commands use the cover's `channel`.

## Entities (auto-generated per cover when trained_remote_address is configured)

No per-button YAML. The 5 buttons are created automatically inside `cover.py`'s
`to_code`, named after the cover. The user only configures the cover:

```yaml
cover:
  - platform: elero
    name: "Bedroom Blind"
    address: [0xAA, 0xBB, 0xCC]
    channel: 1
    trained_remote_address: [0x12, 0x34, 0x56]
    trained_channel: 5
```

Result in HA: `cover.bedroom_blind` plus 5 buttons:
`button.bedroom_blind_enter_programming_mode`,
`button.bedroom_blind_start_training`,
`button.bedroom_blind_train_up`,
`button.bedroom_blind_train_down`,
`button.bedroom_blind_delete_remote`.

## Button behavior

| Button | Source addr | Channel | Action |
|---|---|---|---|
| `Enter Programming Mode` | `trained_remote_address` | `trained_channel` | Send `Async` (single command, x retransmit) |
| `Start Training` | `remote_address` (hub) | cover's `channel_` | Non-blocking sequencer: `P1` -> 2.1s -> `P2` -> 0.5s -> `P3` |
| `Train Up` | `remote_address` | cover's `channel_` | Send `Pup` (always fires, no gating) |
| `Train Down` | `remote_address` | cover's `channel_` | Send `Pdown` (always fires, no gating) |
| `Delete Remote` | `remote_address` | cover's `channel_` | Send `Pdel` (always fires, no gating) |

`Pdone` ack remains auto-handled by the existing `elero.cpp` logic on `0xD4`
receipt (no change needed).

## Async timing (matches eleropy)

eleropy keeps `Async` and `Prog` (the P1/P2/P3 sequence) as **separate
user-triggered steps** with user-controlled timing between them (no hardcoded
delay). We mirror this with two buttons:

1. User taps **Enter Programming Mode** -> sends `Async` from
   `trained_remote_address`/`trained_channel`.
2. User waits for the blind to confirm async mode (e.g. a jiggle).
3. User taps **Start Training** -> runs the P1/P2/P3 sequencer.

The only delays are inside the sequencer: 2.1s between P1 and P2, 0.5s between
P2 and P3. These are motor-protocol requirements (eleropy `elero.py:36,41`).

## Non-blocking sequencer

Blocking `loop()` would stall radio I/O and trip the ESPHome watchdog. The
P1/P2/P3 sequence is driven by a `TrainingState` struct advanced on `millis()`
deadlines from `EleroHub::loop()`. The TX queue serializes actual radio output
as before.

## Files to change

### 1. `components/elero/elero.h` (hub)

- Extend `PendingTx` with `uint8_t source_addr[3]` and `uint8_t source_channel`
  (default = `remote_addr_` and the passed channel).
- Add public `void send_command_with_source(const uint8_t blind_address[3],
  uint8_t channel, EleroProtocol::CommandIndex command,
  const uint8_t source_addr[3], uint8_t source_channel)` - used by the
  Enter Programming Mode button for the Async step.
- Add training sequencer state:
  ```cpp
  struct TrainingState {
      bool active{false};
      uint8_t blind_address[3]{};
      uint8_t channel{0};
      uint8_t step{0};
      uint32_t next_step_time{0};
  } training_;
  ```
- Add public `void start_training(const uint8_t blind_address[3],
  uint8_t channel)` - kicks off the P1/P2/P3 sequencer.
- Add private `void training_step_()` - advances the sequencer.

### 2. `components/elero/elero.cpp` (hub)

- `send_command` stamps `tx.source_addr = remote_addr_` and
  `tx.source_channel = channel`.
- `send_command_with_source` lets caller override source addr + channel.
- `process_tx_queue()`: pass `tx.source_addr` and `tx.source_channel` to
  `construct_msg` instead of `this->remote_addr_`/`tx.channel`.
- `loop()`: after `process_tx_queue()`, if
  `training_.active && now >= training_.next_step_time`, call
  `training_step_()`.
- `training_step_()` switch on `step`:
  - 0: `send_command(blind, ch, CMD_IDX_P1)`; `next_step_time = now + 2100`;
    -> step 1
  - 1: `send_command(blind, ch, CMD_IDX_P2)`; `next_step_time = now + 500`;
    -> step 2
  - 2: `send_command(blind, ch, CMD_IDX_P3)`; -> `active = false`; log
    "training sequence sent; now use Train Up/Down".
- `dump_config()`: log if a training sequence is in progress.

### 3. `components/elero/EleroCover.h` / `.cpp` (cover)

- Add members `uint8_t trained_remote_addr_[3]`,
  `uint8_t trained_channel_{0}`, `bool has_trained_remote_{false}`.
- Add setters `set_trained_remote_address(a,b,c)`,
  `set_trained_channel(c)`, `set_has_trained_remote(bool)`.
- Add public dispatch methods the buttons call:
  - `void enter_programming_mode()` -> if `has_trained_remote_`:
    `hub_->send_command_with_source(blind_addr_, trained_channel_,
    CMD_IDX_ASYNC, trained_remote_addr_, trained_channel_)`; else log error.
  - `void start_training()` -> `hub_->start_training(blind_addr_, channel_)`.
  - `void train_up()` -> `hub_->send_command(blind_addr_, channel_,
    CMD_IDX_PUP)`.
  - `void train_down()` -> `hub_->send_command(blind_addr_, channel_,
    CMD_IDX_PDOWN)`.
  - `void delete_remote()` -> `hub_->send_command(blind_addr_, channel_,
    CMD_IDX_PDEL)`.

### 4. `components/elero/cover.py` (schema + button auto-generation)

- Add `CONF_TRAINED_REMOTE_ADDRESS = "trained_remote_address"` (optional,
  3x uint8).
- Add `CONF_TRAINED_CHANNEL = "trained_channel"` (optional uint8).
- Validation: both or neither (if `trained_remote_address` is set,
  `trained_channel` is required, and vice versa).
- In `to_code`: when `trained_remote_address` is configured, instantiate 5
  `EleroButton` objects, call `set_cover(var)`, `set_action(...)`, register
  each with `cg.register_component` + `button.register_button`, and set
  each button's name from the cover's name (e.g. `f"{name} Start Training"`).

### 5. `components/elero/__init__.py`

- Change `AUTO_LOAD = ["cover"]` -> `AUTO_LOAD = ["cover", "button"]`.
- Register `EleroButton = elero_ns.class_("EleroButton", button.Button,
  cg.Component)`.
- Add `CONF_ACTION = "action"`.

### 6. NEW `components/elero/EleroButton.h` + `.cpp`

Minimal button class:
```cpp
enum TrainingAction {
    ACTION_ENTER_PROG,
    ACTION_START_TRAINING,
    ACTION_TRAIN_UP,
    ACTION_TRAIN_DOWN,
    ACTION_DELETE,
};
class EleroButton : public esphome::button::Button, public esphome::Component {
public:
    void set_cover(EleroCover *c) { cover_ = c; }
    void set_action(TrainingAction a) { action_ = a; }
    void setup() override {}
    void dump_config() override;
protected:
    void press_action() override;
    EleroCover *cover_{nullptr};
    TrainingAction action_{ACTION_START_TRAINING};
};
```

### 7. No change needed

- `eleroProtocol.cpp` - all P-command frame formats already implemented
  (`eleroProtocol.cpp:173-259`).
- `0xD4` -> `Pdone` auto-ack - already at `elero.cpp:37-43`.
- `cc1101.cpp` - radio layer untouched.

## User-facing procedure (for README)

1. Configure `trained_remote_address` + `trained_channel` on the cover (from
   the existing hardware remote's settings).
2. Tap **Enter Programming Mode** -> blind enters async standby.
3. Wait for the blind to confirm it's in programming mode (e.g. a jiggle).
4. Tap **Start Training** -> sends P1/P2/P3 sequence automatically.
5. Tap **Train Up** / **Train Down** repeatedly while watching the blind move
   (alternate, ~2x each direction; blind pauses briefly when a press
   registers).
6. On completion the motor emits `0xD4` -> hub auto-sends `Pdone`. Training
   done; the new `remote_address` is now learned.
7. (Optional) **Delete Remote** removes the binding for the new remote's
   address/channel.
