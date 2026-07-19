#include "eleroProtocol.h"

namespace elero {

static const uint8_t flash_table_encode[] = {0x08, 0x02, 0x0d, 0x01, 0x0f, 0x0e, 0x07, 0x05, 0x09, 0x0c, 0x00, 0x0a, 0x03, 0x04, 0x0b, 0x06};
static const uint8_t flash_table_decode[] = {0x0a, 0x03, 0x01, 0x0c, 0x0d, 0x07, 0x0f, 0x06, 0x00, 0x08, 0x0b, 0x0e, 0x09, 0x02, 0x05, 0x04};

static const char *const TAG = "eleroProtocol";

const EleroProtocol::CommandDef EleroProtocol::COMMANDS[14] = {
  {0x6A, 0x00, 0x00},  // Check
  {0x6A, 0x10, 0x00},  // Stop
  {0x6A, 0x20, 0x00},  // Up
  {0x6A, 0x24, 0x00},  // Tilt
  {0x6A, 0x40, 0x00},  // Down
  {0x6A, 0x44, 0x00},  // Int
  {0x6A, 0xE1, 0x00},  // Async
  {0x70, 0x80, 0x00},  // P1
  {0xF8, 0x00, 0x00},  // P2
  {0x78, 0x00, 0x00},  // P3
  {0x78, 0x20, 0x00},  // Pup
  {0x78, 0x40, 0x00},  // Pdown
  {0x78, 0x00, 0x00},  // Pdone
  {0x45, 0x92, 0x08},  // Pdel
};

EleroProtocol::EleroProtocol() {}

const char *EleroProtocol::command_name(CommandIndex cmd) {
  switch (cmd) {
    case CMD_IDX_CHECK:  return "Check";
    case CMD_IDX_STOP:   return "Stop";
    case CMD_IDX_UP:     return "Up";
    case CMD_IDX_TILT:   return "Tilt";
    case CMD_IDX_DOWN:   return "Down";
    case CMD_IDX_INT:    return "Int";
    case CMD_IDX_ASYNC:  return "Async";
    case CMD_IDX_P1:     return "P1";
    case CMD_IDX_P2:     return "P2";
    case CMD_IDX_P3:     return "P3";
    case CMD_IDX_PUP:    return "Pup";
    case CMD_IDX_PDOWN:  return "Pdown";
    case CMD_IDX_PDONE:  return "Pdone";
    case CMD_IDX_PDEL:   return "Pdel";
    default:             return "Unknown";
  }
}

void EleroProtocol::decode_nibbles(std::vector<uint8_t> &msg) {
  for (size_t i = 0; i < msg.size(); i++) {
    uint8_t nh = (msg[i] >> 4) & 0x0F;
    uint8_t nl = msg[i] & 0x0F;
    uint8_t dh = flash_table_decode[nh];
    uint8_t dl = flash_table_decode[nl];
    msg[i] = ((dh << 4) & 0xFF) | (dl & 0xFF);
  }
}

void EleroProtocol::sub_r20_from_nibbles(std::vector<uint8_t> &msg, uint8_t r20, uint8_t start, uint8_t length) {
  for (size_t i = start; i < length; i++) {
    uint8_t d = msg[i];
    uint8_t ln = (d - r20) & 0x0F;
    uint8_t hn = ((d & 0xF0) - (r20 & 0xF0)) & 0xFF;
    msg[i] = hn | ln;
    r20 = (r20 - 0x22) & 0xFF;
  }
}

void EleroProtocol::xor_2byte_in_array_dec(std::vector<uint8_t> &msg, uint8_t xor_b0, uint8_t xor_b1) {
  for (size_t i = 0; i < msg.size(); i += 2) {
    msg[i + 0] = msg[i + 0] ^ xor_b0;
    msg[i + 1] = msg[i + 1] ^ xor_b1;
  }
}

void EleroProtocol::decode_msg(std::vector<uint8_t> &msg) {
  this->decode_nibbles(msg);
  this->sub_r20_from_nibbles(msg, 0xFE, 0, 2);
  this->xor_2byte_in_array_dec(msg, msg[0], msg[1]);
  this->sub_r20_from_nibbles(msg, 0xBA, 2, 8);
}

uint8_t EleroProtocol::count_bits(uint8_t byte) {
  uint8_t ones = 0;
  uint8_t mask = 1;
  for (int i = 0; i < 8; i++) {
    if (mask & byte) {
      ones++;
    }
    mask <<= 1;
  }
  return ones & 0x01;
}

void EleroProtocol::calc_parity(std::vector<uint8_t> &msg) {
  // index is always -1 and exp is not used
  uint8_t p = 0;
  for (size_t i = 0; i < msg.size(); i += 2) {
    uint8_t a = this->count_bits(msg[0 + i]);
    uint8_t b = this->count_bits(msg[1 + i]);
    p |= a ^ b;
    p <<= 1;
  }
  msg[7] = (p << 3) & 0xFF;
}

void EleroProtocol::add_r20_to_nibbles(std::vector<uint8_t> &msg, uint8_t r20, uint8_t start, uint8_t length) {
  for (size_t i = start; i < length; i++) {
    uint8_t d = msg[i];
    uint8_t ln = (d + r20) & 0x0F;
    uint8_t hn = ((d & 0xF0) + (r20 & 0xF0)) & 0xFF;
    msg[i] = hn | ln;
    r20 = (r20 - 0x22) & 0xFF;
  }
}

void EleroProtocol::xor_2byte_in_array_enc(std::vector<uint8_t> &msg, uint8_t xor_b0, uint8_t xor_b1) {
  for (size_t i = 2; i < msg.size(); i += 2) {
    msg[i + 0] = msg[i + 0] ^ xor_b0;
    msg[i + 1] = msg[i + 1] ^ xor_b1;
  }
}

void EleroProtocol::encode_nibbles(std::vector<uint8_t> &msg) {
  for (size_t i = 0; i < msg.size(); i++) {
    uint8_t nh = (msg[i] >> 4) & 0x0F;
    uint8_t nl = msg[i] & 0x0F;
    uint8_t dh = flash_table_encode[nh];
    uint8_t dl = flash_table_encode[nl];
    msg[i] = ((dh << 4) & 0xFF) | (dl & 0xFF);
  }
}

void EleroProtocol::encode_msg(std::vector<uint8_t> &msg) {
  uint8_t xor_val0 = msg[0];
  uint8_t xor_val1 = msg[1];
  this->calc_parity(msg);
  this->add_r20_to_nibbles(msg, 0xFE, 0, 8);
  this->xor_2byte_in_array_enc(msg, xor_val0, xor_val1);
  this->encode_nibbles(msg);
}

bool EleroProtocol::interpret_msg(const uint8_t *msg, uint16_t msg_len, InterpretedMsg &result) {
  if (msg_len < 20) {
    result.valid = false;
    return false;
  }
  result.length = msg[1];
  result.cnt = msg[2];
  result.typ = msg[3];
  result.chl = msg[7];
  result.src[0] = msg[8];
  result.src[1] = msg[9];
  result.src[2] = msg[10];
  result.bwd[0] = msg[11];
  result.bwd[1] = msg[12];
  result.bwd[2] = msg[13];
  result.fwd[0] = msg[14];
  result.fwd[1] = msg[15];
  result.fwd[2] = msg[16];
  result.dest_count = msg[17];
  result.dests.clear();
  uint8_t dests_len = 0;
  for (uint8_t i = 0; i < result.dest_count; i++) {
    if (result.typ > 0x60) {
      result.dests.push_back({msg[18 + i * 3], msg[19 + i * 3], msg[20 + i * 3]});
      dests_len = result.dest_count * 3;
    } else {
      result.dests.push_back({msg[18 + i], 0, 0});
      dests_len = result.dest_count;
    }
  }
  result.dest_len = dests_len;
  result.payload_start = 20 + dests_len;
  if (msg_len < static_cast<uint16_t>(28 + dests_len)) {
    result.valid = false;
    return false;
  }
  std::vector<uint8_t> payload(msg + 20 + dests_len, msg + 28 + dests_len);
  this->decode_msg(payload);
  std::copy(payload.begin(), payload.end(), result.payload);
  if (msg[msg_len - 2] > 127) {
    result.rssi = ((msg[msg_len - 2] - 256) / 2.0f) - 74.0f;
  } else {
    result.rssi = (msg[msg_len - 2] / 2.0f) - 74.0f;
  }
  result.lqi = msg[msg_len - 1] & 0x7F;
  result.crc = msg[msg_len - 1] >> 7;
  result.valid = true;
  return true;
}

std::vector<uint8_t> EleroProtocol::generate_msg(const uint8_t remote_addr[3], uint8_t index, const uint8_t blind_address[3], uint8_t channel, CommandIndex command) {
  std::vector<uint8_t> msg;
  const CommandDef &cmd = COMMANDS[command];
  uint8_t hexcmd = cmd.type;
  if (hexcmd < 0x60) {
    msg.push_back(0x1B);
  } else {
    msg.push_back(0x1D);
  }
  msg.push_back(index);
  msg.push_back(hexcmd);
  msg.push_back(0x10);
  if (command == CMD_IDX_P1 || command == CMD_IDX_P2 || command == CMD_IDX_P3 ||
      command == CMD_IDX_PUP || command == CMD_IDX_PDOWN || command == CMD_IDX_PDONE ||
      command == CMD_IDX_PDEL) {
    msg.push_back(0x00);
  } else {
    msg.push_back(0x05);
  }
  msg.push_back(0x01);
  msg.push_back(channel);
  msg.push_back(remote_addr[0]);
  msg.push_back(remote_addr[1]);
  msg.push_back(remote_addr[2]);
  msg.push_back(remote_addr[0]);
  msg.push_back(remote_addr[1]);
  msg.push_back(remote_addr[2]);
  msg.push_back(remote_addr[0]);
  msg.push_back(remote_addr[1]);
  msg.push_back(remote_addr[2]);
  msg.push_back(0x01);
  if (hexcmd < 0x60) {
    msg.push_back(channel);
    msg.push_back(0x00);
    msg.push_back(0x01);
  } else if (command == CMD_IDX_P1) {
    msg.push_back(channel);
    msg.push_back(0x00);
    msg.push_back(0x00);
    msg.push_back(0x00);
    msg.push_back(0x03);
  } else if (command == CMD_IDX_P2) {
    msg.push_back(blind_address[0]);
    msg.push_back(blind_address[1]);
    msg.push_back(blind_address[2]);
  } else {
    msg.push_back(blind_address[0]);
    msg.push_back(blind_address[1]);
    msg.push_back(blind_address[2]);
    if (command == CMD_IDX_P3) {
      msg.push_back(0x04);
      msg.push_back(0x01);
    } else if (command == CMD_IDX_PDONE) {
      msg.push_back(0x08);
      msg.push_back(0x01);
    } else if (command == CMD_IDX_PUP || command == CMD_IDX_PDOWN) {
      msg.push_back(0x00);
      msg.push_back(0x01);
    } else {
      msg.push_back(0x00);
      msg.push_back(0x04);
    }
  }

  std::vector<uint8_t> payload;
  if (command != CMD_IDX_P2) {
    uint16_t code = (0x0000 - (static_cast<uint16_t>(index) * 0x708F)) & 0xFFFF;
    payload.push_back((code >> 8) & 0xFF);
    payload.push_back(code & 0xFF);
    payload.push_back(cmd.byte1);
    payload.push_back(cmd.byte2);
    payload.push_back(0);
    if (command == CMD_IDX_P1 || command == CMD_IDX_P3) {
      payload.push_back(2);
    } else {
      payload.push_back(0);
    }
    payload.push_back(0);
    payload.push_back(0);
    this->encode_msg(payload);
  } else {
    payload = std::vector<uint8_t>(10, 0);
  }

  msg.insert(msg.end(), payload.begin(), payload.end());
  return msg;
}

std::vector<uint8_t> EleroProtocol::construct_msg(const uint8_t remote_addr[3], const uint8_t blind_address[3], uint8_t channel, CommandIndex command, uint8_t &g_index) {
  std::vector<uint8_t> msg = this->generate_msg(remote_addr, g_index, blind_address, channel, command);
  g_index = (g_index + 1) & 0xFF;
  return msg;
}

}