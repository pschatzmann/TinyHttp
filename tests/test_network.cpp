// Tests for the support of different network libraries: the server and client classes
// have the same methods as the ones of the Ethernet and WiFi101 library
#include <Arduino.h>
#include <WiFi.h>

#include <string>

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"
#include "NetUtils.h"
#include "TestUtils.h"

/**
 * @brief Client which is not related to the WiFiClient. We count the existing objects.
 */
class OtherClient : public Client {
 public:
  OtherClient() { count++; }
  OtherClient(const WiFiClient& client) : client(client) { count++; }
  OtherClient(const OtherClient& other) : Client(other), client(other.client) { count++; }
  OtherClient& operator=(const OtherClient&) = default;
  ~OtherClient() { count--; }
  int connect(IPAddress ip, uint16_t port) override { return client.connect(ip, port); }
  int connect(const char* host, uint16_t port) override { return client.connect(host, port); }
  size_t write(uint8_t c) override { return client.write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override { return client.write(data, len); }
  int available() override {
    client.setTimeout(getTimeout());
    return client.available();
  }
  int read() override { return client.read(); }
  int read(uint8_t* data, size_t len) override { return client.read(data, len); }
  int peek() override { return client.peek(); }
  void flush() override { client.flush(); }
  void stop() override { client.stop(); }
  uint8_t connected() override { return client.connected(); }
  operator bool() override { return client; }
  static int count;

 protected:
  WiFiClient client;
};
int OtherClient::count = 0;

/**
 * @brief The port is defined in the constructor and it can not be stopped: like the EthernetServer
 */
class PortServer {
 public:
  PortServer(int port) : port(port) {}
  void begin() { server.begin(port); }
  OtherClient accept() { return OtherClient(server.accept()); }

 protected:
  int port;
  WiFiServer server;
};

/**
 * @brief Server without accept(): like in the WiFi101 library
 */
class AvailableServer {
 public:
  void begin(uint16_t port) { server.begin(port); }
  OtherClient available(uint8_t* status = nullptr) { return OtherClient(server.accept()); }
  void stop() { stopped = true; }
  bool stopped = false;

 protected:
  WiFiServer server;
};

static std::string receive(WiFiClient& client) {
  std::string result;
  uint8_t data[200];
  int len;
  while ((len = client.read(data, sizeof(data))) > 0) result.append((char*)data, len);
  return result;
}

static std::string get(HttpServer& server, int port, const char* path) {
  WiFiClient client;
  client.setTimeout(200);
  client.connect("127.0.0.1", port);
  client.print((std::string("GET ") + path + " HTTP/1.1\r\n\r\n").c_str());
  server.copy();
  return receive(client);
}

static void hello(HttpServer* server, const char*, HttpRequestHandlerLine*) {
  server->reply("text/plain", "hello");
}

TEST(server_with_port_in_constructor) {
  int port = freePort();
  PortServer ethernet(port);
  {
    HttpServer server(ethernet);
    server.on("/x", T_GET, hello);
    server.begin(port);
    CHECK(get(server, port, "/x").find("\r\n\r\nhello") != std::string::npos);
    CHECK(get(server, port, "/y").find(" 404 ") != std::string::npos);
    // only the error is logged
    server.end();
  }
  CHECK_EQ(OtherClient::count, 0);
}

TEST(server_without_accept) {
  int port = freePort();
  AvailableServer other;
  HttpServer server(other);
  server.on("/x", T_GET, hello);
  server.begin(port);
  CHECK(get(server, port, "/x").find("\r\n\r\nhello") != std::string::npos);
  server.end();
  CHECK(other.stopped);
  CHECK_EQ(OtherClient::count, 0);
}

TEST(wifi_and_ethernet_together) {
  // the same callback is used for both networks
  int port1 = freePort();
  WiFiServer wifi;
  HttpServer server1(wifi);
  server1.on("/x", T_GET, hello);
  server1.begin(port1);
  int port2 = freePort();
  PortServer ethernet(port2);
  HttpServer server2(ethernet);
  server2.on("/x", T_GET, hello);
  server2.begin(port2);
  CHECK(get(server1, port1, "/x").find("hello") != std::string::npos);
  CHECK(get(server2, port2, "/x").find("hello") != std::string::npos);
}

TEST(streaming_to_other_client) {
  int port = freePort();
  PortServer ethernet(port);
  {
    HttpServer server(ethernet);
    ExtensionLoggingStream log("/log");
    server.addExtension(log);
    server.begin(port);
    WiFiClient client;
    client.setTimeout(100);
    client.connect("127.0.0.1", port);
    client.print("GET /log HTTP/1.1\r\n\r\n");
    server.copy();
    // the connection is still used by the extension
    CHECK_EQ(OtherClient::count, 1);
    log.println("line");
    CHECK(receive(client).find("line<br>") != std::string::npos);
    client.stop();
    delay(20);
    CHECK(!log.isOpen());
    CHECK_EQ(OtherClient::count, 0);
  }
}

TEST(request_with_other_client) {
  int port = freePort();
  WiFiServer wifi;
  HttpServer server(wifi);
  OtherClient client;
  HttpRequest request(client);
  request.setTimeout(20);
  server.begin(port);
  Url url(("http://127.0.0.1:" + std::to_string(port) + "/x").c_str());
  client.setTimeout(20);
  request.get(url);
  CHECK(request.connected());
}

TEST(pending_clients_are_limited) {
  int port = freePort();
  PortServer ethernet(port);
  HttpServer server(ethernet);
  server.setMaxPendingClients(2);
  server.begin(port);
  WiFiClient clients[4];
  for (auto& client : clients) {
    client.connect("127.0.0.1", port);
    server.copy();
  }
  delay(20);
  CHECK_EQ(OtherClient::count, 2);
  CHECK(!clients[0].connected());
  CHECK(clients[3].connected());
}

TEST(local_ip_can_be_defined) {
  WiFiServer wifi;
  HttpServer server(wifi);
  server.setLocalIP(IPAddress(192, 168, 1, 250));
  CHECK_STR(server.localHost(), "192.168.1.250");
  CHECK(server.localIP() == IPAddress(192, 168, 1, 250));
}

TEST(connection_copies) {
  {
    HttpConnection undefined;
    CHECK(!undefined.isDefined() && !undefined.connected());
    CHECK_EQ(undefined.available(), 0);
    undefined.stop();
    HttpConnection a = OtherClient();
    CHECK_EQ(OtherClient::count, 1);
    HttpConnection b(a), c;
    c = b;
    b = b;
    CHECK(&a.client() == &c.client());
    CHECK_EQ(OtherClient::count, 1);
    a = undefined;
    b = HttpConnection();
    CHECK_EQ(OtherClient::count, 1);
    c = HttpConnection(OtherClient());
    CHECK_EQ(OtherClient::count, 1);
  }
  CHECK_EQ(OtherClient::count, 0);
}

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
