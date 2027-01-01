// End to end tests: HttpRequest against a HttpServer on the local computer
#include <Arduino.h>
#include <WiFi.h>
#include <assert.h>

#include <string>
#include <thread>

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"
#include "TinyHttp/Utils/WebCopy.h"
#include "MemoryClient.h"
#include "NetUtils.h"
#include "TestUtils.h"

static int port = 0;
static void startServer();

/**
 * @brief Executes requests with a new connection
 */
struct TestRequest {
  WiFiClient client;
  HttpRequest request{client};
  Url url;

  TestRequest(const char* path) {
    startServer();
    client.setTimeout(1000);
    url.setUrl(("http://127.0.0.1:" + std::to_string(port) + path).c_str());
  }
  ~TestRequest() { request.stop(); }

  // reads until the server has closed the connection or all chunks were read
  std::string body() {
    std::string result;
    uint8_t data[100];
    int len;
    while ((len = request.read(data, sizeof(data))) > 0)
      result.append((char*)data, len);
    return result;
  }
};

static void setupServer(HttpServer& server) {
  server.on("/hello", T_GET, "text/plain", "Hello World");
  server.on("/files/*", T_GET,
            [](HttpServer* server, const char* path, HttpRequestHandlerLine*) {
              server->reply("text/plain", path);
            });
  server.on("/callback", T_GET,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              server->reply("text/plain", [](Stream& out) { out.print("streamed"); });
            });
  server.on("/chunked", T_GET,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              server->replyChunked("text/plain");
              HttpChunkWriter writer;
              writer.writeChunk(server->client(), "first,");
              writer.writeChunk(server->client(), std::string(300, 'x').c_str());
              writer.writeEnd(server->client());
              server->endClient();
            });
  // replies with the value of the parameter name
  auto form = [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
    HttpParameters parameters;
    parameters.parse(server->client(), server->contentLength());
    const char* name = parameters.getValue("name");
    server->reply("text/plain", name == nullptr ? "?" : name, 201, "Created");
  };
  server.on("/form", T_POST, form);
  server.on("/form", T_PUT, form);
  server.on("/item", T_DELETE,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              server->replyOK();
            });
  server.on("/json", T_GET, "application/json",
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              server->reply("application/json", "{}");
            });
  server.on("/stream", T_GET,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              MemoryClient data(std::string(3000, 's'));
              server->reply("text/plain", data, 3000);
            });
  server.on("/chunked-stream", T_GET,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              MemoryClient data(std::string(3000, 's'));
              server->replyChunked("text/plain", data);
            });
  static Url redirect("http://host/target");
  server.on("/redirect", T_GET, redirect);
  server.rewrite("/", "/hello");
}

// Each test is a separate process, which ends without any cleanup: so the
// server just runs in a thread until the end of the test
static void startServer() {
  if (port != 0) return;
  port = freePort();
  static WiFiServer wifi;
  static HttpServer server(wifi);
  setupServer(server);
  server.begin(port);
  std::thread([] {
    while (true) server.copy();
  }).detach();
}

TEST(get) {
  TestRequest test("/hello");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.request.reply().get(CONTENT_TYPE), "text/plain");
  CHECK_STR(test.request.reply().get(CONTENT_LENGTH), "11");
  CHECK_STR(test.body().c_str(), "Hello World");
}

TEST(rewrite) {
  TestRequest test("/");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.body().c_str(), "Hello World");
}

TEST(wildcard_and_query) {
  TestRequest test("/files/a/b.txt?x=1");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.body().c_str(), "/files/a/b.txt?x=1");
}

TEST(query_is_ignored_to_find_handler) {
  TestRequest test("/hello?x=1");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.body().c_str(), "Hello World");
}

TEST(reply_with_callback) {
  TestRequest test("/callback");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.body().c_str(), "streamed");
}

TEST(not_found) {
  TestRequest test("/missing");
  CHECK_EQ(test.request.get(test.url), 404);
  CHECK_STR(test.request.reply().statusMessage(), "Page Not Found");
}

TEST(wrong_method) {
  TestRequest test("/hello");
  CHECK_EQ(test.request.del(test.url), 404);
}

TEST(chunked) {
  TestRequest test("/chunked");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK(test.request.reply().isChunked());
  CHECK(test.body() == "first," + std::string(300, 'x'));
}

TEST(post) {
  TestRequest test("/form");
  CHECK_EQ(test.request.post(test.url, "application/x-www-form-urlencoded",
                             "id=1&name=Joe+Doe"), 201);
  CHECK_STR(test.request.reply().statusMessage(), "Created");
  CHECK_STR(test.body().c_str(), "Joe Doe");
}

TEST(put) {
  TestRequest test("/form");
  CHECK_EQ(test.request.put(test.url, "application/x-www-form-urlencoded",
                            "name=abc"), 201);
  CHECK_STR(test.body().c_str(), "abc");
}

TEST(del) {
  TestRequest test("/item");
  CHECK_EQ(test.request.del(test.url), 200);
}

TEST(handler_mime_must_match) {
  TestRequest ok("/json");
  CHECK_EQ(ok.request.get(ok.url, "application/json"), 200);
  TestRequest other("/json");
  CHECK_EQ(other.request.get(other.url, "text/html"), 404);
}

TEST(reply_with_stream) {
  TestRequest test("/stream");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK_STR(test.request.reply().get(CONTENT_LENGTH), "3000");
  CHECK(test.body() == std::string(3000, 's'));
}

TEST(chunked_reply_with_stream) {
  TestRequest test("/chunked-stream");
  CHECK_EQ(test.request.get(test.url), 200);
  CHECK(test.body() == std::string(3000, 's'));
}

TEST(connection_header) {
  // the server always closes the connection
  TestRequest test("/hello");
  test.request.get(test.url);
  const char* connection = test.request.reply().get(CONNECTION);
  CHECK(connection == nullptr || strcmp(connection, "keep-alive") != 0);
}

TEST(default_client_supports_http) {
  TestRequest test("/hello");
  HttpRequest request;
  CHECK_EQ(request.get(test.url), 200);
}

TEST(redirect) {
  TestRequest test("/redirect");
  CHECK_EQ(test.request.get(test.url), 301);
  CHECK_STR(test.request.reply().get(LOCATION), "http://host/target");
  CHECK(test.request.reply().get("X-Forwarded-Host") != nullptr);
}

TEST(tunnel) {
  TestRequest target("/hello");
  // second server which forwards the requests to the first one
  WiFiServer wifi;
  HttpServer server(wifi);
  HttpTunnel tunnel(target.url.url(), "text/plain");
  server.on("/tunnel", T_GET, tunnel);
  int tunnel_port = freePort();
  server.begin(tunnel_port);
  WiFiClient client;
  client.setTimeout(1000);
  client.connect("127.0.0.1", tunnel_port);
  client.print("GET /tunnel HTTP/1.1\r\n\r\n");
  server.copy();
  std::string result;
  uint8_t data[200];
  int len;
  while ((len = client.read(data, sizeof(data))) > 0) result.append((char*)data, len);
  CHECK(result.find("200") != std::string::npos);
  CHECK(result.find("\r\n\r\nHello World") != std::string::npos);
}

// sends the request to a server in this thread and provides the reply
static std::string reply(HttpServer& server, WiFiServer& wifi, const std::string& request) {
  int port = freePort();
  server.begin(port);
  WiFiClient client;
  client.setTimeout(1000);
  client.connect("127.0.0.1", port);
  client.print(request.c_str());
  server.copy();
  std::string result;
  uint8_t data[200];
  int len;
  while ((len = client.read(data, sizeof(data))) > 0) result.append((char*)data, len);
  return result;
}

TEST(mime_with_parameters) {
  auto ok = [](HttpServer* server, const char*, HttpRequestHandlerLine*) { server->replyOK(); };
  struct {
    const char* handler;
    const char* accept;
    bool expected;
  } cases[] = {
      {"text/html; charset=UTF-8", "text/html", true},
      {"text/html", "text/html;q=0.9", true},
      {"text/html", "image/png, Text/HTML", true},
      {"text/html", "image/png,text/*;q=0.5", true},
      {"text/html", "image/png,*/*;q=0.1", true},
      {"text/*", "text/css", true},
      {"text/html", "image/png", false},
      {"text/html", "text/htmlx", false},
      {"text/html", "image/*", false},
      {"application/xml", "application/xhtml+xml", false},
  };
  for (auto& test : cases) {
    WiFiServer wifi;
    HttpServer server(wifi);
    server.on("/x", T_GET, test.handler, ok);
    bool found = reply(server, wifi, std::string("GET /x HTTP/1.1\r\nAccept: ") + test.accept +
                                         "\r\n\r\n").find(" 200 ") != std::string::npos;
    if (found != test.expected) printf("  %s - %s\n", test.handler, test.accept);
    CHECK_EQ(found, test.expected);
  }
}

TEST(reply_is_limited_to_size) {
  WiFiServer wifi;
  HttpServer server(wifi);
  server.on("/x", T_GET, [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
    MemoryClient data("0123456789");
    server->reply("text/plain", data, 4);
    CHECK(data.rest() == "456789");
  });
  std::string result = reply(server, wifi, "GET /x HTTP/1.1\r\n\r\n");
  CHECK(result.find("Content-Length: 4\r\n") != std::string::npos);
  CHECK(result.substr(result.find("\r\n\r\n")) == "\r\n\r\n0123");
}

TEST(reply_null) {
  WiFiServer wifi;
  HttpServer server(wifi);
  server.on("/x", T_GET, "text/plain", (const char*)nullptr);
  std::string result = reply(server, wifi, "GET /x HTTP/1.1\r\n\r\n");
  CHECK(result.find("Content-Length: 0\r\n") != std::string::npos);
}

TEST(url_too_long) {
  WiFiServer wifi;
  HttpServer server(wifi);
  server.on("/*", T_GET, "text/plain", "ok");
  std::string path = "/" + std::string(300, 'x');
  std::string request = "GET " + path + " HTTP/1.1\r\n\r\n";
  CHECK(reply(server, wifi, request).find(" 200 ") != std::string::npos);
  WiFiServer wifi1;
  HttpServer limited(wifi1);
  limited.on("/*", T_GET, "text/plain", "ok");
  limited.setMaxHeaderLineLength(200);
  CHECK(reply(limited, wifi1, request).find(" 414 ") != std::string::npos);
}

TEST(paths_are_copied) {
  WiFiServer wifi;
  HttpServer server(wifi);
  char path[] = "/path", mime[] = "text/plain", from[] = "/from", to[] = "/path";
  server.on(path, T_GET, mime, "ok");
  server.rewrite(from, to);
  for (char* str : {path, mime, from, to}) str[1] = '?';
  std::string result = reply(server, wifi, "GET /from HTTP/1.1\r\n\r\n");
  CHECK(result.find("text/plain") != std::string::npos);
  CHECK(result.find("\r\n\r\nok") != std::string::npos);
}

// defined in second_file.cpp
HttpLoggerClass* loggerOfSecondFile();
TEST(several_files_use_same_logger) { CHECK(loggerOfSecondFile() == &HttpLogger); }

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
