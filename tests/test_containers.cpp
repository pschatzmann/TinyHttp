// Tests for Vector, List and RingBuffer
#include <Arduino.h>
#include <assert.h>
#include <string.h>
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/RingBuffer.h"
#include "TinyHttp/Basic/Vector.h"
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
  CHECK(vector[1] == 2 && vector[2] == 3);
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
  // not deleted: see ring_buffer_destructor in test_memory
  tinyhttp::RingBuffer& buffer = *new tinyhttp::RingBuffer(3);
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
  CHECK(buffer.write(data, 3) == 3);
  CHECK(buffer.available() == 3);
}

TEST(ring_buffer_binary_data) {
  tinyhttp::RingBuffer& buffer = *new tinyhttp::RingBuffer(10);
  uint8_t data[] = {1, 0, 0xFF, 2};
  for (uint8_t value : data) buffer.write(value);
  uint8_t result[4] = {};
  CHECK_EQ(buffer.read(result, 4), 4);
  CHECK(memcmp(data, result, 4) == 0);
}

TEST(vector_assignment) {
  tinyhttp::Vector<int> a(3, 7);
  tinyhttp::Vector<int> b;
  b = a;
  CHECK_EQ(b.size(), 3);
  CHECK_EQ(b[2], 7);
}

TEST(list_from_array) {
  int data[] = {1, 2, 3};
  tinyhttp::List<int> list(data);
  CHECK_EQ(list.size(), 3);
  CHECK_EQ(list[2], 3);
}

TEST(list_copy) {
  tinyhttp::List<int> a;
  a.push_back(1);
  a.push_back(2);
  tinyhttp::List<int> b(a);
  a.push_back(3);
  CHECK_EQ(b.size(), 2);
  int count = 0;
  for (auto it = b.begin(); it != b.end() && count < 10; ++it) count++;
  CHECK_EQ(count, 2);
}

TEST(list_swap) {
  tinyhttp::List<int> a;
  tinyhttp::List<int> b;
  a.push_back(1);
  a.push_back(2);
  b.push_back(3);
  a.swap(b);
  CHECK_EQ(a.size(), 1);
  CHECK_EQ(b.size(), 2);
  int count = 0;
  for (auto it = a.begin(); it != a.end() && count < 10; ++it) count++;
  CHECK_EQ(count, 1);
  CHECK_EQ(a[0], 3);
  CHECK_EQ(b[1], 2);
}

// the following tests are based on the comparison with arduino-audio-tools

TEST(iterator_postfix) {
  int data[] = {1, 2, 3};
  tinyhttp::Vector<int> vector(data, data + 3);
  auto it = vector.begin();
  CHECK_EQ(*it++, 1);
  CHECK_EQ(*it--, 2);
  CHECK_EQ(*it, 1);
  tinyhttp::List<int> list(data);
  auto lit = list.begin();
  CHECK_EQ(*lit++, 1);
  CHECK_EQ(*lit--, 2);
  CHECK_EQ(*lit, 1);
}

TEST(vector_resize_value) {
  tinyhttp::Vector<int> vector(3, 7);
  // same size
  vector.resize(3, 8);
  CHECK_EQ(vector[0], 8);
  CHECK_EQ(vector[2], 8);
  // new entries do not contain any old data
  vector.clear();
  vector.resize(3);
  CHECK_EQ(vector[2], 0);
}

TEST(vector_move) {
  tinyhttp::Vector<int> a(3, 7);
  int* data = a.data();
  tinyhttp::Vector<int> b(static_cast<tinyhttp::Vector<int>&&>(a));
  CHECK(b.data() == data);
  CHECK_EQ(b.size(), 3);
  CHECK_EQ(a.size(), 0);
  a = static_cast<tinyhttp::Vector<int>&&>(b);
  CHECK(a.data() == data);
  CHECK_EQ(a.size(), 3);
  // an empty vector can be used again
  b.clear();
  b.push_back(1);
  CHECK_EQ(b[0], 1);
}

TEST(vector_empty) {
  tinyhttp::Vector<int> vector(0);
  CHECK(vector.data() == nullptr);
  CHECK(vector.begin() == vector.end());
  vector.shrink_to_fit();
  tinyhttp::Vector<int> copy(vector);
  CHECK_EQ(copy.size(), 0);
  copy.push_back(1);
  CHECK_EQ(copy[0], 1);
}

TEST(list_insert_invalid) {
  tinyhttp::List<int> list;
  list.push_back(1);
  CHECK(!list.insert(list.rend(), 2));
  CHECK_EQ(list.size(), 1);
}

TEST(vector_assign) {
  int data[] = {1, 2, 3, 4};
  tinyhttp::Vector<int> from(data, data + 4);
  tinyhttp::Vector<int> vector;
  vector.assign(from.begin() + 1, from.end());
  CHECK_EQ(vector.size(), 3);
  CHECK_EQ(vector[0], 2);
  CHECK_EQ(vector[2], 4);
  vector.assign(30, 5);
  CHECK_EQ(vector.size(), 30);
  CHECK_EQ(vector[29], 5);
  CHECK_EQ((vector.begin() + 1 + 2).pos(), 3);
}

TEST(list_iterator_offset) {
  int data[] = {1, 2, 3};
  tinyhttp::List<int> list(data);
  CHECK_EQ(*(list.begin() + 2), 3);
  CHECK_EQ(*(list.end() - 2), 2);
  CHECK((list.begin() + 10) == list.end());
}

// counts the entries and the allocated memory
static int liveObjects = 0;
static int liveMemory = 0;
struct Counted {
  int value = 0;
  Counted() { liveObjects++; }
  Counted(int value) : value(value) { liveObjects++; }
  Counted(const Counted& copy) : value(copy.value) { liveObjects++; }
  Counted& operator=(const Counted&) = default;
  ~Counted() { liveObjects--; }
};
template <class T>
struct CountingAllocator {
  T* allocate(size_t n) {
    liveMemory += n;
    return tinyhttp::AllocatorPSRAM<T>().allocate(n);
  }
  void deallocate(T* data, size_t n) {
    liveMemory -= n;
    tinyhttp::AllocatorPSRAM<T>().deallocate(data, n);
  }
};

TEST(vector_allocator) {
  {
    tinyhttp::Vector<Counted, CountingAllocator<Counted>> vector(2);
    for (int j = 0; j < 100; j++) vector.push_back(j);
    CHECK(liveMemory >= 100);
    CHECK_EQ(liveObjects, liveMemory);
    vector.erase(vector.begin());
    vector.push_front(5);
    tinyhttp::Vector<Counted, CountingAllocator<Counted>> copy(vector);
    vector.resize(10);
    vector.shrink_to_fit();
    CHECK_EQ(vector.capacity(), 10);
    vector.swap(copy);
    copy = vector;
    CHECK_EQ(copy[0].value, 5);
    CHECK_EQ(copy[99].value, 99);
    CHECK_EQ(liveObjects, liveMemory);
    copy.clear();
    copy.shrink_to_fit();
  }
  CHECK_EQ(liveObjects, 0);
  CHECK_EQ(liveMemory, 0);
}

TEST(ring_buffer_move) {
  tinyhttp::RingBuffer buffer(2);
  buffer = tinyhttp::RingBuffer(5);
  CHECK_EQ(buffer.availableToWrite(), 5);
  uint8_t data[] = {'a', 'b', 'c'};
  CHECK_EQ(buffer.write(data, 3), 3);
  CHECK_EQ(buffer.read(), 'a');
  tinyhttp::RingBuffer other(1);
  other = static_cast<tinyhttp::RingBuffer&&>(buffer);
  CHECK_EQ(other.available(), 2);
  CHECK_EQ(other.read(), 'b');
  CHECK_EQ(other.read(), 'c');
  CHECK_EQ(other.read(), -1);
  // the content was exchanged
  CHECK_EQ(buffer.available(), 0);
  CHECK_EQ(buffer.availableToWrite(), 1);
}

TEST(ring_buffer_empty) {
  tinyhttp::RingBuffer buffer(0);
  CHECK_EQ(buffer.availableToWrite(), 0);
  CHECK_EQ(buffer.write((uint8_t)'a'), 0);
  CHECK_EQ(buffer.read(), -1);
}

int main() { return runTests(); }
