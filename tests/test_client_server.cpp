// End to end tests: HttpRequest against a HttpServer on the local computer
#include <Arduino.h>
#include <WiFi.h>
#include <assert.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <string>
#include <thread>

#include "HttpServer.h"
#include "TestUtils.h"

static int port = 0;

// Asks the operating system for an unused port
static int freePort() {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof(addr);
  int result = 0;
  if (::bind(fd, (sockaddr*)&addr, sizeof(addr)) == 0 &&
      ::getsockname(fd, (sockaddr*)&addr, &len) == 0)
    result = ntohs(addr.sin_port);
  ::close(fd);
  return result;
}

// Executes requests with a new connection
struct TestRequest {
  WiFiClient client;
  HttpRequest request{client};
  Url url;

  TestRequest(const char* path) {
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
    parameters.parse(server->client());
    const char* name = parameters.getValue("name");
    server->reply("text/plain", name == nullptr ? "?" : name, 201, "Created");
  };
  server.on("/form", T_POST, form);
  server.on("/form", T_PUT, form);
  server.on("/item", T_DELETE,
            [](HttpServer* server, const char*, HttpRequestHandlerLine*) {
              server->replyOK();
            });
  server.rewrite("/", "/hello");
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

int main() {
  HttpLogger.begin(Serial, Error);
  port = freePort();
  if (port == 0) {
    printf("no free port\n");
    return 1;
  }

  WiFiServer wifi;
  HttpServer server(wifi);
  setupServer(server);
  server.begin(port);

  std::atomic<bool> active{true};
  std::thread loop([&] {
    while (active) server.copy();
  });
  int result = runTests();
  active = false;
  loop.join();
  server.end();
  return result;
}
