// Tests for StrView and Str
#include <Arduino.h>
#include <math.h>
#include "TinyHttp/Basic/Str.h"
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
  CHECK(!(StrView("abc") == "abcd"));
  CHECK(StrView("abc") != "abcd");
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
  CHECK(str.length() == 3);
}

TEST(insert) {
  Str str("/path");
  str.insert(0, "root");
  CHECK_STR(str.c_str(), "root/path");
  // the length is not updated
  CHECK(str.length() == 9);
}

TEST(set_length) {
  Str str("abcdef");
  str.setLength(3);
  CHECK_STR(str.c_str(), "abc");
  CHECK_EQ(str.length(), 3);
  str.setLengthUndo();
  CHECK_STR(str.c_str(), "abcdef");
  // the new length is saved instead of the old one
  CHECK(str.length() == 6);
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
  CHECK(StrView("1.25").numberOfDecimals() == 2);
}

TEST(replace_all_with_same_text) {
  Str str("a-a");
  str.replaceAll("a", "aa");
  CHECK_STR(str.c_str(), "aa-aa");
}

TEST(ends_with_longer_text) {
  StrView str("end");
  CHECK(!str.endsWith("longer than the end"));
  CHECK(!str.endsWithIgnoreCase("longer than the end"));
}

TEST(trim_only_spaces) {
  Str str("   ");
  str.ltrim();
  CHECK(str.isEmpty());
}

TEST(add_big_double) {
  Str str;
  str = 123456789.25;
  CHECK_STR(str.c_str(), "123456789.25");
  str = 1.05;
  CHECK_STR(str.c_str(), "1.05");
}

// the following tests are based on the comparison with arduino-audio-tools

TEST(str_assign_char) {
  Str str;
  str = 'a';
  CHECK_STR(str.c_str(), "a");
}

TEST(str_add_itself) {
  Str str("0123456789");
  for (int j = 0; j < 5; j++) str += str.c_str();
  CHECK_EQ(str.length(), 320);
  CHECK(str.endsWith("0123456789"));
  CHECK_EQ(strlen(str.c_str()), 320);
}

TEST(str_allocate) {
  Str str;
  str.allocate(20);
  CHECK_EQ(str.length(), 20);
  // the memory must be defined
  for (int j = 0; j <= 20; j++) CHECK_EQ(str.c_str()[j], 0);
}

TEST(str_set_buffer) {
  // a Str manages its own memory: so it must not take over the buffer
  char buffer[20] = "abc";
  Str str("x");
  StrView& view = str;
  view.set(buffer, sizeof(buffer), 3);
  str += "def";
  CHECK_STR(str.c_str(), "abcdef");
  CHECK_STR(buffer, "abc");
}

TEST(str_assign_by_base_class) {
  Str a("first");
  Str b("second");
  StrView& view = a;
  view = static_cast<StrView&>(b);
  a += "!";
  CHECK_STR(a.c_str(), "second!");
  CHECK_STR(b.c_str(), "second");
}

TEST(str_swap) {
  Str a("first");
  Str b("second");
  a.swap(b);
  CHECK_STR(a.c_str(), "second");
  CHECK_STR(b.c_str(), "first");
  // heap with an external buffer: the memory can not be exchanged
  char buffer[20];
  StrView view(buffer, sizeof(buffer));
  view = "buffer";
  a.swap(view);
  CHECK_STR(a.c_str(), "buffer");
  CHECK_STR(buffer, "second");
  view.swap(b);
  CHECK_STR(b.c_str(), "second");
  CHECK_STR(buffer, "first");
}

TEST(view_without_buffer) {
  StrView str;
  str = "abc";
  CHECK_STR(str.c_str(), "abc");
  CHECK_EQ(str.length(), 3);
}

TEST(empty_equals) {
  Str str;
  CHECK(str == "");
  CHECK(str.equals(""));
  CHECK(!str.equals("a"));
}

TEST(change_case) {
  Str str("aBc");
  str.toUpperCase();
  CHECK_STR(str.c_str(), "ABC");
  str.toLowerCase();
  CHECK_STR(str.c_str(), "abc");
  // constants must not be changed
  StrView view("aBc");
  view.toUpperCase();
  view.toLowerCase();
  CHECK_STR(view.c_str(), "aBc");
}

TEST(remove_nothing) {
  Str str("abc");
  str.remove(nullptr);
  str.removeAll(nullptr);
  str.removeAll("");
  CHECK_STR(str.c_str(), "abc");
}

TEST(count_characters) {
  CHECK_EQ(StrView("  a").count(' ', 0), 2);
  CHECK_EQ(StrView("   ").count(' ', 0), 3);
}

TEST(trim_whitespace) {
  Str str("\t abc \t\r\n");
  str.trim();
  CHECK_STR(str.c_str(), "abc");
}

TEST(sign_position) {
  CHECK(StrView("-12").isInteger());
  CHECK(!StrView("1-2").isInteger());
  CHECK(!StrView("12-").isInteger());
  CHECK(StrView("-1.2").isNumber());
  CHECK(!StrView("1.2-").isNumber());
}

TEST(set_length_limits) {
  Str str("abc");
  str.setLength(100);
  CHECK_EQ(str.length(), 3);
  str.setLength(-1);
  CHECK_EQ(str.length(), 0);
  str.setLengthUndo();
  CHECK_STR(str.c_str(), "abc");
}

TEST(negative_positions) {
  Str str("abc");
  CHECK_EQ(str.indexOf('a', -5), 0);
  CHECK_EQ(str.indexOf("a", -5), 0);
  str.insert(-5, "x");
  CHECK_STR(str.c_str(), "xabc");
}

TEST(to_binary) {
  uint8_t data[40];
  memset(data, 0xFF, sizeof(data));
  CHECK_STR(StrView::toBinary(data, 2), "1111111111111111");
  // must not exceed the result buffer
  CHECK(strlen(StrView::toBinary(data, sizeof(data))) > 0);
}

TEST(special_doubles) {
  Str str;
  str = (double)NAN;
  CHECK_STR(str.c_str(), "nan");
  str = (double)INFINITY;
  CHECK_STR(str.c_str(), "inf");
  str = (double)-INFINITY;
  CHECK_STR(str.c_str(), "-inf");
  str = 1e30;
  CHECK_STR(str.c_str(), "ovf");
}

TEST(capacity) {
  Str str;
  str.setCapacity(100);
  CHECK(str.isOnHeap());
  CHECK_EQ(str.capacity(), 100);
  CHECK_EQ(str.maxLength(), 100);
  CHECK(str.isEmpty());
  const char* start = str.c_str();
  str = "abc";
  CHECK(str.c_str() == start);
  CHECK(!StrView("abc").isOnHeap());
  CHECK_EQ(StrView("abc").maxLength(), 3);
}

TEST(new_line_and_digits) {
  CHECK(StrView("\n").isNewLine());
  CHECK(StrView("\r\n").isNewLine());
  CHECK(!StrView("a\n").isNewLine());
  CHECK(!StrView("").isNewLine());
  CHECK(StrView("ab1").containsNumber());
  CHECK(!StrView("ab").containsNumber());
}

TEST(substring_beyond_end) {
  // on the heap, so that the sanitizer reports any invalid access
  char* text = strdup("abc");
  Str str;
  str.substring(text, 1, 100);
  CHECK_STR(str.c_str(), "bc");
  str.substring(text, 50, 100);
  CHECK(str.isEmpty());
  StrView view(text);
  str.substring(view, 2, 100);
  CHECK_STR(str.c_str(), "c");
  free(text);
}

int main() { return runTests(); }
