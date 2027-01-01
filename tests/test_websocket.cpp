// Tests for the WebSocket server and client
#include <Arduino.h>
#include <WiFi.h>

#include <string>
#include <thread>
#include <atomic>
#include <vector>

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"
#include "NetUtils.h"
#include "TestUtils.h"

using std::string;

/**
 * @brief Makes the internal helper functions available for the tests
 */
struct Utils : public HttpWebSocket {
  static Str base64(const uint8_t* data, int len) { return HttpBase64::encode(data, len); }
  using HttpWebSocket::isUTF8;
  static bool listContains(const char* list, const char* value) { return HttpHeader::listContains(list, value); }
};

// ---- events of the server and client

static std::vector<string> events;       // server
static std::vector<string> clientEvents; // client

static string text(HttpWebSocketMessage& msg) {
  return (msg.is_text ? "text:" : "binary:") + string((const char*)msg.data, msg.length);
}

/**
 * @brief Server with an echo: loop() processes the server until the condition is true
 */
struct EchoServer {
  int port = freePort();
  WiFiServer wifi;
  HttpServer server{wifi};
  ExtensionWebSocket ws{"/ws"};

  EchoServer() {
    ws.onOpen([](HttpWebSocket& ws) { events.push_back("open"); });
    ws.onMessage([](HttpWebSocket& ws, HttpWebSocketMessage& msg) {
      events.push_back(text(msg));
      if (msg.is_text) ws.sendText(msg.c_str(), msg.length);
      else ws.sendBinary(msg.data, msg.length);
    });
    ws.onClose([](HttpWebSocket& ws, int code, const char* reason) {
      events.push_back("close:" + std::to_string(code) + ":" + reason);
    });
    server.setNoConnectDelay(1);
    server.on("/hello", T_GET, "text/plain", "hello");
    server.addExtension(ws);
    server.begin(port);
  }
  string url(const char* path = "/ws") { return "ws://127.0.0.1:" + std::to_string(port) + path; }
  template <class F>
  bool loopUntil(F condition, unsigned long ms = 5000) {
    unsigned long start = millis();
    while (!condition()) {
      if (millis() - start > ms) return false;
      server.copy();
    }
    return true;
  }
  void loop(int count = 3) { for (int j = 0; j < count; j++) server.copy(); }
};

/**
 * @brief Client which sends individual frames, so that we can also test invalid data
 */
struct RawClient {
  WiFiClient client;
  string received;

  string handshake(EchoServer& s, const char* path = "/ws", const char* extra = "", const char* version = "13",
                   const char* key = "dGhlIHNhbXBsZSBub25jZQ==") {
    client.connect("127.0.0.1", s.port);
    client.setTimeout(1);
    string req = string("GET ") + path + " HTTP/1.1\r\nHost: x\r\nUpgrade: WebSocket\r\nConnection: keep-alive, Upgrade\r\n" +
                 "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: " + version + "\r\n" + extra + "\r\n";
    client.print(req.c_str());
    s.loopUntil([&] { read(); return received.find("\r\n\r\n") != string::npos; });
    size_t end = received.find("\r\n\r\n") + 4;
    string result = received.substr(0, end);
    received.erase(0, end);
    return result;
  }
  void read() {
    uint8_t data[1000];
    int len;
    while (client.available() > 0 && (len = client.read(data, sizeof(data))) > 0) received.append((char*)data, len);
  }
  static string frame(int first, const string& data, bool masked = true) {
    string r(1, (char)first);
    int bit = masked ? 0x80 : 0;
    if (data.size() < 126) r += (char)(bit | data.size());
    else { r += (char)(bit | 126); r += (char)(data.size() >> 8); r += (char)data.size(); }
    const char mask[] = {1, 2, 3, 4};
    if (masked) r.append(mask, 4);
    for (size_t j = 0; j < data.size(); j++) r += (char)(data[j] ^ (masked ? mask[j & 3] : 0));
    return r;
  }
  void send(const string& data) { client.write((const uint8_t*)data.data(), data.size()); }
  // sends the frames and expects that the connection is closed with the code
  bool closesWith(EchoServer& s, const string& data, int code) {
    received = "";
    send(data);
    string expected = string("\x88");
    s.loopUntil([&] { read(); return !client.connected() && client.available() <= 0; }, 3000);
    size_t pos = received.find(expected);
    if (pos == string::npos || received.size() < pos + 4) return false;
    return ((uint8_t)received[pos + 2] << 8 | (uint8_t)received[pos + 3]) == code;
  }
};

// ---- helper functions

TEST(accept_key) {
  // example of the RFC
  CHECK_STR(Utils::acceptKey("dGhlIHNhbXBsZSBub25jZQ==").c_str(), "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
}

TEST(sha1) {
  auto hash = [](const string& in) {
    HttpSHA1 sha;
    sha.update((const uint8_t*)in.data(), in.size());
    uint8_t out[20];
    sha.finish(out);
    string r;
    char hex[3];
    for (auto c : out) { snprintf(hex, 3, "%02x", c); r += hex; }
    return r;
  };
  CHECK_STR(hash("").c_str(), "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK_STR(hash("abc").c_str(), "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK_STR(hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").c_str(),
            "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  CHECK_STR(hash(string(1000000, 'a')).c_str(), "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
}

TEST(base64) {
  auto enc = [](const char* in) { return string(Utils::base64((const uint8_t*)in, strlen(in)).c_str()); };
  CHECK(enc("f") == "Zg==");
  CHECK(enc("fo") == "Zm8=");
  CHECK(enc("foo") == "Zm9v");
  CHECK(enc("foobar") == "Zm9vYmFy");
  CHECK_EQ(Utils::createKey().length(), 24);
  CHECK(!(string(Utils::createKey().c_str()) == Utils::createKey().c_str()));
}

TEST(utf8) {
  auto ok = [](const string& in) { return Utils::isUTF8((const uint8_t*)in.data(), in.size()); };
  CHECK(ok("") && ok("abc") && ok("\xc3\xa4") && ok("\xe2\x82\xac") && ok("\xf0\x9f\x98\x80"));
  CHECK(!ok("\xc3") && !ok("\x80") && !ok("\xc0\x80") && !ok("\xed\xa0\x80") && !ok("\xf4\x90\x80\x80"));
  CHECK(!ok("\xe0\x80\x80") && !ok("\xf0\x80\x80\x80") && !ok("\xff") && !ok("\xe2\x82"));
}

TEST(list_contains) {
  CHECK(Utils::listContains("keep-alive, Upgrade", "upgrade"));
  CHECK(Utils::listContains(" a ,b", "a"));
  CHECK(!Utils::listContains("upgraded", "upgrade"));
  CHECK(!Utils::listContains("", "a") && !Utils::listContains(nullptr, "a") && !Utils::listContains("a,,b", ""));
}

// ---- server

TEST(server_handshake) {
  EchoServer s;
  RawClient c;
  string reply = c.handshake(s);
  CHECK(reply.find("HTTP/1.1 101 ") == 0);
  CHECK(reply.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != string::npos);
  CHECK(reply.find("Sec-WebSocket-Protocol") == string::npos);
  CHECK_EQ(s.ws.clientCount(), 1);
}

TEST(server_refuses_invalid_handshake) {
  EchoServer s;
  string reply;
  { RawClient c; reply = c.handshake(s, "/ws", "", "8"); }
  CHECK(reply.find(" 426 ") != string::npos && reply.find("Sec-WebSocket-Version: 13") != string::npos);
  { RawClient c; CHECK(c.handshake(s, "/ws", "", "13", "abc").find(" 400 ") != string::npos); }
  { RawClient c; CHECK(c.handshake(s, "/other").find(" 404 ") != string::npos); }
  // regular request
  HttpRequest request;
  Url url(("http://127.0.0.1:" + std::to_string(s.port) + "/ws").c_str());
  std::atomic<bool> done{false};
  int status = 0;
  std::thread t([&] { status = request.get(url); done = true; });
  s.loopUntil([&] { return done.load(); });
  t.join();
  CHECK_EQ(status, 426);
  CHECK_EQ(s.ws.clientCount(), 0);
  CHECK(events.empty());
}

TEST(server_accept_callback) {
  EchoServer s;
  s.ws.onAccept([](HttpServer& server, const char* path) {
    const char* origin = server.requestHeader().get("Origin");
    return origin != nullptr && strcmp(origin, "http://ok") == 0 && strstr(path, "token=1") != nullptr;
  });
  { RawClient c; CHECK(c.handshake(s, "/ws?token=1", "Origin: http://bad\r\n").find(" 403 ") != string::npos); }
  { RawClient c; CHECK(c.handshake(s, "/ws?token=1", "Origin: http://ok\r\n").find(" 101 ") != string::npos); }
}

TEST(server_protocol) {
  EchoServer s;
  s.ws.setProtocol("chat");
  { RawClient c; CHECK(c.handshake(s, "/ws", "Sec-WebSocket-Protocol: x, chat\r\n").find("Sec-WebSocket-Protocol: chat\r\n") != string::npos); }
  { RawClient c; CHECK(c.handshake(s, "/ws", "Sec-WebSocket-Protocol: x\r\n").find("Sec-WebSocket-Protocol") == string::npos); }
}

TEST(server_max_clients) {
  EchoServer s;
  s.ws.setMaxClients(1);
  RawClient a, b, c;
  CHECK(a.handshake(s).find(" 101 ") != string::npos);
  CHECK(b.handshake(s).find(" 503 ") != string::npos);
  a.client.stop();
  CHECK(s.loopUntil([&] { return s.ws.clientCount() == 0; }));
  CHECK(c.handshake(s).find(" 101 ") != string::npos);
}

TEST(server_frames) {
  EchoServer s;
  RawClient c;
  c.handshake(s);
  // message in 3 frames with a ping in between, sent byte by byte
  string data = RawClient::frame(0x01, "Hel") + RawClient::frame(0x89, "p") + RawClient::frame(0x00, "") + RawClient::frame(0x80, "lo");
  for (char ch : data) c.send(string(1, ch));
  string expected = string("\x8a\x01p") + "\x81\x05Hello";
  CHECK(s.loopUntil([&] { c.read(); return c.received.size() >= expected.size(); }));
  CHECK(c.received == expected);
  // empty message and multiple messages in one packet
  c.received = "";
  c.send(RawClient::frame(0x81, "") + RawClient::frame(0x82, string("\0\x01", 2)) + RawClient::frame(0x8a, "unexpected pong"));
  expected = string("\x81\x00\x82\x02\x00\x01", 6);
  CHECK(s.loopUntil([&] { c.read(); return c.received.size() >= expected.size(); }));
  CHECK(c.received == expected);
  // close is confirmed with the same code
  CHECK(c.closesWith(s, RawClient::frame(0x88, "\x0f\xa0" "bye"), 4000));
  s.loop();
  CHECK(!events.empty() && events.back() == "close:4000:bye");
  CHECK_EQ(events.size(), 5);
}

TEST(server_data_together_with_handshake) {
  EchoServer s;
  RawClient c;
  c.client.connect("127.0.0.1", s.port);
  c.client.setTimeout(1);
  c.send("GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
         "Sec-WebSocket-Version: 13\r\n\r\n" + RawClient::frame(0x81, "first"));
  CHECK(s.loopUntil([&] { c.read(); return c.received.find("\x81\x05" "first") != string::npos; }));
}

TEST(server_closes_on_protocol_errors) {
  EchoServer s;
  s.ws.setMaxMessageLength(100);
  auto check = [&](const string& data, int code) {
    RawClient c;
    c.handshake(s);
    return c.closesWith(s, data, code);
  };
  CHECK(check(RawClient::frame(0x81, "not masked", false), 1002));
  CHECK(check(RawClient::frame(0xC1, "reserved bit"), 1002));
  CHECK(check(RawClient::frame(0x83, "reserved code"), 1002));
  CHECK(check(RawClient::frame(0x80, "nothing to continue"), 1002));
  CHECK(check(RawClient::frame(0x01, "a") + RawClient::frame(0x81, "not continued"), 1002));
  CHECK(check(RawClient::frame(0x09, "ping fragment"), 1002));
  CHECK(check(RawClient::frame(0x89, string(126, 'x')), 1002));
  CHECK(check(RawClient::frame(0x88, "\x03"), 1002));
  CHECK(check(RawClient::frame(0x88, "\x03\xed"), 1002));  // 1005
  CHECK(check(RawClient::frame(0x81, "\xff"), 1007));
  CHECK(check(RawClient::frame(0x81, string(101, 'x')), 1009));
  CHECK(check(RawClient::frame(0x01, string(60, 'x')) + RawClient::frame(0x80, string(41, 'x')), 1009));
  // length of 2^63
  CHECK(check(string("\x82\xff\x80\0\0\0\0\0\0\0\1\2\3\4", 14), 1009));
  s.loop();
  CHECK_EQ(s.ws.clientCount(), 0);
  // exactly the limit
  RawClient c;
  c.handshake(s);
  events.clear();
  c.send(RawClient::frame(0x81, string(100, 'x')));
  CHECK(s.loopUntil([&] { return !events.empty(); }));
  CHECK(events[0] == "text:" + string(100, 'x'));
}

TEST(server_lost_connection) {
  EchoServer s;
  RawClient c;
  c.handshake(s);
  c.client.stop();
  CHECK(s.loopUntil([&] { return events.size() == 2; }));
  CHECK(events.back() == "close:1006:");
}

TEST(server_ping_detects_dead_clients) {
  EchoServer s;
  s.ws.setPingInterval(1000);
  RawClient c;
  c.handshake(s);
  // a client which answers stays connected
  for (int j = 0; j < 2; j++) {
    c.received = "";
    CHECK(s.loopUntil([&] { c.read(); return c.received.find(string("\x89\0", 2)) != string::npos; }));
    c.send(RawClient::frame(0x8a, ""));
  }
  s.loop();
  CHECK_EQ(s.ws.clientCount(), 1);
  // no reply
  CHECK(s.loopUntil([&] { return events.size() == 2; }, 5000));
  CHECK(events.back() == "close:1006:");
}

TEST(server_broadcast_and_http) {
  EchoServer s;
  RawClient a, b;
  a.handshake(s);
  b.handshake(s);
  CHECK_EQ(s.ws.sendText("all"), 2);
  CHECK(s.loopUntil([&] { a.read(); b.read(); return a.received == "\x81\x03" "all" && b.received == a.received; }));
  // the other requests still work
  WiFiClient http;
  http.connect("127.0.0.1", s.port);
  http.setTimeout(1);
  http.print("GET /hello HTTP/1.1\r\n\r\n");
  string r;
  CHECK(s.loopUntil([&] { while (http.available() > 0) r += (char)http.read(); return r.find("hello") != string::npos; }));
  CHECK_EQ(s.ws.clientCount(), 2);
}

TEST(extension_destroyed_with_open_client) {
  int port = freePort();
  WiFiServer wifi;
  HttpServer server(wifi);
  server.begin(port);
  WiFiClient client;
  {
    ExtensionWebSocket ws("/ws");
    server.addExtension(ws);
    client.connect("127.0.0.1", port);
    client.setTimeout(1);
    client.print("GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
    for (int j = 0; j < 20 && ws.clientCount() == 0; j++) server.copy();
    CHECK_EQ(ws.clientCount(), 1);
  }
  server.copy();
  string r;
  for (int j = 0; j < 50; j++) while (client.available() > 0) r += (char)client.read();
  CHECK(r.find("\x88\x02\x03\xe9") != string::npos);  // 1001
  CHECK(!client.connected());
}

// ---- client

/**
 * @brief Executes the server in a separate thread: the client can then be used like in a sketch
 */
struct ThreadServer : public EchoServer {
  std::atomic<bool> active{true};
  std::thread thread{[this] { while (active) server.copy(); }};
  ~ThreadServer() {
    active = false;
    thread.join();
  }
};

static void record(HttpWebSocketClient& client) {
  client.onOpen([](HttpWebSocket&) { clientEvents.push_back("open"); });
  client.onMessage([](HttpWebSocket&, HttpWebSocketMessage& msg) { clientEvents.push_back(text(msg)); });
  client.onClose([](HttpWebSocket&, int code, const char* reason) { clientEvents.push_back("close:" + std::to_string(code) + ":" + reason); });
}

static bool waitEvents(HttpWebSocketClient& client, size_t count, unsigned long ms = 5000) {
  unsigned long start = millis();
  while (clientEvents.size() < count && millis() - start < ms) client.loop();
  return clientEvents.size() >= count;
}

TEST(client_echo) {
  ThreadServer s;
  HttpWebSocketClient client;
  record(client);
  CHECK(client.begin(s.url().c_str()));
  CHECK(client.isOpen());
  CHECK(client.sendText("hello"));
  CHECK(client.sendBinary("\0\1", 2));
  CHECK(client.sendText(""));
  CHECK(waitEvents(client, 4));
  CHECK(clientEvents[0] == "open" && clientEvents[1] == "text:hello");
  CHECK(clientEvents[2] == string("binary:\0\1", 9) && clientEvents[3] == "text:");
  client.end();
  CHECK(!client.isOpen() && !client.sendText("x"));
  CHECK(clientEvents.back() == "close:1000:");
}

TEST(client_message_sizes) {
  ThreadServer s;
  s.ws.setMaxMessageLength(100000);
  HttpWebSocketClient client;
  client.setMaxMessageLength(100000);
  record(client);
  CHECK(client.begin(s.url().c_str()));
  size_t count = 1;
  // limits of the length encoding and of our buffers
  for (int len : {1, 125, 126, 127, 241, 242, 243, 248, 249, 255, 256, 257, 511, 512, 1000, 65535, 65536, 100000}) {
    string data;
    for (int j = 0; j < len; j++) data += (char)(j * 7);
    CHECK(client.sendBinary(data.data(), data.size()));
    CHECK(waitEvents(client, ++count));
    CHECK(clientEvents.back() == "binary:" + data);
  }
  CHECK(client.isOpen());
}

TEST(client_handshake_errors) {
  ThreadServer s;
  HttpWebSocketClient client;
  record(client);
  CHECK(!client.begin(s.url("/hello").c_str()));
  CHECK_EQ(client.reply().statusCode(), 200);
  CHECK(!client.begin(s.url("/missing").c_str()));
  CHECK_EQ(client.reply().statusCode(), 404);
  CHECK(!client.begin("http://127.0.0.1/"));
  CHECK(!client.begin(nullptr));
  CHECK(!client.begin(("ws://127.0.0.1:" + std::to_string(freePort())).c_str()));
  CHECK(!client.loop());
  CHECK(clientEvents.empty());
}

TEST(client_header_and_protocol) {
  ThreadServer s;
  s.ws.setProtocol("chat");
  s.ws.onAccept([](HttpServer& server, const char*) {
    const char* auth = server.requestHeader().get("Authorization");
    return auth != nullptr && strcmp(auth, "Bearer 1") == 0;
  });
  HttpWebSocketClient client;
  client.setProtocol("v1, chat");
  CHECK(!client.begin(s.url().c_str()));
  CHECK_EQ(client.reply().statusCode(), 403);
  client.setHeader("Authorization", "Bearer 1");
  // the header is used for each connection
  for (int j = 0; j < 2; j++) {
    CHECK(client.begin(s.url().c_str()));
    CHECK_STR(client.reply().get("Sec-WebSocket-Protocol"), "chat");
  }
}

TEST(client_closed_by_server_and_reconnect) {
  ThreadServer s;
  s.ws.onMessage([](HttpWebSocket& ws, HttpWebSocketMessage& msg) { ws.close(4001, "restart"); });
  HttpWebSocketClient client;
  client.setReconnect(50);
  record(client);
  CHECK(client.begin(s.url().c_str()));
  client.sendText("x");
  CHECK(waitEvents(client, 3));
  CHECK(clientEvents[1] == "close:4001:restart" && clientEvents[2] == "open");
  client.end();
  CHECK(!client.loop());
  delay(100);
  CHECK(!client.loop());
}

TEST(client_restart_in_callback) {
  ThreadServer s;
  static HttpWebSocketClient* p_client;
  static string url;
  HttpWebSocketClient client;
  p_client = &client;
  url = s.url();
  record(client);
  client.onMessage([](HttpWebSocket& ws, HttpWebSocketMessage& msg) {
    clientEvents.push_back(text(msg));
    if (!strcmp(msg.c_str(), "again")) p_client->begin(url.c_str());
  });
  CHECK(client.begin(url.c_str()));
  client.sendText("again");
  client.sendText("ignored");
  CHECK(waitEvents(client, 4));
  CHECK(clientEvents[1] == "text:again" && clientEvents[2].find("close:1000") == 0 && clientEvents[3] == "open");
  client.sendText("new");
  CHECK(waitEvents(client, 5));
  CHECK(clientEvents[4] == "text:new");
}

TEST(own_client) {
  ThreadServer s;
  WiFiClient wifi_client;
  HttpWebSocketClient client(wifi_client);
  record(client);
  CHECK(client.begin(s.url().c_str()));
  client.sendText("own");
  CHECK(waitEvents(client, 2));
  CHECK(clientEvents[1] == "text:own");
}

static void sessionCycle() {
  ThreadServer s;
  for (int j = 0; j < 3; j++) {
    HttpWebSocketClient client;
    client.onMessage([](HttpWebSocket& ws, HttpWebSocketMessage& msg) { ws.close(); });
    client.begin(s.url().c_str());
    client.sendText("x");
    while (client.loop());
  }
  events.clear();
  events.shrink_to_fit();
}
TEST(no_leak) { CHECK_NO_LEAK(sessionCycle); }

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
