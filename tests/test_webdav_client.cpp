// HttpWebDAVClient: the xml parser and end to end tests against the ExtensionWebDAV
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "TinyHttp.h"
#include "TinyHttp/Extensions/ExtensionWebDAV.h"
#include "MemoryClient.h"
#include "NetUtils.h"
#include "TestUtils.h"

/**
 * @brief Print which collects the data in a string
 */
struct StringPrint : public Print {
  std::string text;
  size_t max = 1000000000;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    if (text.size() + len > max) return 0;
    text.append((const char*)data, len);
    return len;
  }
};

// Provides the entries as text: path|type|size|modified|directory
static std::string parse(const std::string& xml, size_t step, bool* complete = nullptr) {
  std::string result;
  HttpWebDAVParser parser([](HttpWebDAVEntry& e, void* ref) {
    *(std::string*)ref += std::string(e.path.c_str()) + "|" + (e.content_type.isEmpty() ? "" : e.content_type.c_str()) + "|" +
        std::to_string(e.size) + "|" + (e.last_modified.isEmpty() ? "" : e.last_modified.c_str()) + "|" + (e.is_directory ? "d" : "f") + "\n";
  }, &result);
  for (size_t pos = 0; pos < xml.size(); pos += step) parser.write((const uint8_t*)xml.data() + pos, std::min(step, xml.size() - pos));
  if (complete != nullptr) *complete = parser.isComplete();
  return result;
}

TEST(parser) {
  std::string xml = "<?xml version='1.0'?><!-- it's > a <response> comment --><!DOCTYPE x>\n"
      "<d:multistatus xmlns:d='DAV:' a=\"1>2\"><d:response><d:href> /dav/ </d:href><d:propstat><d:prop>"
      "<d:resourcetype><d:collection/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
      // default namespace, entities, lock with other hrefs, property which was not found
      "<response xmlns=\"DAV:\"><href>/dav/a&amp;b&#x41;&#228;</href><propstat><prop><getcontentlength x='/'>12</getcontentlength>"
      "<lp1:getcontenttype >text/html</lp1:getcontenttype><resourcetype/>"
      "<lockdiscovery><activelock><locktoken><href>urn:1</href></locktoken></activelock></lockdiscovery></prop></propstat>"
      "<propstat><prop><getcontentlength/><getlastmodified></getlastmodified></prop><status>HTTP/1.1 404 Not Found</status></propstat></response>"
      "<d:response><d:href><![CDATA[/dav/c&d]]></d:href><d:propstat><d:prop><d:getlastmodified>Thu, 01</d:getlastmodified></d:prop></d:propstat></d:response>"
      "</d:multistatus>\n";
  std::string expected = "/dav/||0||d\n/dav/a&bA\xc3\xa4|text/html|12||f\n/dav/c&d||0|Thu, 01|f\n";
  for (size_t step : {1, 2, 7, 10000}) {
    bool complete = false;
    CHECK_STR(parse(xml, step, &complete).c_str(), expected.c_str());
    CHECK(complete);
  }
  // no part of it must lead to an error
  for (size_t len = 0; len < xml.size() - 2; len++) {
    bool complete = true;
    parse(xml.substr(0, len), 100, &complete);
    CHECK(!complete);
  }
}

TEST(parser_invalid) {
  auto entry = [](const std::string& href) { return "<m><response><href>" + href + "</href></response></m>"; };
  CHECK_STR(parse(entry("/a"), 100).c_str(), "/a||0||f\n");
  CHECK_STR(parse(entry(std::string(100000, 'x')), 100).c_str(), "");
  CHECK_STR(parse(entry("&#0;a"), 100).c_str(), "");
  CHECK_STR(parse(entry("&" + std::string(1000, 'x') + ";a&unknown;"), 100).c_str(), "a||0||f\n");
  CHECK_STR(parse("</a></b></response>" + entry("/a"), 100).c_str(), "/a||0||f\n");
  CHECK_STR(parse("<" + std::string(100000, 'x') + "><response/></a>", 100).c_str(), "");
  CHECK_STR(parse("<html><body>Login</body></html>", 100).c_str(), "");
}

// Returns the sent request and processes the reply
struct FakeServer {
  MemoryClient client;
  HttpWebDAVClient dav{client};
  FakeServer(const std::string& reply) : client(reply) {
    client.online = false;
    dav.setTimeout(50);
    dav.begin("http://user:pw@host:81/base%20dir/");
  }
};
static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

TEST(requests) {
  FakeServer t("HTTP/1.1 201 Created\r\n\r\nHTTP/1.1 207 Multi-Status\r\nContent-Length: 0\r\n\r\n");
  t.dav.setLogin("Aladdin", "open sesame");
  CHECK(t.dav.copy("a b.txt", "/d/\xc3\xa4#"));
  std::string& out = t.client.output;
  CHECK(out.find("COPY /base%20dir/a%20b.txt HTTP/1.1\r\n") == 0 && has(out, "Host: host:81\r\n"));
  CHECK(has(out, "Destination: http://host:81/base%20dir/d/%C3%A4%23\r\n") && has(out, "Overwrite: F\r\n"));
  CHECK(has(out, "Authorization: Basic QWxhZGRpbjpvcGVuIHNlc2FtZQ==\r\n"));
  out = "";
  // a part of the directory could not be deleted
  CHECK(!t.dav.remove("/x/"));
  CHECK_EQ(t.dav.status(), 207);
  CHECK(out.find("DELETE /base%20dir/x HTTP/1.1\r\n") == 0 && !has(out, "Destination") && !has(out, "Overwrite"));
}

TEST(directory_redirect) {
  // the / is added, but we stay on the same server
  const std::string redirect = "HTTP/1.1 301 Moved\r\nLocation: http://other/base%20dir/x/\r\n\r\n";
  FakeServer t(redirect + "HTTP/1.1 201 Created\r\n\r\n" + redirect + "HTTP/1.1 204 No Content\r\n\r\n" + redirect + redirect);
  CHECK(t.dav.rename("/x", "/y"));
  std::string& out = t.client.output;
  size_t second = out.find("MOVE /base%20dir/x/ HTTP/1.1\r\nDestination: http://host:81/base%20dir/y\r\nOverwrite: F\r\n");
  CHECK(out.find("MOVE /base%20dir/x HTTP/1.1\r\n") == 0 && second != std::string::npos);
  CHECK(out.find("Host: host:81\r\n", second) != std::string::npos);
  CHECK(t.dav.remove("/x") && has(out, "DELETE /base%20dir/x/ HTTP/1.1\r\n"));
  // no endless loop
  CHECK(!t.dav.exists("/x") && t.dav.status() == 301);
  // a different redirect is an error
  FakeServer other("HTTP/1.1 302 Found\r\nLocation: /login\r\n\r\nHTTP/1.1 204 No Content\r\n\r\n");
  CHECK(!other.dav.remove("/x") && other.dav.status() == 302);
}

TEST(invalid_url_and_no_connection) {
  HttpWebDAVClient dav;
  CHECK(!dav.mkdir("/a") && dav.status() == 0);
  CHECK(!dav.begin(nullptr) && !dav.begin("/dav") && !dav.begin("ftp://host/") && !dav.begin("http://"));
  CHECK(!dav.mkdir("/a"));
  CHECK(dav.begin(("http://127.0.0.1:" + std::to_string(freePort()) + "/dav").c_str()));
  CHECK(!dav.mkdir("/a") && dav.status() == 0 && !dav.exists("/a"));
  StringPrint out;
  CHECK(!dav.get("/a", out));
}

TEST(incomplete_replies) {
  const std::string ok = "HTTP/1.1 200 OK\r\n";
  auto get = [](const std::string& reply, StringPrint& out) { return FakeServer(reply).dav.get("/a", out); };
  StringPrint out;
  CHECK(get(ok + "Content-Length: 3\r\n\r\nabc", out) && out.text == "abc");
  CHECK(!get(ok + "Content-Length: 4\r\n\r\nabc", out));
  out.text = "";
  CHECK(get(ok + "Transfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n", out) && out.text == "abc");
  CHECK(!get(ok + "Transfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n", out));
  CHECK(!get(ok + "Transfer-Encoding: chunked\r\n\r\n5\r\nabc", out));
  CHECK(get(ok + "Content-Length: 0\r\n\r\n", out));
  // the data could not be written: e.g. the disk is full
  out.max = 1;
  CHECK(!get(ok + "Content-Length: 3\r\n\r\nabc", out));
  auto list = [](const std::string& xml) {
    List<HttpWebDAVEntry> entries;
    return FakeServer("HTTP/1.1 207 Multi-Status\r\nContent-Length: " + std::to_string(xml.size()) + "\r\n\r\n" + xml).dav.list("/", entries);
  };
  CHECK(list("<m><response><href>/a</href></response></m>"));
  CHECK(!list("<m><response><href>/a</href></response>") && !list(""));
}

TEST(names_of_the_server) {
  // the names might be used for local files
  std::string xml = "<m>";
  for (const char* href : {"/base%20dir/d/", "/base%20dir/d/..%2f..%2fx", "/base%20dir/d/%2e%2e", "/base%20dir/d/a%5cb", "/base%20dir/d/a%00b",
                           "http://host:81/base%20dir/d/ok%20%25.txt", "/other/prefix/file"})
    xml += std::string("<response><href>") + href + "</href></response>";
  xml += "</m>";
  FakeServer t("HTTP/1.1 207 Multi-Status\r\nContent-Length: " + std::to_string(xml.size()) + "\r\n\r\n" + xml);
  std::string result;
  CHECK(t.dav.list("d/", [](HttpWebDAVEntry& e, void* ref) { *(std::string*)ref += std::string(e.name.c_str()) + "=" + e.path.c_str() + "\n"; }, &result));
  CHECK_STR(result.c_str(), "ok %.txt=/d/ok %.txt\nfile=/d/file\n");
}

/**
 * @brief ExtensionWebDAV in a separate thread which provides a temporary directory
 */
struct DAVServer {
  std::string path = std::string("/tmp/tinyhttp_davclient_") + std::to_string(getpid());
  int port = freePort();
  WiFiServer wifi;
  HttpServer server{wifi};
  ExtensionWebDAV extension{"/dav", path.c_str()};
  std::atomic<bool> active{true};
  std::thread thread;
  HttpWebDAVClient dav;

  DAVServer(bool writable = true) {
    std::filesystem::create_directories(path);
    extension.setWritable(writable);
    extension.setLogin("user", "secret");
    server.addExtension(extension);
    server.begin(port);
    thread = std::thread([this]() { while (active) server.doLoop(); });
    dav.begin(("http://127.0.0.1:" + std::to_string(port) + "/dav/").c_str());
    dav.setLogin("user", "secret");
  }
  ~DAVServer() {
    active = false;
    thread.join();
    std::filesystem::remove_all(path);
  }
  std::string content(const std::string& name) {
    std::ifstream in(path + "/" + name);
    return in ? std::string(std::istreambuf_iterator<char>(in), {}) : "(missing)";
  }
};

TEST(files) {
  DAVServer t;
  CHECK(t.dav.mkdir("/dir \xc3\xa4") && t.dav.status() == 201);
  CHECK(!t.dav.mkdir("/dir \xc3\xa4") && t.dav.status() == 405);
  CHECK(t.dav.put("/dir \xc3\xa4/a & <b> #%.txt", "hello") && t.content("dir \xc3\xa4/a & <b> #%.txt") == "hello");
  CHECK(t.dav.put("empty", ""));
  StringPrint out;
  CHECK(t.dav.get("/dir \xc3\xa4/a & <b> #%.txt", out) && out.text == "hello");
  CHECK(t.dav.get("/empty", out) && out.text == "hello");
  CHECK(!t.dav.get("/missing", out) && t.dav.status() == 404);

  List<HttpWebDAVEntry> entries;
  CHECK(t.dav.list("/", entries));
  CHECK_EQ(entries.size(), 2);
  entries.clear();
  CHECK(t.dav.list("dir \xc3\xa4/", entries));
  CHECK_EQ(entries.size(), 1);
  HttpWebDAVEntry& entry = *entries.begin();
  CHECK_STR(entry.name.c_str(), "a & <b> #%.txt");
  CHECK_STR(entry.path.c_str(), "/dir \xc3\xa4/a & <b> #%.txt");
  CHECK(entry.size == 5 && !entry.is_directory);
  CHECK_STR(entry.content_type.c_str(), "text/plain");
  // the provided path can be used
  CHECK(t.dav.copy(entry.path.c_str(), "/copy.txt") && t.content("copy.txt") == "hello");
  CHECK(!t.dav.copy("/empty", "/copy.txt") && t.dav.status() == 412 && t.content("copy.txt") == "hello");
  CHECK(t.dav.rename("/copy.txt", "/dir \xc3\xa4/moved") && t.content("copy.txt") == "(missing)");
  CHECK(t.dav.copy("/empty", "/dir \xc3\xa4/moved", true) && t.content("dir \xc3\xa4/moved") == "");

  HttpWebDAVEntry info;
  CHECK(t.dav.info("/", info) && info.is_directory && info.path.equals("/"));
  CHECK(t.dav.info("/empty", info) && !info.is_directory && info.name.equals("empty") && info.path.equals("/empty"));
  CHECK(t.dav.exists("/dir \xc3\xa4/") && !t.dav.exists("/missing"));
  CHECK(t.dav.remove("/dir \xc3\xa4") && !t.dav.exists("/dir \xc3\xa4") && !t.dav.remove("/dir \xc3\xa4"));
}

TEST(many_entries) {
  DAVServer t;
  for (int j = 0; j < 100; j++) std::ofstream(t.path + "/file" + std::to_string(j)) << "x";
  int count = 0;
  CHECK(t.dav.list("/", [](HttpWebDAVEntry& e, void* ref) { *(int*)ref += e.size; }, &count));
  CHECK_EQ(count, 100);
}

TEST(big_files) {
  DAVServer t;
  std::string data;
  for (int j = 0; j < 300000; j++) data += (char)(j * 7 >> 3);
  CHECK(t.dav.put("/big", (const uint8_t*)data.data(), data.size()) && t.content("big") == data);
  MemoryClient in(data);
  CHECK(t.dav.put("/stream", in, data.size()) && t.content("stream") == data);
  StringPrint out;
  CHECK(t.dav.get("/stream", out) && out.text == data);
  // the stream is too short: the server must not keep the file
  MemoryClient part("abc");
  CHECK(!t.dav.put("/part", part, 10) && t.dav.status() == 0);
  delay(300);
  CHECK(t.content("part") == "(missing)");
  // read only the beginning
  uint8_t start[10];
  CHECK(t.dav.open("/big") && t.dav.read(start, 10) > 0 && start[9] == (uint8_t)data[9]);
  CHECK(!t.dav.close() && t.dav.read(start, 10) == 0);
  CHECK(t.dav.exists("/big"));
}

TEST(login_and_read_only) {
  DAVServer t(false);
  CHECK(!t.dav.put("/a", "x") && t.dav.status() == 405);
  CHECK(t.dav.exists("/"));
  t.dav.setLogin("user", "wrong");
  CHECK(!t.dav.exists("/") && t.dav.status() == 401);
}

TEST(no_request_in_callback) {
  DAVServer t;
  std::ofstream(t.path + "/a") << "x";
  CHECK(t.dav.list("/", [](HttpWebDAVEntry& e, void* ref) { CHECK(!((HttpWebDAVClient*)ref)->remove("/a")); }, &t.dav));
  CHECK(t.dav.exists("/a"));
}

int main() { return runTests(); }
