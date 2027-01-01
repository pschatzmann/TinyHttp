// Tests for Url, UrlExtractor and MimeResolver
#include <Arduino.h>
#include "Basic/Str.h"
#include "Server/Url.h"
#include "Utils/MimeResolver.h"
#include "Utils/UrlExtractor.h"
#include "TestUtils.h"

using namespace tinyhttp;

TEST(url_with_port) {
  Url url("http://pschatzmann.ch:8080/path1/path2?a=1");
  CHECK_STR(url.protocol(), "http");
  CHECK_STR(url.host(), "pschatzmann.ch");
  CHECK_EQ(url.port(), 8080);
  CHECK_STR(url.path(), "/path1/path2?a=1");
  CHECK_STR(url.urlRoot(), "http://pschatzmann.ch:8080");
  CHECK_STR(url.url(), "http://pschatzmann.ch:8080/path1/path2?a=1");
}

TEST(url_default_ports) {
  CHECK_EQ(Url("http://host/").port(), 80);
  CHECK_EQ(Url("https://host/").port(), 443);
  CHECK_EQ(Url("ftp://host/").port(), 21);
  CHECK_EQ(Url("other://host/").port(), -1);
}

TEST(url_can_be_replaced) {
  Url url("https://a-rather-long-host-name.example.com/a/long/path/to/a/file");
  url.setUrl("http://b/c");
  CHECK_STR(url.protocol(), "http");
  CHECK_STR(url.host(), "b");
  CHECK_EQ(url.port(), 80);
  CHECK_STR(url.path(), "/c");
}

TEST(url_with_colon_in_path) {
  Url url("http://host/a:b");
  // the colon of the path is used as start of the port
  KNOWN_BUG(strcmp(url.host(), "host") == 0);
  KNOWN_BUG(url.port() == 80);
}

// Note: a url without path (http://host) is not tested, because Url::parse()
// is then reading in front of the string

TEST(url_extractor) {
  UrlExtractor extractor("http://");
  extractor.setString(
      "<a href=\"http://a.com/1\">1</a> http://ignored.com "
      "<a href='http://b.com/2'>2</a>");
  Str url(80);
  CHECK(extractor.nextUrl(url));
  CHECK_STR(url.c_str(), "http://a.com/1");
  CHECK(extractor.nextUrl(url));
  CHECK_STR(url.c_str(), "http://b.com/2");
  CHECK(!extractor.nextUrl(url));
  extractor.restart();
  CHECK(extractor.nextUrl(url));
  CHECK_STR(url.c_str(), "http://a.com/1");
}

TEST(mime_resolver) {
  MimeResolver resolver;
  CHECK_STR(resolver.getMime("/index.htm"), "text/html");
  CHECK_STR(resolver.getMime("style.css"), "text/css");
  CHECK_STR(resolver.getMime("image.png"), "image/png");
  CHECK_STR(resolver.getMime("file.unknown"), nullptr);
  CHECK_STR(resolver.getExtension("image/gif"), ".gif");
  CHECK_STR(resolver.getExtension("unknown/type"), nullptr);
}

TEST(mime_resolver_with_own_table) {
  MimeExtension table[] = {{".mp3", "audio/mpeg"}, {nullptr, nullptr}};
  MimeResolver resolver(table);
  CHECK_STR(resolver.getMime("a.mp3"), "audio/mpeg");
  CHECK_STR(resolver.getMime("a.css"), nullptr);
}

int main() { return runTests(); }
