#pragma once
#include <Arduino.h>
#include <Client.h>

#include <string>

/**
 * @brief Client which reads from the string input and writes to the string output
 */
class MemoryClient : public Client {
 public:
  MemoryClient(const std::string& in = "") : input(in) { setTimeout(10); }

  int connect(IPAddress, uint16_t) override { return online = true; }
  int connect(const char*, uint16_t) override { return online = true; }
  size_t write(uint8_t c) override {
    output += (char)c;
    return 1;
  }
  size_t write(const uint8_t* data, size_t len) override {
    output.append((const char*)data, len);
    return len;
  }
  using Print::write;
  int available() override { return input.size() - pos; }
  int read() override { return available() > 0 ? (uint8_t)input[pos++] : -1; }
  int read(uint8_t* data, size_t len) override {
    size_t count = std::min(len, input.size() - pos);
    memcpy(data, input.data() + pos, count);
    pos += count;
    return count;
  }
  int peek() override { return available() > 0 ? (uint8_t)input[pos] : -1; }
  void flush() override {}
  void stop() override { online = false; }
  uint8_t connected() override { return online; }
  operator bool() override { return online; }

  /// input which has not been consumed yet
  std::string rest() { return input.substr(pos); }

  std::string input;
  std::string output;
  size_t pos = 0;
  bool online = true;
};
