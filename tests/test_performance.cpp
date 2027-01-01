// Tests to identify performance issues. We count memory allocations and network
// writes, because this does not depend on the speed of the computer. The limits for
// the measured times are generous: they only detect fundamental problems.
// This test is built with optimization and without sanitizers.
#include <Arduino.h>
#include <WiFi.h>
#include <assert.h>

#include <atomic>
#include <chrono>
#include <new>
#include <string>
#include <thread>

#include "HttpServer.h"
#include "MemoryClient.h"
#include "NetUtils.h"
#include "TestUtils.h"

static std::atomic<long> allocations{0};
void* operator new(size_t size) {
  allocations++;
  void* result = malloc(size);
  if (result == nullptr) throw std::bad_alloc();
  return result;
}
void* operator new[](size_t size) { return operator new(size); }
void operator delete(void* ptr) noexcept { free(ptr); }
void operator delete[](void* ptr) noexcept { free(ptr); }
void operator delete(void* ptr, size_t) noexcept { free(ptr); }
void operator delete[](void* ptr, size_t) noexcept { free(ptr); }

template <class F>
static long countAllocations(F fn) {
  long start = allocations;
  fn();
  return allocations - start;
}

template <class F>
static double measureMs(F fn) {
  auto start = std::chrono::steady_clock::now();
  fn();
  std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
  return time.count();
}

static void checkMax(const char* file, int line, const char* name, double actual, double max) {
  printf("  %s: %g (max %g)\n", name, actual, max);
  if (actual > max) testFail(file, line, std::string(name) + " is too high");
}
#define CHECK_MAX(name, actual, max) checkMax(__FILE__, __LINE__, name, actual, max)

/**
 * @brief Counts the write calls: each one is a separate network packet or TLS record
 */
class CountingClient : public MemoryClient {
 public:
  using MemoryClient::MemoryClient;
  using MemoryClient::write;
  size_t write(uint8_t c) override {
    writes++;
    return MemoryClient::write(c);
  }
  size_t write(const uint8_t* data, size_t len) override {
    if (len > 0) writes++;
    return MemoryClient::write(data, len);
  }
  int writes = 0;
};

/**
 * @brief Provides the data with a delay
 */
class SlowClient : public MemoryClient {
 public:
  SlowClient(const char* in, unsigned long delayMs)
      : MemoryClient(in), ready(millis() + delayMs) {}
  int available() override { return millis() < ready ? 0 : MemoryClient::available(); }
  unsigned long ready;
};

TEST(vector_push_back) {
  tinyhttp::Vector<int> vector;
  long count = countAllocations([&] {
    for (int j = 0; j < 10000; j++) vector.push_back(j);
  });
  CHECK_MAX("allocations for 10000 entries", count, 50);
}

TEST(str_append) {
  Str str;
  long count = countAllocations([&] {
    for (int j = 0; j < 10000; j++) str += "x";
  });
  CHECK_EQ(str.length(), 10000);
  CHECK_MAX("allocations for 10000 appends", count, 50);
}

TEST(str_replace_all) {
  Str str(std::string(50000, 'a').c_str());
  double ms = measureMs([&] { str.replaceAll("a", "b"); });
  CHECK(str.indexOf("a") == -1);
  CHECK_MAX("ms for 50000 replacements", ms, 100);
}

TEST(header_writes) {
  CountingClient client;
  HttpReplyHeader header;
  header.setValues(200, "OK");
  header.put(CONTENT_LENGTH, 10);
  header.put(CONTENT_TYPE, "text/html");
  header.put(CONNECTION, CON_CLOSE);
  header.write(client);
  CHECK_MAX("network writes for a header", client.writes, 1);
}

TEST(chunk_writes) {
  CountingClient client;
  HttpChunkWriter writer;
  writer.writeChunk(client, "0123456789");
  CHECK_MAX("network writes for a small chunk", client.writes, 1);
  client.writes = 0;
  std::string data(10000, 'x');
  writer.writeChunk(client, data.c_str(), data.size());
  CHECK_MAX("network writes for a big chunk", client.writes, 3);
}

TEST(buffered_writes) {
  CountingClient client;
  char buffer[100];
  HttpBufferedStream out(client, buffer, sizeof(buffer));
  std::string expected;
  for (int j = 0; j < 1000; j++) {
    out.print(j % 10);
    expected += std::to_string(j % 10);
  }
  std::string big(500, 'x');
  out.print(big.c_str());
  out.print("end");
  out.flush();
  CHECK(client.output == expected + big + "end");
  CHECK_MAX("network writes for 1000 characters, big data and end", client.writes, 12);
}

TEST(header_allocations) {
  const char* text =
      "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 10\r\n\r\n";
  HttpReplyHeader header;
  MemoryClient client(text);
  header.read(client);
  // reading the same header again must use the existing memory
  client.pos = 0;
  long count = countAllocations([&] { header.read(client); });
  CHECK_MAX("allocations to read a header again", count, 0);
}

TEST(reply_latency) {
  SlowClient client("HTTP/1.1 200 OK\r\n\r\n", 20);
  HttpReplyHeader header;
  double ms = measureMs([&] { header.read(client); });
  CHECK_EQ(header.statusCode(), 200);
  CHECK_MAX("ms to process a reply which arrives after 20 ms", ms, 60);
}

TEST(line_latency) {
  SlowClient client("line\r\n", 20);
  HttpLineReader reader;
  uint8_t line[20];
  double ms = measureMs([&] { reader.readlnInternal(client, line, 20, false); });
  CHECK_STR((char*)line, "line");
  CHECK_MAX("ms to process a line which arrives after 20 ms", ms, 60);
}

static const size_t BIG_SIZE = 10000000;
static char* big_data = nullptr;

static int startServer() {
  big_data = new char[BIG_SIZE + 1];
  memset(big_data, 'x', BIG_SIZE);
  big_data[BIG_SIZE] = 0;
  static WiFiServer wifi;
  static HttpServer server(wifi);
  int port = freePort();
  server.on("/small", T_GET, "text/plain", "small");
  server.on("/big", T_GET, "text/plain", big_data);
  server.begin(port);
  std::thread([] {
    while (true) server.copy();
  }).detach();
  return port;
}

static size_t load(int port, const char* path) {
  WiFiClient client;
  HttpRequest request(client);
  Url url(("http://127.0.0.1:" + std::to_string(port) + path).c_str());
  request.get(url);
  static uint8_t data[16384];
  size_t total = 0;
  int len;
  while ((len = request.read(data, sizeof(data))) > 0) total += len;
  request.stop();
  return total;
}

TEST(request_time) {
  int port = startServer();
  load(port, "/small");
  double ms = measureMs([&] {
    for (int j = 0; j < 20; j++) CHECK_EQ(load(port, "/small"), 5);
  });
  CHECK_MAX("ms per request", ms / 20, 30);
}

TEST(throughput) {
  int port = startServer();
  size_t size = 0;
  double ms = measureMs([&] { size = load(port, "/big"); });
  CHECK_EQ(size, BIG_SIZE);
  CHECK_MAX("ms for 10 MB", ms, 2000);
}

TEST(post_time) {
  static WiFiServer wifi;
  static HttpServer server(wifi);
  int port = freePort();
  server.on("/form", T_POST, [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
    HttpParameters parameters;
    parameters.parse(server->client(), server->contentLength());
    server->reply("text/plain", parameters.getValue("name"));
  });
  server.begin(port);
  std::thread([] { while (true) server.copy(); }).detach();
  WiFiClient client;
  HttpRequest request(client);
  Url url(("http://127.0.0.1:" + std::to_string(port) + "/form").c_str());
  double ms = measureMs([&] {
    for (int j = 0; j < 10; j++)
      CHECK_EQ(request.post(url, "application/x-www-form-urlencoded", "name=abc"), 200);
  });
  CHECK_MAX("ms per post", ms / 10, 30);
}

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
