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
  KNOWN_BUG(header.accept() != nullptr);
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

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
