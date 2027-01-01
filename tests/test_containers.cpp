// Tests for Vector, List and RingBuffer
#include <Arduino.h>
#include <assert.h>
#include <string.h>
#include "Basic/List.h"
#include "Basic/RingBuffer.h"
#include "Basic/Vector.h"
#include "TestUtils.h"

TEST(vector_push_and_pop) {
  tinyhttp::Vector<int> vector(2);
  CHECK(vector.empty());
  for (int j = 0; j < 100; j++) vector.push_back(j);
  CHECK_EQ(vector.size(), 100);
  for (int j = 0; j < 100; j++) CHECK_EQ(vector[j], j);
  CHECK_EQ(vector.back(), 99);
  vector.pop_back();
  CHECK_EQ(vector.back(), 98);
  vector.pop_front();
  CHECK_EQ(vector[0], 1);
  CHECK_EQ(vector.size(), 98);
  vector.clear();
  CHECK(vector.empty());
  vector.pop_back();
  CHECK_EQ(vector.size(), 0);
}

TEST(vector_iterate_and_erase) {
  int data[] = {1, 2, 3, 4};
  tinyhttp::Vector<int> vector(data, data + 4);
  vector.erase(vector.begin() + 1);
  CHECK_EQ(vector.size(), 3);
  int sum = 0;
  for (int value : vector) sum = sum * 10 + value;
  CHECK_EQ(sum, 134);
}

TEST(vector_copy_swap_resize) {
  tinyhttp::Vector<int> a(3, 7);
  CHECK_EQ(a.size(), 3);
  tinyhttp::Vector<int> b(a);
  b[0] = 1;
  CHECK_EQ(a[0], 7);
  b.resize(5);
  CHECK_EQ(b.size(), 5);
  CHECK_EQ(b[0], 1);
  CHECK_EQ(b[2], 7);
  a.swap(b);
  CHECK_EQ(a.size(), 5);
  CHECK_EQ(b.size(), 3);
  CHECK_EQ(a[0], 1);
}

TEST(vector_push_front) {
  tinyhttp::Vector<int> vector;
  vector.push_back(2);
  vector.push_back(3);
  vector.push_front(1);
  CHECK_EQ(vector.size(), 3);
  CHECK_EQ(vector[0], 1);
  // the existing values are moved in the wrong direction
  KNOWN_BUG(vector[1] == 2 && vector[2] == 3);
}

TEST(list_push_and_pop) {
  tinyhttp::List<int> list;
  CHECK(list.empty());
  CHECK(!list.pop_front());
  list.push_back(2);
  list.push_back(3);
  list.push_front(1);
  CHECK_EQ(list.size(), 3);
  for (int j = 0; j < 3; j++) CHECK_EQ(list[j], j + 1);
  int value = 0;
  CHECK(list.pop_front(value));
  CHECK_EQ(value, 1);
  CHECK(list.pop_back(value));
  CHECK_EQ(value, 3);
  CHECK_EQ(list.size(), 1);
  list.clear();
  CHECK(list.empty());
  CHECK(list.begin() == list.end());
}

TEST(list_insert_and_erase) {
  tinyhttp::List<int> list;
  list.push_back(1);
  list.push_back(3);
  CHECK(list.insert(list.begin() + 1, 2));
  int sum = 0;
  for (auto it = list.begin(); it != list.end(); ++it) sum = sum * 10 + *it;
  CHECK_EQ(sum, 123);
  CHECK(list.erase(list.begin() + 1));
  CHECK(!list.erase(list.end()));
  sum = 0;
  for (auto it = list.rbegin(); it != list.rend(); --it) sum = sum * 10 + *it;
  CHECK_EQ(sum, 31);
  list.clear();
}

TEST(ring_buffer) {
  // this is not deleted, because the destructor uses delete instead of delete[]
  static tinyhttp::RingBuffer& buffer = *new tinyhttp::RingBuffer(3);
  CHECK_EQ(buffer.read(), -1);
  // write more then the size in total to test the wrap around
  for (int j = 0; j < 5; j++) {
    buffer.write((uint8_t)('a' + j));
    buffer.write((uint8_t)('A' + j));
    CHECK_EQ(buffer.available(), 2);
    CHECK_EQ(buffer.availableToWrite(), 1);
    CHECK_EQ(buffer.peek(), 'a' + j);
    CHECK_EQ(buffer.read(), 'a' + j);
    CHECK_EQ(buffer.read(), 'A' + j);
  }
  uint8_t data[] = {'x', 'y', 'z'};
  // write(ch) returns 0, so that the array version stops after one character
  KNOWN_BUG(buffer.write(data, 3) == 3);
  KNOWN_BUG(buffer.available() == 3);
}

int main() { return runTests(); }
