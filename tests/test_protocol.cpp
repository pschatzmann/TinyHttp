// Tests for the http protocol classes which are using a Client in memory
#include "MemoryClient.h"
#include <assert.h>
#include "HttpServer.h"
#include "TestUtils.h"

TEST(line_reader) {
  MemoryClient client("first\r\nsecond\nlast");
  HttpLineReader reader;
  uint8_t line[20];
  CHECK_EQ(reader.readlnInternal(client, line, sizeof(line), false), 7);
  CHECK_STR((char*)line, "first");
  CHECK_EQ(reader.readlnInternal(client, line, sizeof(line), false), 7);
  CHECK_STR((char*)line, "second");
  reader.readlnInternal(client, line, sizeof(line), false);
  CHECK_STR((char*)line, "last");
}

TEST(line_reader_cuts_long_lines) {
  MemoryClient client("0123456789\nnext\n");
  HttpLineReader reader;
  uint8_t line[7];
  memset(line, 'x', sizeof(line));
  reader.readlnInternal(client, line, 6, false);
  CHECK_STR((char*)line, "01234");
  CHECK_EQ(line[6], 'x');
  reader.readlnInternal(client, line, 6, false);
  CHECK_STR((char*)line, "next");
}

TEST(write_request_header) {
  MemoryClient client;
  HttpRequestHeader header;
  header.setValues(T_POST, "/service");
  header.put("Host", "localhost");
  header.put("Content-Length", 12);
  header.write(client);
  CHECK_STR(client.output.c_str(),
            "POST /service HTTP/1.1\r\nHost: localhost\r\n"
            "Content-Length: 12\r\n\r\n");
}

TEST(read_request_header) {
  MemoryClient client("PUT /a/b?c=d HTTP/1.0\r\nAccept: text/html\r\n\r\nbody");
  HttpRequestHeader header;
  header.read(client);
  CHECK_EQ(header.method(), T_PUT);
  CHECK_STR(header.urlPath(), "/a/b?c=d");
  CHECK_STR(header.protocol(), "HTTP/1.0");
  CHECK(client.rest() == "body");
  // the lines are only stored if there is a valid reply status, which a
  // request never has
  CHECK(header.accept() != nullptr);
}

TEST(request_methods) {
  for (int id = T_GET; id <= T_PATCH; id++) {
    MemoryClient client(std::string(methods[id]) + " / HTTP/1.1\r\n\r\n");
    HttpRequestHeader header;
    header.read(client);
    CHECK_EQ(header.method(), id);
  }
}

TEST(write_reply_header) {
  MemoryClient client;
  HttpReplyHeader header;
  header.setValues(404, "Page Not Found");
  header.put(CONTENT_TYPE, "text/html");
  header.write(client);
  CHECK_STR(client.output.c_str(),
            "HTTP/1.1 404 Page Not Found\r\nContent-Type: text/html\r\n\r\n");
}

TEST(read_reply_header) {
  MemoryClient client(
      "HTTP/1.1 200 Very OK\r\nContent-Type: text/html\r\n"
      "Content-Length:5\r\n\r\nhello");
  HttpReplyHeader header;
  header.read(client);
  CHECK_EQ(header.statusCode(), 200);
  CHECK(header.isValidStatus());
  CHECK_STR(header.statusMessage(), "Very OK");
  CHECK_STR(header.get("content-type"), "text/html");
  CHECK_STR(header.get(CONTENT_LENGTH), "5");
  CHECK_STR(header.get("Missing"), nullptr);
  CHECK(!header.isChunked());
  CHECK(client.rest() == "hello");
}

TEST(redirect_reply_header) {
  MemoryClient client("HTTP/1.1 301 Moved\r\nLocation: http://host:80/x\r\n\r\n");
  HttpReplyHeader header;
  header.read(client);
  CHECK(header.isRedirectStatus());
  CHECK(!header.isValidStatus());
  CHECK_STR(header.get(LOCATION), "http://host:80/x");
}

TEST(header_put_and_clear) {
  HttpReplyHeader header;
  header.put("Key", "1");
  header.put("KEY", "2");
  CHECK_STR(header.get("key"), "2");
  header.put(TRANSFER_ENCODING, CHUNKED);
  CHECK(header.isChunked());
  header.clear();
  CHECK_STR(header.get("key"), nullptr);
  CHECK(!header.isChunked());
}

TEST(chunk_writer) {
  MemoryClient client;
  HttpChunkWriter writer;
  CHECK_EQ(writer.writeChunk(client, "0123456789abcdef"), 16);
  CHECK_EQ(writer.writeChunk(client, "ab", 2, "cd", 2), 4);
  writer.writeEnd(client);
  CHECK_STR(client.output.c_str(),
            "10\r\n0123456789abcdef\r\n4\r\nabcd\r\n0\r\n\r\n");
}

TEST(chunk_reader) {
  MemoryClient client("5\r\nhello\r\nA\r\n0123456789\r\n0\r\nTrailer: x\r\n\r\n");
  HttpReplyHeader header;
  HttpChunkReader reader(header);
  reader.open(client);
  CHECK_EQ(reader.available(), 5);
  std::string result;
  uint8_t data[4];
  int len;
  while ((len = reader.read(client, data, sizeof(data))) > 0)
    result.append((char*)data, len);
  CHECK(result == "hello0123456789");
  CHECK_EQ(reader.available(), 0);
  CHECK_STR(header.get("Trailer"), "x");
}

TEST(parameters) {
  MemoryClient client("name=John+Doe&text=a%26b%3dc&num=42&f=1.5&num=43&empty=");
  HttpParameters parameters;
  parameters.parse(client);
  CHECK_STR(parameters.getValue("name"), "John Doe");
  CHECK_STR(parameters.getValue("text"), "a&b=c");
  CHECK_EQ(parameters.getInt("num"), 43);
  CHECK_EQ(parameters.getFloat("f"), 1.5);
  CHECK(parameters.hasKey("empty"));
  CHECK(!parameters.hasKey("missing"));
  CHECK_STR(parameters.getValue("missing"), nullptr);
  CHECK_EQ(parameters.getInt("missing"), 0);
  parameters.clear();
  CHECK(!parameters.hasKey("name"));
}

static std::string callback_result;
TEST(parameters_with_callback) {
  MemoryClient client("a=1&b=x%20y");
  HttpParameters parameters;
  callback_result.clear();
  parameters.parse(client, [](const char* key, const char* value) {
    callback_result += std::string(key) + ":" + value + ";";
  });
  CHECK_STR(callback_result.c_str(), "a:1;b:x y;");
}

TEST(line_reader_can_include_new_line) {
  MemoryClient client("first\nsecond\n");
  HttpLineReader reader;
  uint8_t line[20];
  reader.readlnInternal(client, line, sizeof(line), true);
  CHECK_STR((char*)line, "first\n");
}

TEST(long_header_values_are_complete) {
  MemoryClient client;
  HttpReplyHeader header;
  std::string value(300, 'x');
  header.setValues(200, "OK");
  header.put("Key", value.c_str());
  header.write(client);
  CHECK(client.output == "HTTP/1.1 200 OK\r\nKey: " + value + "\r\n\r\n");
}

TEST(long_request_path) {
  MemoryClient client;
  HttpRequestHeader header;
  std::string path = "/" + std::string(300, 'x');
  header.setValues(T_GET, path.c_str());
  header.write(client);
  CHECK(client.output == "GET " + path + " HTTP/1.1\r\n\r\n");
}

TEST(header_line_without_colon) {
  MemoryClient client("HTTP/1.1 200 OK\r\ninvalid\r\nKey: 1\r\n\r\n");
  HttpReplyHeader header;
  header.read(client);
  CHECK_STR(header.get("Key"), "1");
}

TEST(chunk_reader_without_header) {
  // make sure that we do not rely on memory which happens to be 0
  alignas(HttpChunkReader) static uint8_t memory[sizeof(HttpChunkReader)];
  memset(memory, 0xBE, sizeof(memory));
  HttpChunkReader* reader = new (memory) HttpChunkReader();
  MemoryClient client("2\r\nab\r\n0\r\n\r\n");
  uint8_t data[10];
  reader->open(client);
  CHECK_EQ(reader->read(client, data, sizeof(data)), 2);
}

TEST(chunk_reader_lines) {
  MemoryClient client("6\r\nab\ncd\n\r\n5\r\nhello\r\n0\r\n\r\n");
  HttpReplyHeader header;
  HttpChunkReader reader(header);
  uint8_t line[20];
  reader.open(client);
  reader.readln(client, line, sizeof(line), false);
  CHECK_STR((char*)line, "ab");
  reader.readln(client, line, sizeof(line), false);
  CHECK_STR((char*)line, "cd");
  // the end of the data is not terminated by a new line
  reader.readln(client, line, sizeof(line), false);
  CHECK_STR((char*)line, "hello");
}

TEST(parameters_longer_than_buffer) {
  MemoryClient client("key=" + std::string(40, 'x') + "&b=1");
  HttpParameters parameters(16);
  parameters.parse(client);
  CHECK(parameters.hasKey("key"));
  CHECK_EQ(parameters.getInt("b"), 1);
}

TEST(parameters_with_encoded_key) {
  MemoryClient client("a%3Db=c");
  HttpParameters parameters;
  parameters.parse(client);
  CHECK_STR(parameters.getValue("a=b"), "c");
}

static const char* REPLY = "HTTP/1.1 200 OK\r\n\r\n";

TEST(request_sends_data) {
  MemoryClient client(REPLY);
  HttpRequest request(client);
  Url url("http://host/path");
  CHECK_EQ(request.post(url, "text/plain", "data"), 200);
  CHECK(client.output.find("POST /path HTTP/1.1\r\n") == 0);
  CHECK(client.output.find("Content-Type: text/plain\r\n") != std::string::npos);
  CHECK(client.output.find("Content-Length: 4\r\n") != std::string::npos);
  CHECK(client.output.find("\r\n\r\ndata") != std::string::npos);
}

TEST(request_with_explicit_length) {
  MemoryClient client(REPLY);
  HttpRequest request(client);
  Url url("http://host/path");
  request.post(url, "text/plain", "data-ignored", 4);
  CHECK(client.output.find("Content-Length: 4\r\n") != std::string::npos);
}

TEST(request_host_follows_url) {
  MemoryClient client(REPLY);
  client.online = false;
  HttpRequest request(client);
  Url one("http://one/"), two("http://two/");
  request.get(one);
  CHECK(client.output.find("Host: one\r\n") != std::string::npos);
  request.stop();
  client.input += REPLY;
  client.output.clear();
  request.get(two);
  CHECK(client.output.find("Host: two\r\n") != std::string::npos);
}

TEST(request_host_contains_port) {
  MemoryClient client(REPLY);
  client.online = false;
  HttpRequest request(client);
  Url url("http://host:8080/");
  request.get(url);
  CHECK(client.output.find("Host: host:8080\r\n") != std::string::npos);
}

TEST(request_does_not_hang_without_reply) {
  MemoryClient client("");
  HttpRequest request(client);
  Url url("http://host/");
  CHECK(request.get(url) != 200);
}

TEST(logger_contains_level) {
  MemoryClient out;
  HttpLogger.begin(out, Error);
  HttpLogger.log(Error, "message %d", 1);
  CHECK(out.output.find("message 1") != std::string::npos);
  CHECK(out.output.find("Error") != std::string::npos);
  out.output.clear();
  HttpLogger.log(Info, "ignored");
  CHECK(out.output.empty());
}

TEST(header_is_not_case_sensitive) {
  for (const char* line : {"transfer-encoding: chunked", "TRANSFER-ENCODING:Chunked ",
                           "Transfer-Encoding : gzip, chunked"}) {
    MemoryClient client(std::string("HTTP/1.1 200 OK\r\n") + line + "\r\n\r\n");
    HttpReplyHeader header;
    header.read(client);
    CHECK(header.isChunked());
  }
}

TEST(header_white_space) {
  HttpReplyHeader header;
  // constants are not changed
  header.put("Key : \t a b \t");
  CHECK_STR(header.get("key"), "a b");
  header.put("Empty:");
  CHECK_STR(header.get("Empty"), "");
}

TEST(header_copy) {
  HttpReplyHeader header;
  header.put("Key", "1");
  {
    HttpReplyHeader copy(header);
    copy.put("Key", "2");
    CHECK_STR(copy.get("Key"), "2");
    copy = header;
    CHECK_STR(copy.get("Key"), "1");
  }
  CHECK_STR(header.get("Key"), "1");
}

TEST(parameters_copy) {
  MemoryClient client("a=1&b=2");
  HttpParameters parameters;
  parameters.parse(client);
  { HttpParameters copy(parameters); CHECK_EQ(copy.getInt("b"), 2); }
  CHECK_EQ(parameters.getInt("a"), 1);
}

TEST(header_long_lines) {
  std::string path = "/" + std::string(500, 'x');
  std::string value(700, 'v');
  MemoryClient client("GET " + path + " HTTP/1.1\r\nCookie: " + value + "\r\n\r\nrest");
  HttpRequestHeader header;
  header.read(client);
  CHECK(path == header.urlPath());
  CHECK(!header.isFirstLineCutOff());
  CHECK(value == header.get("Cookie"));
  // with a limit
  client.pos = 0;
  header.setMaxLineLength(100);
  header.read(client);
  CHECK(header.isFirstLineCutOff());
  CHECK(client.rest() == "rest");
}

TEST(unknown_method) {
  MemoryClient client("GETX / HTTP/1.1\r\n\r\n");
  HttpRequestHeader header;
  header.setValues(T_GET, "/");
  header.read(client);
  CHECK_EQ(header.method(), T_UNDEFINED);
}

TEST(reply_without_body) {
  for (const char* status : {"204 No Content", "304 Not Modified"}) {
    MemoryClient client(std::string("HTTP/1.1 ") + status + "\r\n\r\n");
    HttpRequest request(client);
    Url url("http://host/");
    request.get(url);
    uint8_t data[10];
    unsigned long start = millis();
    CHECK_EQ(request.readBody(data, sizeof(data)), 0);
    CHECK(millis() - start < 1000);
  }
}

TEST(interim_reply_is_ignored) {
  MemoryClient client("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 201 Created\r\nContent-Length: 2\r\n\r\nok");
  HttpRequest request(client);
  Url url("http://host/");
  CHECK_EQ(request.post(url, "text/plain", "data"), 201);
  uint8_t data[10];
  CHECK_EQ(request.readBody(data, sizeof(data)), 2);
}

TEST(chunked_reply_closed_too_early) {
  MemoryClient client("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nab");
  HttpRequest request(client);
  Url url("http://host/");
  request.get(url);
  uint8_t data[10];
  CHECK_EQ(request.readBody(data, sizeof(data)), 2);
  client.online = false;
  unsigned long start = millis();
  CHECK_EQ(request.readBody(data, sizeof(data)), 0);
  CHECK(millis() - start < 1000);
}

TEST(request_accept_header) {
  MemoryClient client(std::string(REPLY) + REPLY);
  HttpRequest request(client);
  Url url("http://host/");
  request.get(url, "text/html");
  CHECK(client.output.find("Accept: text/html\r\n") != std::string::npos);
  client.output.clear();
  // the value is only valid for a single request
  request.post(url, "text/plain", "data");
  CHECK(client.output.find("Accept: */*\r\n") != std::string::npos);
}

TEST(request_settings_are_copied) {
  MemoryClient client(REPLY);
  HttpRequest request(client);
  char agent[] = "agent", host[] = "myhost";
  request.setAgent(agent);
  request.setHost(host);
  agent[0] = host[0] = '?';
  Url url("http://host/");
  request.get(url);
  CHECK(client.output.find("User-Agent: agent\r\n") != std::string::npos);
  CHECK(client.output.find("Host: myhost\r\n") != std::string::npos);
}

TEST(request_host_ipv6) {
  MemoryClient client(REPLY);
  HttpRequest request(client);
  Url url("http://[::1]:8080/");
  request.get(url);
  CHECK(client.output.find("Host: [::1]:8080\r\n") != std::string::npos);
}

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
