#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace elero {

class EleroProtocol {
public:
  struct InterpretedMsg {
    uint8_t length;
    uint8_t cnt;
    uint8_t typ;
    uint8_t chl;
    uint8_t src[3];
    uint8_t bwd[3];
    uint8_t fwd[3];
    uint8_t dest_count;
    std::vector<std::array<uint8_t, 3>> dests;
    uint8_t dest_len;
    uint16_t payload_start;
    uint8_t payload[8];
    float rssi;
    uint8_t lqi;
    uint8_t crc;
    bool valid;
  };

  struct CommandDef {
    uint8_t type;
    uint8_t byte1; // actual command
    uint8_t byte2;
  };

  static const CommandDef COMMANDS[14];

  enum CommandIndex : uint8_t {
    CMD_IDX_CHECK = 0,
    CMD_IDX_STOP,
    CMD_IDX_UP,
    CMD_IDX_TILT,
    CMD_IDX_DOWN,
    CMD_IDX_INT,
    CMD_IDX_ASYNC,
    CMD_IDX_P1,
    CMD_IDX_P2,
    CMD_IDX_P3,
    CMD_IDX_PUP,
    CMD_IDX_PDOWN,
    CMD_IDX_PDONE,
    CMD_IDX_PDEL,
  };

  EleroProtocol();
  void encode_msg(std::vector<uint8_t>& msg);
  void decode_msg(std::vector<uint8_t>& msg);

  // Human-readable name for a command index, for logging.
  static const char *command_name(CommandIndex cmd);

  std::vector<uint8_t> generate_msg(const uint8_t remote_addr[3], uint8_t index, const uint8_t blind_address[3], uint8_t channel, CommandIndex command);
  std::vector<uint8_t> construct_msg(const uint8_t remote_addr[3], const uint8_t blind_address[3], uint8_t channel, CommandIndex command, uint8_t &g_index);

  // TODO: we should not need this one, as the cover and eleroHub should know this.
  // def getTarget(self, blind, firstOne=True):

  bool interpret_msg(const uint8_t *msg, uint16_t msg_len, InterpretedMsg &result);

private:
  uint8_t count_bits(uint8_t byte);

  void encode_nibbles(std::vector<uint8_t>& msg);
  void decode_nibbles(std::vector<uint8_t>& msg);
  void calc_parity(std::vector<uint8_t>& msg); // index is always -1 and exp is not used
  void xor_2byte_in_array_enc(std::vector<uint8_t>& msg, uint8_t xor_b0, uint8_t xor_b1);
  void xor_2byte_in_array_dec(std::vector<uint8_t>& msg, uint8_t xor_b0, uint8_t xor_b1);
  void add_r20_to_nibbles(std::vector<uint8_t>& msg, uint8_t r20, uint8_t start, uint8_t length);
  void sub_r20_from_nibbles(std::vector<uint8_t>& msg, uint8_t r20, uint8_t start, uint8_t length);
};

} // namespace elero
