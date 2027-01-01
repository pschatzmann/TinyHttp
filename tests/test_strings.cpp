// Tests for StrView and Str
#include <Arduino.h>
#include "Basic/Str.h"
#include "TestUtils.h"

using namespace tinyhttp;

TEST(view_of_constant) {
  StrView str("hello");
  CHECK(str.isConst());
  CHECK_EQ(str.length(), 5);
  CHECK_STR(str.c_str(), "hello");
  // constants must not be changed
  str.add(" world");
  CHECK_STR(str.c_str(), "hello");
  CHECK(StrView(nullptr).isEmpty());
}

TEST(view_of_buffer_respects_size) {
  char buffer[10];
  StrView str(buffer, sizeof(buffer));
  CHECK(str.isEmpty());
  str = "abc";
  str += "defghijkl";
  CHECK_STR(str.c_str(), "abcdefghi");
  CHECK_EQ(str.length(), 9);
}

TEST(add_values) {
  Str str(40);
  str = "a";
  str += 12;
  str += 'b';
  str += -3;
  CHECK_STR(str.c_str(), "a12b-3");
  str = 3.14159;
  CHECK_STR(str.c_str(), "3.14");
  str = -2.5;
  CHECK_STR(str.c_str(), "-2.50");
}

TEST(str_grows) {
  Str str(2);
  for (int j = 0; j < 50; j++) str += "0123456789";
  CHECK_EQ(str.length(), 500);
  CHECK(str.capacity() >= 500);
  CHECK(str.endsWith("789"));
}

TEST(str_copies_are_independent) {
  Str a("first");
  Str b(a);
  Str c;
  c = a;
  a = "changed";
  CHECK_STR(b.c_str(), "first");
  CHECK_STR(c.c_str(), "first");
}

TEST(compare) {
  Str str("Content-Type");
  CHECK(str.equals("Content-Type"));
  CHECK(!str.equals("content-type"));
  CHECK(!str.equals(nullptr));
  CHECK(str.equalsIgnoreCase("content-TYPE"));
  CHECK(!str.equalsIgnoreCase("content"));
  CHECK(str.startsWith("Content"));
  CHECK(!str.startsWith("Type"));
  CHECK(str.endsWith("Type"));
  CHECK(!str.endsWith("type"));
  CHECK(str.endsWithIgnoreCase("type"));
  CHECK(str == "Content-Type");
  CHECK(str != "Accept");
  CHECK(StrView("abc") == StrView("abc"));
  CHECK(!(StrView("abc") == StrView("abcd")));
  // only the characters up to the length of the left side are compared
  KNOWN_BUG(!(StrView("abc") == "abcd"));
  KNOWN_BUG(StrView("abc") != "abcd");
}

TEST(search) {
  StrView str("one,two,one");
  CHECK_EQ(str.indexOf("one"), 0);
  CHECK_EQ(str.indexOf("one", 1), 8);
  CHECK_EQ(str.indexOf(','), 3);
  CHECK_EQ(str.indexOf(',', 4), 7);
  CHECK_EQ(str.lastIndexOf("one"), 8);
  CHECK_EQ(str.indexOf("three"), -1);
  CHECK(str.contains("two"));
  CHECK(!str.contains("three"));
}

TEST(matches) {
  CHECK(StrView("/index.html").matches("/index.html"));
  CHECK(!StrView("/index.html").matches("/index"));
  CHECK(!StrView("/index").matches("/index.html"));
  CHECK(StrView("/files/a/b.mp3").matches("/files/*"));
  CHECK(StrView("/files/a/b.mp3").matches("*.mp3"));
  CHECK(!StrView("/files/a/b.mp3").matches("*.wav"));
  CHECK(!StrView("/other/a").matches("/files/*"));
  CHECK(StrView("/a1").matches("/a?"));
  CHECK(!StrView("/a12").matches("/a?"));
}

TEST(replace_and_remove) {
  Str str("a-b-c");
  CHECK(str.replace("-", "+++"));
  CHECK_STR(str.c_str(), "a+++b-c");
  CHECK(!str.replace("x", "y"));
  CHECK(str.replaceAll("+", ""));
  CHECK_STR(str.c_str(), "ab-c");
  CHECK_EQ(str.length(), 4);
  str = "xaxbx";
  str.remove("x");
  CHECK_STR(str.c_str(), "axbx");
  str.removeAll("x");
  CHECK_STR(str.c_str(), "ab");
  CHECK_EQ(str.length(), 2);
}

TEST(substring) {
  StrView from("0123456789");
  Str str(3);
  str.substring(from, 2, 8);
  CHECK_STR(str.c_str(), "234567");
  CHECK_EQ(str.length(), 6);
  str.substring("abcdef", 0, 2);
  CHECK_STR(str.c_str(), "ab");
}

TEST(trim) {
  Str str("  abc  ");
  str.rtrim();
  CHECK_STR(str.c_str(), "  abc");
  CHECK_EQ(str.length(), 5);
  str.ltrim();
  CHECK_STR(str.c_str(), "abc");
  // the characters are moved but the length is not updated
  KNOWN_BUG(str.length() == 3);
}

TEST(insert) {
  Str str("/path");
  str.insert(0, "root");
  CHECK_STR(str.c_str(), "root/path");
  // the length is not updated
  KNOWN_BUG(str.length() == 9);
}

TEST(set_length) {
  Str str("abcdef");
  str.setLength(3);
  CHECK_STR(str.c_str(), "abc");
  CHECK_EQ(str.length(), 3);
  str.setLengthUndo();
  CHECK_STR(str.c_str(), "abcdef");
  // the new length is saved instead of the old one
  KNOWN_BUG(str.length() == 6);
}

TEST(convert) {
  CHECK_EQ(StrView("123").toInt(), 123);
  CHECK_EQ(StrView("-123").toLong(), -123);
  CHECK_EQ(StrView("1.5").toFloat(), 1.5);
  CHECK_EQ(StrView("2.25").toDouble(), 2.25);
  CHECK_EQ(StrView("").toInt(), 0);
  Str str("aBc");
  str.toUpperCase();
  CHECK_STR(str.c_str(), "ABC");
  str.toLowerCase();
  CHECK_STR(str.c_str(), "abc");
}

TEST(number_checks) {
  CHECK(StrView("-12").isInteger());
  CHECK(!StrView("1.2").isInteger());
  CHECK(StrView("1.2").isNumber());
  CHECK(!StrView("1.2.3").isNumber());
  CHECK(!StrView("abc").isNumber());
  CHECK(!StrView("").isNumber());
  // always returns 0
  KNOWN_BUG(StrView("1.25").numberOfDecimals() == 2);
}

int main() { return runTests(); }
