// Tests for the server extensions, the streamed output and the SD functionality.
// Everything runs in one thread: the request is sent before we call server.copy()
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <assert.h>

#include <string>
#include <thread>
#include <vector>

#include "TinyHttp.h"
#include "TinyHttp/Extensions/ExtensionLoggingStream.h"
#include "TinyHttp/Extensions/ExtensionSD.h"
#include "TinyHttp/Extensions/ExtensionSDStreamed.h"
#include "TinyHttp/Extensions/ExtensionMusicFileStream.h"
#include "TinyHttp/Extensions/ExtensionWebDAV.h"
#include "TinyHttp/Basic/SDStack.h"
#include "TinyHttp/Utils/WebCopy.h"
#include "MemoryClient.h"
#include "NetUtils.h"
#include "TestUtils.h"

/**
 * @brief Server on a free port
 */
struct TestServer {
  int port = freePort();
  WiFiServer wifi;
  HttpServer server{wifi};

  TestServer() { server.begin(port); }

  void get(WiFiClient& client, const std::string& path) {
    client.connect("127.0.0.1", port);
    client.print(("GET " + path + " HTTP/1.1\r\n\r\n").c_str());
    server.copy();
  }
};

// Provides all data which has been received
static std::string receive(WiFiClient& client) {
  std::string result;
  uint8_t data[200];
  int len;
  while ((len = client.read(data, sizeof(data))) > 0)
    result.append((char*)data, len);
  return result;
}

static int countOf(const std::string& str, const std::string& part) {
  int count = 0;
  for (size_t pos = 0; (pos = str.find(part, pos)) != std::string::npos; pos++)
    count++;
  return count;
}

/**
 * @brief The emulator uses the SD paths in the file system of the computer, so we work in
 * a directory below the actual (build) directory. It is removed at the end of the test
 */
struct TempDir {
  std::string path;
  TempDir(const char* name) {
    path = (std::filesystem::current_path() / "sd-test" / name).string();
    std::filesystem::remove_all(path);  // left over if the last test has crashed
    std::filesystem::create_directories(path);
  }
  ~TempDir() { std::filesystem::remove_all(path); }
  std::string file(const char* name, const std::string& content) {
    std::string result = path + "/" + name;
    std::ofstream(result) << content;
    return result;
  }
};

/**
 * @brief Counts the calls of doLoop()
 */
class CountingExtension : public Extension {
 public:
  int count = 0;

 protected:
  void doLoop() override { count++; }
};

TEST(extensions_are_processed_without_new_client) {
  TestServer test;
  CountingExtension extension;
  test.server.addExtension(extension);
  test.server.copy();
  CHECK_EQ(extension.count, 1);
}

TEST(logging_stream) {
  TestServer test;
  ExtensionLoggingStream& log = *new ExtensionLoggingStream("/log");
  test.server.addExtension(log);
  CHECK(!log.isOpen());
  WiFiClient client;
  test.get(client, "/log");
  CHECK(log.isOpen());
  log.println("line 1");
  std::string result = receive(client);
  CHECK(result.find("200 OK") != std::string::npos);
  CHECK(result.find("Web Logger") != std::string::npos);
  CHECK(result.find("line 1<br>") != std::string::npos);
  // characters are buffered until we call flush
  log.write('x');
  log.write('y');
  log.flush();
  CHECK(receive(client) == "2\r\nxy\r\n");
}

TEST(stream_write_result) {
  TestServer test;
  ExtensionStream& stream = *new ExtensionStream("/s", T_GET, "text/plain");
  test.server.addExtension(stream);
  WiFiClient client;
  test.get(client, "/s");
  CHECK_EQ(stream.write('x'), 1);
}

TEST(stream_from_source) {
  TestServer test;
  MemoryClient source("source data");
  ExtensionStream& stream = *new ExtensionStream("/s", "text/plain", source);
  test.server.addExtension(stream);
  WiFiClient client;
  test.get(client, "/s");
  CHECK(receive(client).find("source data") != std::string::npos);
  stream.print("more");
  CHECK(receive(client).find("more") != std::string::npos);
}

TEST(multi_output_sends_end_once) {
  TestServer test;
  HttpStreamedMultiOutput out("text/html", "start", "end");
  ExtensionStreamBasic extension("/s", out);
  test.server.addExtension(extension);
  WiFiClient a, b;
  test.get(a, "/s");
  test.get(b, "/s");
  out.print("data");
  out.close();
  for (WiFiClient* client : {&a, &b}) {
    std::string result = receive(*client);
    CHECK_EQ(countOf(result, "start"), 1);
    CHECK_EQ(countOf(result, "data"), 1);
    CHECK_EQ(countOf(result, "end"), 1);
  }
}

TEST(multi_output_history) {
  TestServer test;
  HttpStreamedMultiOutput out("text/html", nullptr, nullptr, 20);
  ExtensionStreamBasic extension("/s", out);
  test.server.addExtension(extension);
  for (const char* line : {"aaaa", "bbbb", "cccc", "dddd"}) out.println(line);
  WiFiClient client;
  test.get(client, "/s");
  std::string result = receive(client);
  CHECK_EQ(countOf(result, "aaaa"), 0);
  CHECK_EQ(countOf(result, "cccc<br>dddd<br>"), 1);
}

// File::available() of the emulator stays > 0 at the end of the file: the copy loop
// of HttpServer::reply() never ends, because it ignores that no data was read
TEST(sd_file) {
  TempDir dir("sd_file");
  std::string path = dir.file("a.htm", "file content");
  TestServer test;
  std::string pattern = dir.path + "/*";
  ExtensionSD extension(pattern.c_str());
  test.server.addExtension(extension);
  WiFiClient client;
  test.get(client, path);
  std::string result = receive(client);
  CHECK(result.find("Content-Type: text/html") != std::string::npos);
  CHECK(result.find("\r\n\r\nfile content") != std::string::npos);
}

TEST(sd_missing_file) {
  TempDir dir("sd_missing_file");
  TestServer test;
  std::string pattern = dir.path + "/*";
  ExtensionSD extension(pattern.c_str());
  test.server.addExtension(extension);
  WiFiClient client;
  test.get(client, dir.path + "/missing");
  CHECK(receive(client).find("404") != std::string::npos);
}

TEST(sd_file_streamed) {
  TempDir dir("sd_file_streamed");
  std::string path = dir.file("a.htm", "file content");
  TestServer test;
  std::string pattern = dir.path + "/*";
  ExtensionSDStreamed extension(pattern.c_str());
  test.server.addExtension(extension);
  WiFiClient client;
  test.get(client, path);
  CHECK(receive(client).find("file content") != std::string::npos);
}

TEST(stream_copy) {
  TestServer test;
  WiFiClient client;
  client.connect("127.0.0.1", test.port);
  WiFiClient out = test.wifi.accept();
  MemoryClient source("0123456789");
  HttpStreamCopy copy(source, out, 8);
  for (int j = 0; j < 5 && copy.isOpen(); j++) copy.doLoop();
  CHECK(!copy.isOpen());
  CHECK(receive(client) == "8\r\n01234567\r\n2\r\n89\r\n0\r\n\r\n");
}

TEST(sd_stack) {
  TempDir dir("sd_stack");
  std::string path = dir.path + "/stack.txt";
  SDStack stack(path.c_str());
  stack.push("first");
  stack.push("entry");
  int len = -1;
  const char* result = (const char*)stack.pop(len);
  CHECK_STR(result, "entry");
  CHECK_EQ(len, 6);  // with the terminating 0
  StrView first = stack.popStr();
  CHECK_STR(first.c_str(), "first");
  CHECK(stack.pop(len) == nullptr);
  CHECK_EQ(len, 0);
}

TEST(sd_stack_mixed_operations) {
  TempDir dir("sd_stack_mixed");
  std::string path = dir.path + "/stack.txt";
  SDStack stack(path.c_str());
  CHECK_STR(stack.fileName(), path.c_str());
  CHECK(stack.setFileName(path.c_str()));
  // push after pop, with a record which is longer than the initial buffer
  std::string text(500, 'x');
  CHECK(stack.push("first"));
  CHECK(stack.push("replaced"));
  CHECK_STR(stack.popStr().c_str(), "replaced");
  CHECK(stack.push(text.c_str()));
  CHECK(!stack.setFileName("other"));
  CHECK_STR(stack.popStr().c_str(), text.c_str());
  CHECK_STR(stack.popStr().c_str(), "first");
  CHECK(stack.popStr().isEmpty());
  // binary data w/o terminating 0 after a longer entry
  CHECK(stack.push("ab", 2));
  int len = 0;
  const char* result = (const char*)stack.pop(len);
  CHECK_EQ(len, 2);
  CHECK_STR(result, "ab");
  // invalid data
  CHECK(!stack.push(nullptr));
  CHECK(!stack.push("", 0));
  stack.push("first");
  stack.reset();
  CHECK(stack.pop(len) == nullptr);
}

TEST(sd_stack_resume) {
  TempDir dir("sd_stack_resume");
  std::string path = dir.path + "/stack.txt";
  // the file does not exist
  SDStack empty(path.c_str(), true);
  CHECK(empty.popStr().isEmpty());
  {
    SDStack stack(path.c_str());
    stack.push("first");
    stack.push("second");
  }
  SDStack stack(path.c_str(), true);
  CHECK_STR(stack.popStr().c_str(), "second");
  CHECK_STR(stack.popStr().c_str(), "first");
}

static std::string readFile(const std::string& name) {
  std::ifstream file(name);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

TEST(web_copy_to_target_path) {
  TempDir dir("web_copy");
  static TestServer test;
  static std::string root = "http://127.0.0.1:" + std::to_string(test.port);
  // the links are on a line which is longer than the buffer
  static std::string index = "<html>\n<a href='" + root + "/sub/page-with-long-name'>1</a>" +
                             std::string(700, ' ') + "<a href='" + root +
                             "/image.png'>2</a>\n</html>\n";
  static std::string image(5000, 'i');
  auto handler = [](HttpServer* server, const char* path, HttpRequestHandlerLine*) {
    if (strcmp(path, "/index.html") == 0) server->reply("text/html; charset=UTF-8", index.c_str());
    else if (strcmp(path, "/image.png") == 0) {
      MemoryClient data(image);
      server->replyChunked("image/png", data);
    } else server->reply("text/html", "page");
  };
  test.server.on("/*", T_GET, handler);
  test.server.on("/*", T_HEAD, [](HttpServer* server, const char* path, HttpRequestHandlerLine*) {
    HttpReplyHeader header;
    header.setValues(200, "OK");
    header.put(CONTENT_TYPE, strstr(path, ".png") ? "image/png" : "text/html");
    header.write(server->client());
    server->endClient();
  });
  std::thread([] { while (true) test.server.copy(); }).detach();

  WiFiClient client;
  WebCopy copy(client, false);
  std::string target = dir.path + "/dump/site";
  std::string stack = dir.path + "/work/open.txt";
  copy.setTargetPath(target.c_str());
  CHECK(copy.setStackFile(stack.c_str()));
  copy.setMaxNameLength(0);
  copy.start((root + "/index.html").c_str());
  CHECK(!copy.isActive());
  CHECK(readFile(target + "/index.html") == index);
  CHECK(readFile(target + "/sub/page-with-long-name.htm") == "page");
  CHECK(readFile(target + "/image.png") == image);
  CHECK(!std::filesystem::exists(stack));
}

static void replyText(HttpServer* server, const char*, HttpRequestHandlerLine*) {
  server->reply("text/plain", "ok");
}

// waits for the indicated text
static std::string receiveUntil(HttpServer& server, WiFiClient& client, const std::string& text) {
  client.setTimeout(20);
  std::string result;
  for (int j = 0; j < 100 && result.find(text) == std::string::npos; j++) {
    server.copy();
    if (client.available() > 0) result += receive(client);
  }
  return result;
}

TEST(request_after_connect) {
  TestServer test;
  test.server.on("/x", T_GET, replyText);
  WiFiClient slow, fast;
  slow.connect("127.0.0.1", test.port);
  test.server.copy();
  test.server.copy();
  // a client without request does not block the others
  test.get(fast, "/x");
  CHECK(receiveUntil(test.server, fast, "ok").find("200") != std::string::npos);
  slow.print("GET /x HTTP/1.1\r\n\r\n");
  CHECK(receiveUntil(test.server, slow, "ok").find("200") != std::string::npos);
}

TEST(too_many_clients_without_request) {
  TestServer test;
  test.server.on("/x", T_GET, replyText);
  WiFiClient idle[7], last;
  for (auto& client : idle) {
    client.connect("127.0.0.1", test.port);
    test.server.copy();
  }
  test.get(last, "/x");
  CHECK(receiveUntil(test.server, last, "ok").find("200") != std::string::npos);
}

TEST(client_without_request_times_out) {
  TestServer test;
  test.server.setRequestTimeout(50);
  test.server.on("/x", T_GET, replyText);
  WiFiClient client;
  client.connect("127.0.0.1", test.port);
  test.server.copy();
  delay(80);
  test.server.copy();
  delay(20);
  CHECK(!client.connected());
}

TEST(server_can_be_restarted) {
  TestServer test;
  test.server.on("/x", T_GET, replyText);
  test.server.end();
  test.server.copy();
  test.port = freePort();
  test.server.begin(test.port);
  WiFiClient client;
  test.get(client, "/x");
  CHECK(receiveUntil(test.server, client, "ok").find("200") != std::string::npos);
}

static std::string getWith(ExtensionSDBase& extension, const std::string& path) {
  TestServer test;
  test.server.addExtension(extension);
  WiFiClient client;
  test.get(client, path);
  client.setTimeout(20);
  std::string result;
  // the server closes the connection at the end
  for (int j = 0; j < 20 && client.connected(); j++) {
    if (client.available() > 0) result += receive(client);
    else test.server.copy();
  }
  return result;
}

template <class T>
static void checkSDPaths(const char* name) {
  TempDir dir(name);
  dir.file("a.txt", "data-a");
  dir.file("a b+c.txt", "data-b");
  dir.file("B.HTM", "data-c");
  std::filesystem::create_directories(dir.path + "/sub/empty");
  dir.file("sub/index.html", "data-index");
  std::string secret = dir.file("secret.txt", "data-secret");
  std::string pattern = dir.path + "/*";
  auto get = [&](const std::string& path) {
    T extension(pattern.c_str());
    return getWith(extension, dir.path + path);
  };
  CHECK(get("/a.txt?v=1").find("data-a") != std::string::npos);
  CHECK(get("/a%20b+c.txt").find("data-b") != std::string::npos);
  std::string upper = get("/B.HTM");
  CHECK(upper.find("data-c") != std::string::npos);
  CHECK(upper.find("Content-Type: text/html") != std::string::npos);
  CHECK(get("/sub").find("data-index") != std::string::npos);
  CHECK(get("/sub/").find("data-index") != std::string::npos);
  CHECK(get("/sub/empty").find("404") != std::string::npos);
  CHECK(get("/missing").find("404") != std::string::npos);
  for (const char* path : {"/sub/../secret.txt", "/sub/%2e%2e/secret.txt", "/sub/..%5Csecret.txt",
                           "/secret.txt%00.jpg"}) {
    std::string result = get(path);
    CHECK(result.find("404") != std::string::npos);
    CHECK(result.find("data-secret") == std::string::npos);
  }
}

TEST(sd_paths) { checkSDPaths<ExtensionSD>("sd_paths"); }
TEST(sd_paths_streamed) { checkSDPaths<ExtensionSDStreamed>("sd_paths_streamed"); }

TEST(sd_two_streamed_extensions) {
  TempDir dir("sd_two");
  std::string file = dir.file("a.txt", "first");
  TestServer test;
  std::string pattern = dir.path + "/*";
  ExtensionSDStreamed used(pattern.c_str());
  test.server.addExtension(used);
  {
    ExtensionSDStreamed other("/other/*");
    test.server.addExtension(other);
  }
  WiFiClient client;
  test.get(client, file);
  CHECK(receiveUntil(test.server, client, "first").find("first") != std::string::npos);
}

/**
 * @brief Uses a list of names instead of the directory, which is not supported by the emulator
 */
class TestMusic : public ExtensionMusicFileStream {
 public:
  using ExtensionMusicFileStream::ExtensionMusicFileStream;
  std::vector<std::string> names;
  size_t pos = 0;
  int opened = 0;
  // provides the name of the next file
  std::string next() {
    File& file = getMusicFile();
    if (!file) return "-";
    std::string name = file.name();
    file.close();
    return name.substr(name.rfind('/') + 1);
  }

 protected:
  File openNextFile() override {
    if (pos >= names.size()) return File();
    opened++;
    return SD.open(names[pos++].c_str());
  }
  void rewindDirectory() override { pos = 0; }
};

TEST(music_files) {
  TempDir dir("music");
  TestMusic music("/music", dir.path.c_str());
  for (const char* name : {"1.txt", "a.mp3", "._b.mp3", "2.txt", "B.MP3", "3.txt"})
    music.names.push_back(dir.file(name, "data"));
  std::filesystem::create_directories(dir.path + "/dir.mp3");
  music.names.push_back(dir.path + "/dir.mp3");
  std::string result;
  for (int j = 0; j < 6; j++) result += music.next() + " ";
  CHECK_STR(result.c_str(), "a.mp3 B.MP3 a.mp3 B.MP3 a.mp3 B.MP3 ");
}

TEST(music_without_files) {
  TempDir dir("music_empty");
  TestMusic music("/music", dir.path.c_str());
  music.setRetryDelay(50);
  music.names.push_back(dir.file("1.txt", "data"));
  CHECK_STR(music.next().c_str(), "-");
  // we do not search again all the time
  int count = music.opened;
  for (int j = 0; j < 10; j++) music.next();
  CHECK_EQ(music.opened, count);
  music.names.push_back(dir.file("a.mp3", "data"));
  delay(60);
  CHECK_STR(music.next().c_str(), "a.mp3");
}

TEST(music_is_streamed) {
  TempDir dir("music_stream");
  TestServer test;
  TestMusic music("/music", dir.path.c_str(), "audio/mpeg", ".mp3", 512, -1, 0);
  music.names.push_back(dir.file("a.mp3", "music-a"));
  music.names.push_back(dir.file("b.mp3", "music-b"));
  test.server.addExtension(music);
  WiFiClient client;
  test.get(client, "/music");
  std::string result = receiveUntil(test.server, client, "music-b");
  CHECK(result.find("audio/mpeg") != std::string::npos);
  CHECK(result.find("music-a") != std::string::npos);
  CHECK(result.find("music-b") != std::string::npos);
}

TEST(stream_reply_header_only_for_new_client) {
  TestServer test;
  ExtensionStream stream("/s", T_GET, "audio/wav");
  StrView header("HEADER");
  stream.setReplyHeader(header);
  test.server.addExtension(stream);
  WiFiClient a, b;
  test.get(a, "/s");
  test.get(b, "/s");
  stream.print("data");
  for (WiFiClient* client : {&a, &b}) {
    std::string result = receive(*client);
    CHECK_EQ(countOf(result, "HEADER"), 1);
    CHECK(result.find("HEADER") < result.find("data"));
  }
}

TEST(logger_history) {
  TestServer test;
  ExtensionLoggingStream log("/log");
  test.server.addExtension(log);
  log.println("before");
  log.println(123);
  log.println(1.5, 1);
  log.println(String("string"));
  char text[] = "array";
  log.println(text);
  log.print('c');
  log.println();
  Print& print = log;
  print.print(456);
  WiFiClient client;
  test.get(client, "/log");
  CHECK(receive(client).find("before<br>123<br>1.5<br>string<br>array<br>c<br>456") !=
        std::string::npos);
}

TEST(logger_plain_text) {
  TestServer test;
  ExtensionStream log("/log", T_GET, "text/plain");
  test.server.addExtension(log);
  WiFiClient client;
  test.get(client, "/log");
  log.println("line");
  std::string result = receive(client);
  CHECK(result.find("line\n") != std::string::npos);
  CHECK(result.find("<br>") == std::string::npos);
}

TEST(history_is_limited) {
  HttpStreamedMultiOutput out("text/plain", nullptr, nullptr, 20);
  ExtensionStreamBasic extension("/s", out);
  TestServer test;
  test.server.addExtension(extension);
  for (int j = 0; j < 100; j++) out.println(std::to_string(1000 + j).c_str());
  WiFiClient client;
  test.get(client, "/s");
  CHECK(receive(client).find("\r\n1096\n1097\n1098\n1099\n\r\n") != std::string::npos);
}

TEST(stream_sends_single_characters) {
  TestServer test;
  ExtensionStream stream("/s", T_GET, "application/octet-stream");
  test.server.addExtension(stream);
  // binary data is not recorded
  uint8_t data[] = {1, 2};
  CHECK_EQ(stream.write(data, 2), 0);
  WiFiClient client;
  test.get(client, "/s");
  receive(client);
  stream.write((uint8_t)'Z');
  test.server.copy();
  CHECK(receive(client) == "1\r\nZ\r\n");
  CHECK_EQ(stream.read(), -1);
}

TEST(extension_destroyed_before_server) {
  TestServer test;
  CountingExtension other;
  {
    ExtensionLoggingStream log("/log");
    ExtensionSD sd("/sd/*");
    CountingExtension counter;
    test.server.addExtension(log);
    test.server.addExtension(sd);
    test.server.addExtension(counter);
    test.server.addExtension(other);
  }
  WiFiClient client;
  test.get(client, "/log");
  CHECK(receive(client).find("404") != std::string::npos);
  CHECK_EQ(other.count, 1);
}

TEST(server_destroyed_before_extension) {
  ExtensionLoggingStream log("/log");
  {
    TestServer test;
    test.server.addExtension(log);
  }
  // the extension can be used by another server
  TestServer test;
  test.server.addExtension(log);
  WiFiClient client;
  test.get(client, "/log");
  CHECK(receive(client).find("200") != std::string::npos);
}

/**
 * @brief Provides access to the processing of a single file
 */
class TestWebCopy : public WebCopy {
 public:
  using WebCopy::WebCopy;
  using WebCopy::processHtml;
  void setRoot(const char* root) { url_extractor.setRootUrl(root); }
};

TEST(web_copy_long_url) {
  TempDir dir("web_copy_long");
  static TestServer test;
  static std::string requested;
  test.server.on("/*", T_HEAD, [](HttpServer* server, const char* path, HttpRequestHandlerLine*) {
    requested = path;
    server->replyOK();
  });
  std::thread([] { while (true) test.server.copy(); }).detach();
  std::string root = "http://127.0.0.1:" + std::to_string(test.port);
  // longer than the initial buffer
  std::string path = "/" + std::string(150, 'x') + "/" + std::string(150, 'y');
  std::string file = dir.file("a.htm", "<p>" + std::string(100, 'z') + " <a href='" + root + path + "'>x</a>");
  WiFiClient client;
  TestWebCopy copy(client, true, -1, 128);
  copy.setTargetPath(dir.path.c_str());
  copy.setStackFile((dir.path + "/stack.txt").c_str());
  copy.setMaxNameLength(0);
  copy.setRoot(root.c_str());
  copy.processHtml(file.c_str());
  CHECK(requested == path);
}

// ---- WebDAV

/**
 * @brief Server which provides a temporary directory as /dav
 */
struct WebDAVTest {
  TempDir dir;
  TestServer test;
  ExtensionWebDAV extension;
  WebDAVTest(const char* name) : dir(name), extension("/dav", dir.path.c_str()) { test.server.addExtension(extension); }
  std::string request(const std::string& req, const char* body = "") {
    WiFiClient client;
    client.connect("127.0.0.1", test.port);
    client.setTimeout(20);
    client.print((req + "\r\n\r\n" + body).c_str());
    std::string result;
    uint8_t data[1000];
    for (int j = 0; j < 60; j++) {
      test.server.copy();
      int len;
      while (client.available() > 0 && (len = client.read(data, sizeof(data))) > 0) result.append((char*)data, len);
      if (!client.connected() && client.available() <= 0) break;
    }
    return result;
  }
};
static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
static std::string bodyOf(const std::string& reply) { return reply.substr(reply.find("\r\n\r\n") + 4); }

TEST(webdav_options_and_read_only) {
  WebDAVTest t("webdav_options");
  std::string file = t.dir.file("a.txt", "content");
  std::string r = t.request("OPTIONS /dav HTTP/1.1");
  CHECK(has(r, " 200 ") && has(r, "DAV: 1\r\n") && has(r, "Allow: OPTIONS, GET, HEAD, PROPFIND\r\n"));
  for (const char* method : {"PUT", "DELETE", "MKCOL", "MOVE", "COPY", "PROPPATCH", "LOCK", "UNLOCK", "POST"}) {
    CHECK(has(t.request(std::string(method) + " /dav/a.txt HTTP/1.1\r\nContent-Length: 3", "new"), " 405 "));
  }
  CHECK(has(t.request("GET /dav/a.txt HTTP/1.1"), "\r\n\r\ncontent"));
}

TEST(webdav_propfind) {
  WebDAVTest t("webdav_propfind");
  t.dir.file("a & <b> \xc3\xa4#%.txt", "12345");
  std::filesystem::create_directories(t.dir.path + "/sub/deep");
  t.dir.file("sub/x.html", "x");
  const char* query = "<?xml version='1.0'?><propfind xmlns='DAV:'><allprop/></propfind>";
  std::string header = "\r\nContent-Length: " + std::to_string(strlen(query));
  std::string r = t.request("PROPFIND /dav HTTP/1.1\r\nDepth: 1" + header, query);
  CHECK(has(r, "HTTP/1.1 207 Multi-Status\r\n"));
  CHECK(has(r, "<D:href>/dav/</D:href>") && has(r, "<D:href>/dav/sub/</D:href>") && has(r, "<D:collection/>"));
  CHECK(has(r, "<D:href>/dav/a%20%26%20%3Cb%3E%20%C3%A4%23%25.txt</D:href>"));
  CHECK(has(r, "<D:getcontentlength>5</D:getcontentlength>") && !has(r, "x.html") && has(r, "</D:multistatus>"));
  // the provided url can be used
  CHECK(bodyOf(t.request("GET /dav/a%20%26%20%3Cb%3E%20%C3%A4%23%25.txt HTTP/1.1")) == "12345");
  r = t.request("PROPFIND /dav/sub/ HTTP/1.1\r\nDepth: 0");
  CHECK(has(r, "<D:href>/dav/sub/</D:href>") && !has(r, "x.html"));
  r = t.request("PROPFIND /dav/sub/x.html HTTP/1.1");
  CHECK(has(r, "<D:href>/dav/sub/x.html</D:href>") && has(r, "text/html"));
  // all levels are not supported
  CHECK(has(t.request("PROPFIND /dav HTTP/1.1\r\nDepth: infinity"), " 403 "));
  CHECK(has(t.request("PROPFIND /dav HTTP/1.1"), "propfind-finite-depth"));
  CHECK(has(t.request("PROPFIND /dav/missing HTTP/1.1\r\nDepth: 0"), " 404 "));
}

TEST(webdav_propfind_many_files) {
  WebDAVTest t("webdav_many");
  for (int j = 0; j < 60; j++) t.dir.file(("file" + std::to_string(j) + ".txt").c_str(), "x");
  std::string r = bodyOf(t.request("PROPFIND /dav HTTP/1.1\r\nDepth: 1"));
  // the chunks must be valid and complete
  std::string xml;
  size_t pos = 0;
  int chunks = 0;
  bool is_end = false;
  while (!is_end) {
    size_t eol = r.find("\r\n", pos);
    CHECK(eol != std::string::npos);
    if (eol == std::string::npos) return;
    size_t size = strtoul(r.c_str() + pos, nullptr, 16);
    CHECK(r.compare(eol + 2 + size, 2, "\r\n") == 0);
    xml += r.substr(eol + 2, size);
    pos = eol + 4 + size;
    is_end = size == 0;
    chunks++;
  }
  CHECK_EQ(pos, r.size());
  // several entries are sent together
  CHECK(chunks > 3 && chunks < 30);
  CHECK(has(xml, "<?xml ") && xml.find("</D:multistatus>") == xml.size() - 16);
  for (int j = 0; j < 60; j++) CHECK(has(xml, ("<D:href>/dav/file" + std::to_string(j) + ".txt</D:href>").c_str()));
}

TEST(webdav_invalid_paths) {
  WebDAVTest t("webdav_paths");
  t.dir.file("a.txt", "secret");
  for (const char* path : {"/dav/../webdav_paths/a.txt", "/dav/%2e%2e/webdav_paths/a.txt", "/dav/a.txt%00", "/davx/a.txt", "/dav/..%5ca.txt"}) {
    CHECK(has(t.request(std::string("GET ") + path + " HTTP/1.1"), " 404 "));
  }
  CHECK(has(t.request("GET /dav/ HTTP/1.1"), " 405 "));
}

TEST(webdav_get_and_range) {
  WebDAVTest t("webdav_range");
  std::string data;
  for (int j = 0; j < 100000; j++) data += (char)(j * 7 >> 3);
  t.dir.file("big.bin", data);
  t.dir.file("empty.txt", "");
  std::string r = t.request("GET /dav/big.bin HTTP/1.1");
  CHECK(has(r, "Content-Length: 100000\r\n") && has(r, "application/octet-stream") && bodyOf(r) == data);
  r = t.request("HEAD /dav/big.bin HTTP/1.1");
  CHECK(has(r, " 200 ") && has(r, "Content-Length: 100000\r\n") && bodyOf(r).empty());
  r = t.request("GET /dav/empty.txt HTTP/1.1");
  CHECK(has(r, " 200 ") && has(r, "Content-Length: 0\r\n"));
  auto range = [&](const char* value) { return t.request(std::string("GET /dav/big.bin HTTP/1.1\r\nRange: ") + value); };
  r = range("bytes=10-19");
  CHECK(has(r, " 206 ") && has(r, "Content-Range: bytes 10-19/100000\r\n") && bodyOf(r) == data.substr(10, 10));
  CHECK(bodyOf(range("bytes=99990-")) == data.substr(99990));
  CHECK(bodyOf(range("bytes=-5")) == data.substr(99995));
  CHECK(bodyOf(range("bytes=99999-200000")) == data.substr(99999));
  r = range("bytes=100000-");
  CHECK(has(r, " 416 ") && has(r, "Content-Range: bytes */100000\r\n"));
  for (const char* value : {"bytes=5-2", "bytes=a-b", "bytes=0-1,4-5", "lines=1-2", "bytes=-"}) CHECK(has(range(value), " 200 "));
}

TEST(webdav_destroyed_with_open_transfer) {
  TempDir dir("webdav_destroyed");
  dir.file("big.bin", std::string(20000000, 'x'));
  TestServer test;
  WiFiClient client;
  {
    ExtensionWebDAV extension("/dav", dir.path.c_str());
    test.server.addExtension(extension);
    client.connect("127.0.0.1", test.port);
    client.print("GET /dav/big.bin HTTP/1.1\r\n\r\n");
    test.server.copy();
  }
  test.server.copy();
}

// Server which allows changes
struct WebDAVWriteTest : public WebDAVTest {
  WebDAVWriteTest(const char* name) : WebDAVTest(name) { extension.setWritable(true); }
  std::string put(const std::string& path, const std::string& data, const std::string& header = "") {
    return request("PUT /dav/" + path + " HTTP/1.1\r\nContent-Length: " + std::to_string(data.size()) + header, data.c_str());
  }
  std::string content(const std::string& name) {
    std::ifstream in(dir.path + "/" + name);
    if (!in) return "(missing)";
    return std::string(std::istreambuf_iterator<char>(in), {});
  }
  bool exists(const std::string& name) { return std::filesystem::exists(dir.path + "/" + name); }
  std::string move(const char* method, const char* from, const std::string& to, const std::string& header = "") {
    return request(std::string(method) + " /dav/" + from + " HTTP/1.1\r\nHost: 127.0.0.1:80\r\nDestination: " + to + header);
  }
  std::string lock(const char* path, const char* scope = "exclusive") {
    std::string body = std::string("<D:lockinfo xmlns:D='DAV:'><D:lockscope><D:") + scope + "/></D:lockscope></D:lockinfo>";
    last = request(std::string("LOCK /dav/") + path + " HTTP/1.1\r\nTimeout: Second-100\r\nContent-Length: " + std::to_string(body.size()), body.c_str());
    size_t pos = last.find("Lock-Token: <");
    return pos == std::string::npos ? "" : last.substr(pos + 13, last.find(">", pos) - pos - 13);
  }
  std::string last;
};

TEST(webdav_put) {
  WebDAVWriteTest t("webdav_put");
  CHECK(has(t.request("OPTIONS /dav HTTP/1.1"), "DAV: 1, 2\r\n"));
  CHECK(has(t.put("a%20b.txt", "first content"), " 201 ") && t.content("a b.txt") == "first content");
  CHECK(has(t.put("a%20b.txt", "2nd"), " 204 ") && t.content("a b.txt") == "2nd");
  CHECK(has(t.put("empty", ""), " 201 ") && t.content("empty") == "");
  std::string big(200000, 'x');
  CHECK(has(t.put("big", big), " 201 ") && t.content("big") == big);
  CHECK(has(t.put("a%20b.txt", "x", "\r\nIf-None-Match: *"), " 412 ") && t.content("a b.txt") == "2nd");
  CHECK(has(t.put("missing/a", "x"), " 409 "));
  CHECK(has(t.put("a%20b.txt/x", "x"), " 409 "));
  CHECK(has(t.put("", "x"), " 405 "));
  CHECK(has(t.put("../x", "x"), " 404 "));
  CHECK(has(t.put("a%20b.txt", "x", "\r\nContent-Range: bytes 1-1/3"), " 400 ") && t.content("a b.txt") == "2nd");
  CHECK(has(t.request("PUT /dav/x HTTP/1.1"), " 411 "));
}

TEST(webdav_put_chunked) {
  WebDAVWriteTest t("webdav_chunked");
  auto put = [&](const char* body) { return t.request("PUT /dav/c.txt HTTP/1.1\r\nTransfer-Encoding: chunked", body); };
  CHECK(has(put("5;ext=1\r\nhello\r\nC\r\n chunked\r\n!!\r\n0\r\nTrailer: x\r\n\r\n"), " 201 "));
  CHECK_STR(t.content("c.txt").c_str(), "hello chunked\r\n!!");
  CHECK(has(put("0\r\n\r\n"), " 204 ") && t.content("c.txt") == "");
  // incomplete files are not kept
  for (const char* body : {"x\r\n", "\r\nabc", "2\r\nabc\r\n", "fffffffff\r\n"}) CHECK(has(put(body), " 400 ") && !t.exists("c.txt"));
}

TEST(webdav_put_waits_for_confirmation) {
  WebDAVWriteTest t("webdav_100");
  std::string r = t.put("a", "data", "\r\nExpect: 100-continue");
  CHECK(r.find("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 201 ") == 0);
  r = t.put("x/a", "data", "\r\nExpect: 100-continue");
  CHECK(r.find("HTTP/1.1 409 ") == 0);
}

TEST(webdav_interrupted_upload) {
  WebDAVWriteTest t("webdav_interrupted");
  WiFiClient client;
  client.connect("127.0.0.1", t.test.port);
  client.print("PUT /dav/a HTTP/1.1\r\nContent-Length: 100\r\n\r\nabc");
  for (int j = 0; j < 20 && !t.exists("a"); j++) t.test.server.copy();
  CHECK(t.exists("a"));
  // it must not be changed or read by others until it is finished
  CHECK(has(t.request("DELETE /dav/a HTTP/1.1"), " 423 ") && has(t.put("a", "x"), " 423 "));
  CHECK(has(t.request("GET /dav/a HTTP/1.1"), " 423 ") && has(t.move("COPY", "a", "/dav/b"), " 423 "));
  client.stop();
  for (int j = 0; j < 10; j++) t.test.server.copy();
  CHECK(!t.exists("a"));
}

TEST(webdav_mkcol_and_delete) {
  WebDAVWriteTest t("webdav_mkcol");
  CHECK(has(t.request("MKCOL /dav/d/ HTTP/1.1"), " 201 ") && t.exists("d"));
  CHECK(has(t.request("MKCOL /dav/d HTTP/1.1"), " 405 "));
  CHECK(has(t.request("MKCOL /dav/x/y HTTP/1.1"), " 409 "));
  CHECK(has(t.request("MKCOL /dav/z HTTP/1.1\r\nContent-Length: 1", "x"), " 415 "));
  std::filesystem::create_directories(t.dir.path + "/d/e/f");
  t.dir.file("d/1", "1");
  t.dir.file("d/e/2", "2");
  t.dir.file("keep", "3");
  CHECK(has(t.request("DELETE /dav/d HTTP/1.1"), " 204 ") && !t.exists("d"));
  CHECK(has(t.request("DELETE /dav/d HTTP/1.1"), " 404 "));
  CHECK(has(t.request("DELETE /dav/keep#x HTTP/1.1"), " 404 ") && t.exists("keep"));
  CHECK(has(t.request("DELETE /dav/ HTTP/1.1"), " 403 ") && t.content("keep") == "3");
}

TEST(webdav_copy_and_move) {
  WebDAVWriteTest t("webdav_copy");
  std::string data(3000, 'y');
  t.dir.file("a", data);
  std::filesystem::create_directories(t.dir.path + "/d/e");
  t.dir.file("d/e/f", "deep");
  CHECK(has(t.move("COPY", "a", "http://127.0.0.1/dav/b%20c"), " 201 ") && t.content("b c") == data && t.content("a") == data);
  t.dir.file("other", "other");
  CHECK(has(t.move("COPY", "a", "/dav/other", "\r\nOverwrite: F"), " 412 ") && t.content("other") == "other");
  CHECK(has(t.move("COPY", "a", "/dav/other"), " 204 ") && t.content("other") == data);
  CHECK(has(t.move("MOVE", "other", "/dav/d/moved"), " 201 ") && !t.exists("other") && t.content("d/moved") == data);
  CHECK(has(t.move("COPY", "d", "/dav/d2"), " 201 ") && t.content("d2/e/f") == "deep" && t.content("d/e/f") == "deep");
  CHECK(has(t.move("COPY", "d", "/dav/d3", "\r\nDepth: 0"), " 201 ") && t.exists("d3") && !t.exists("d3/e"));
  CHECK(has(t.move("MOVE", "d", "/dav/d2"), " 204 ") && !t.exists("d") && t.content("d2/moved") == data);
  // these would delete the source
  for (const char* method : {"COPY", "MOVE"}) {
    CHECK(has(t.move(method, "a", "/dav/a"), " 403 "));
    CHECK(has(t.move(method, "a", "/dav/A"), " 403 "));
    CHECK(has(t.move(method, "d2", "/dav/d2/e/x"), " 403 "));
    CHECK(has(t.move(method, "d2/e", "/dav/d2"), " 403 "));
    CHECK(has(t.move(method, "d2", "/dav/"), " 403 "));
    CHECK(has(t.move(method, "a", "http://other/dav/x"), " 502 "));
    CHECK(has(t.move(method, "a", "/other/x"), " 502 ") && has(t.move(method, "a", "/dav/../x"), " 502 "));
    CHECK(has(t.move(method, "a", "/dav/missing/x"), " 409 "));
    CHECK(has(t.move(method, "a", "/dav/" + std::string(1100, 'x')), " 414 "));
    CHECK(has(t.request(std::string(method) + " /dav/a HTTP/1.1"), " 400 "));
  }
  CHECK(t.content("a") == data && t.content("d2/e/f") == "deep");
}

TEST(webdav_locks) {
  WebDAVWriteTest t("webdav_locks");
  t.dir.file("a", "a");
  std::string token = t.lock("a");
  CHECK(has(t.last, " 200 ") && has(t.last, "<D:lockroot><D:href>/dav/a</D:href>") && token.size() == 52);
  CHECK(t.lock("a").empty() && has(t.last, " 423 "));
  CHECK(has(t.put("a", "b"), " 423 ") && has(t.request("DELETE /dav/a HTTP/1.1"), " 423 ") && has(t.move("MOVE", "a", "/dav/b"), " 423 "));
  CHECK(has(t.request("PROPPATCH /dav/a HTTP/1.1"), " 423 ") && t.content("a") == "a");
  CHECK(has(t.request("PROPFIND /dav/a HTTP/1.1\r\nDepth: 0"), token.c_str()));
  std::string header = "\r\nIf: (<" + token + ">)";
  CHECK(has(t.put("a", "b", header), " 204 ") && t.content("a") == "b");
  CHECK(has(t.request("LOCK /dav/a HTTP/1.1" + header), " 200 "));  // refresh
  CHECK(has(t.request("LOCK /dav/a HTTP/1.1"), " 412 "));
  CHECK(has(t.request("UNLOCK /dav/a HTTP/1.1\r\nLock-Token: <opaquelocktoken:x>"), " 409 "));
  CHECK(has(t.request("UNLOCK /dav/a HTTP/1.1\r\nLock-Token: <" + token + ">"), " 204 "));
  CHECK(has(t.put("a", "c"), " 204 "));
  // the lock does not exist any more
  CHECK(has(t.put("a", "x", header), " 412 ") && has(t.request("DELETE /dav/a HTTP/1.1" + header), " 412 ") && t.content("a") == "c");
  // a directory protects its content; a locked file protects the directory
  std::filesystem::create_directories(t.dir.path + "/d/e");
  token = t.lock("d");
  CHECK(has(t.put("d/e/x", "x"), " 423 ") && has(t.put("d/e/x", "x", "\r\nIf: </dav/d> (<" + token + ">)"), " 201 "));
  CHECK(has(t.request("DELETE /dav/d HTTP/1.1\r\nIf: (<" + token + ">)"), " 204 "));
  // the lock was removed together with the directory: new files are created by the lock
  token = t.lock("d");
  CHECK(has(t.last, " 201 ") && t.content("d") == "");
  // shared locks
  std::string s1 = t.lock("a", "shared"), s2 = t.lock("a", "shared");
  CHECK(!s1.empty() && !s2.empty() && s1 != s2 && t.lock("a").empty());
  CHECK(has(t.put("a", "x"), " 423 ") && has(t.put("a", "x", "\r\nIf: (<" + s2 + ">)"), " 204 "));
}

TEST(webdav_login) {
  WebDAVWriteTest t("webdav_login");
  t.extension.setLogin("user", "pass:word");
  t.dir.file("a", "secret");
  const char* valid = "\r\nAuthorization: Basic dXNlcjpwYXNzOndvcmQ=";
  std::string r = t.request("GET /dav/a HTTP/1.1");
  CHECK(has(r, " 401 ") && has(r, "WWW-Authenticate: Basic realm=\"TinyHttp\"") && !has(r, "secret"));
  for (const char* header : {"\r\nAuthorization: Basic dXNlcjpwYXNz", "\r\nAuthorization: Basic ", "\r\nAuthorization: Bearer dXNlcjpwYXNzOndvcmQ=", "\r\nAuthorization: Basic dXNlcjpwYXNzOndvcmQ=x"}) {
    CHECK(has(t.request(std::string("GET /dav/a HTTP/1.1") + header), " 401 "));
    r = t.put("a", "changed", header);
    CHECK(has(r, " 401 ") && has(r, "WWW-Authenticate") && t.content("a") == "secret");
  }
  CHECK(has(t.request("DELETE /dav/a HTTP/1.1"), " 401 ") && has(t.request("PROPFIND /dav HTTP/1.1\r\nDepth: 1"), " 401 "));
  CHECK(has(t.request(std::string("GET /dav/a HTTP/1.1") + valid), "secret"));
  CHECK(has(t.put("a", "changed", valid), " 204 ") && t.content("a") == "changed");
}

int main() {
  HttpLogger.begin(Serial, Error);
  return runTests();
}
