// Tests for invalid memory access and memory leaks. Most of these issues are only
// reported when the sanitizers are active (TINYHTTP_SANITIZE=ON)
#include "MemoryClient.h"
#include <assert.h>

#include <utility>

#include "TinyHttp.h"
#include "TinyHttp/Basic/RingBuffer.h"
#include "TestUtils.h"

TEST(str_move_constructor) {
  Str a("abc");
  Str b(std::move(a));
  CHECK_STR(b.c_str(), "abc");
}

TEST(str_move_assignment) {
  Str a("abc");
  Str b("old");
  b = std::move(a);
  CHECK_STR(b.c_str(), "abc");
}

TEST(str_clear_and_reuse) {
  Str str("abc");
  str.clear();
  CHECK(str.isEmpty());
  str = "a longer value";
  CHECK_STR(str.c_str(), "a longer value");
}

TEST(vector_of_str) {
  tinyhttp::Vector<Str> vector(1);
  Str value("abc");
  for (int j = 0; j < 5; j++) vector.push_back(value);
  CHECK_EQ(vector.size(), 5);
  CHECK_STR(vector[0].c_str(), "abc");
}

TEST(vector_erase_str) {
  tinyhttp::Vector<Str> vector(5);
  Str a("a"), b("b");
  vector.push_back(a);
  vector.push_back(b);
  vector.erase(vector.begin());
  CHECK_EQ(vector.size(), 1);
  CHECK_STR(vector[0].c_str(), "b");
}

TEST(ring_buffer_destructor) {
  tinyhttp::RingBuffer buffer(10);
  buffer.write('a');
}

TEST(logger_long_message) {
  MemoryClient out;
  HttpLogger.begin(out, Error);
  std::string text(500, 'x');
  HttpLogger.log(Error, "%s", text.c_str());
  CHECK(out.output.find("xxx") != std::string::npos);
}

TEST(register_redirect) {
  WiFiServer wifi;
  HttpServer server(wifi);
  Url url("http://host/target");
  server.on("/from", T_GET, url);
}

TEST(register_tunnel) {
  WiFiServer wifi;
  HttpServer server(wifi);
  HttpTunnel tunnel("http://host/target");
  server.on("/from", T_GET, tunnel);
}

TEST(server_local_host) {
  WiFiServer wifi;
  HttpServer server(wifi);
  std::string host = server.localHost();
  CHECK(std::count(host.begin(), host.end(), '.') == 3);
}

static __attribute__((noinline)) void useList() {
  tinyhttp::List<int> list;
  for (int j = 0; j < 10; j++) list.push_back(j);
}
TEST(list_leak) { CHECK_NO_LEAK(useList); }

static __attribute__((noinline)) void useTicker() {
  Ticker ticker;
  for (int j = 0; j < 10; j++) ticker.schedule(10, [](void*) {});
}
TEST(ticker_leak) { CHECK_NO_LEAK(useTicker); }

static __attribute__((noinline)) void useParameters() {
  MemoryClient client("a=1&b=2&a=3");
  HttpParameters parameters;
  parameters.parse(client);
}
TEST(parameters_leak) { CHECK_NO_LEAK(useParameters); }

static __attribute__((noinline)) void useHeader() {
  HttpReplyHeader header;
  for (int j = 0; j < 10; j++) header.put(std::to_string(j).c_str(), j);
}
TEST(header_leak) { CHECK_NO_LEAK(useHeader); }

static __attribute__((noinline)) void useServer() {
  WiFiServer wifi;
  HttpServer server(wifi);
  server.on("/a", T_GET, "text/plain", "a");
  server.on("/b", T_GET, [](HttpServer*, const char*, HttpRequestHandlerLine*) {});
  server.rewrite("/", "/a");
}
TEST(server_leak) { CHECK_NO_LEAK(useServer); }

static void useStr() {
  Str a("first");
  Str b(a);
  a += " and a much longer text, so that the memory needs to grow";
  b = static_cast<Str&&>(a);
  a.swap(b);
  b.clear();
  tinyhttp::Vector<Str> vector;
  for (int j = 0; j < 50; j++) vector.push_back(a);
  vector.erase(vector.begin() + 10);
  tinyhttp::Vector<Str> copy(vector);
  copy.shrink_to_fit();
  copy.resize(3);
  CHECK_STR(copy[2].c_str(), a.c_str());
}
TEST(str_leak) { CHECK_NO_LEAK(useStr); }

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
