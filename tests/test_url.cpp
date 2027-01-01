// Tests for Url, UrlExtractor and MimeResolver
#include <Arduino.h>
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Server/Url.h"
#include "TinyHttp/Utils/MimeResolver.h"
#include "TinyHttp/Utils/SDFileNameMgr.h"
#include "TinyHttp/Utils/UrlExtractor.h"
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
  CHECK(strcmp(url.host(), "host") == 0);
  CHECK(url.port() == 80);
}

TEST(url_without_path) {
  Url url("http://host");
  CHECK_STR(url.host(), "host");
  CHECK_EQ(url.port(), 80);
  CHECK_STR(url.path(), "/");
  CHECK_STR(url.urlRoot(), "http://host");
}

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

TEST(mime_resolver_common_types) {
  MimeResolver resolver;
  CHECK_STR(resolver.getMime("/index.html"), "text/html");
  CHECK_STR(resolver.getMime("image.jpg"), "image/jpeg");
}

TEST(sd_file_names) {
  SDFileNameMgr mgr;
  mgr.setRootUrl("https://www.host.ch");
  CHECK_STR(mgr.getName("https://www.host.ch/test/longpathname/test").c_str(),
            "/test/longpath/name/test.htm");
  CHECK_STR(mgr.getName("file", "image/png").c_str(), "/file.png");
}

TEST(sd_file_names_flexible) {
  SDFileNameMgr mgr;
  mgr.setRootUrl("http://host");
  mgr.setTargetPath("dump/site/");
  CHECK_STR(mgr.targetPath(), "/dump/site");
  CHECK_STR(mgr.getName("http://host/longpathname/file").c_str(),
            "/dump/site/longpath/name/file.htm");
  mgr.setMaxNameLength(0);
  CHECK_STR(mgr.getName("http://host/longpathname/a-long-file").c_str(),
            "/dump/site/longpathname/a-long-file.htm");
  CHECK_STR(mgr.getName("http://host/index.html", "text/html; charset=UTF-8").c_str(),
            "/dump/site/index.html");
  mgr.setTargetPath("");
  CHECK_STR(mgr.getName("http://host/a.png", "image/png").c_str(), "/a.png");
}

TEST(sd_file_names_split_last) {
  SDFileNameMgr mgr;
  CHECK_STR(mgr.getName("/a/1234567890").c_str(), "/a/12345678/90.htm");
}

TEST(relative_url) {
  Url url("/index.html");
  CHECK_STR(url.path(), "/index.html");
  CHECK_STR(url.url(), "/index.html");
  CHECK_STR(url.host(), "");
}

TEST(url_fragment) {
  Url url("http://host/a?x=1#part/b");
  CHECK_STR(url.path(), "/a?x=1");
  CHECK_STR(url.url(), "http://host/a?x=1#part/b");
  CHECK_STR(Url("http://host#part").path(), "/");
  CHECK_STR(Url("/a#part").path(), "/a");
}

TEST(url_with_user) {
  Url url("http://user:p@ss@host:81/a@b:c");
  CHECK_STR(url.host(), "host");
  CHECK_EQ(url.port(), 81);
  CHECK_STR(url.path(), "/a@b:c");
  CHECK_EQ(Url("https://user:pw@host/").port(), 443);
}

TEST(url_ipv6) {
  Url url("http://[fe80::1]:8080/a");
  CHECK_STR(url.host(), "fe80::1");
  CHECK_EQ(url.port(), 8080);
  CHECK_EQ(Url("http://[::1]/").port(), 80);
}

TEST(relative_url_with_url_in_query) {
  Url url("/login?from=http://host/a");
  CHECK_STR(url.path(), "/login?from=http://host/a");
  CHECK_STR(url.host(), "");
}

TEST(mime_resolver_ignores_case) {
  MimeResolver resolver;
  CHECK_STR(resolver.getMime("/INDEX.HTM"), "text/html");
  CHECK_STR(resolver.getExtension("Image/GIF"), ".gif");
}

TEST(sd_file_names_with_invalid_characters) {
  SDFileNameMgr mgr;
  mgr.setMaxNameLength(0);
  mgr.setRootUrl("http://host");
  CHECK_STR(mgr.getName("http://host/a?b=c:d*e", "text/html").c_str(), "/a_b=c_d_e.htm");
  mgr.setTargetPath("/dump");
  CHECK_STR(mgr.getName("http://host/../../x", "text/html").c_str(), "/dump/__/__/x.htm");
  SDFileNameMgr copy(mgr);
  CHECK_STR(copy.targetPath(), "/dump");
}

int main() { return runTests(); }
