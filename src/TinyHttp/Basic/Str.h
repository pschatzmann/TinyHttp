#pragma once

#include "TinyHttp/Basic/StrView.h"
#include "TinyHttp/Basic/Vector.h"

namespace tinyhttp {

/**
 * @brief Str which keeps the data on the heap. We grow the allocated
 * memory only if the copy source is not fitting.
 *
 * While it should be avoided to use a lot of heap allocatioins in
 * embedded devices it is sometimes more convinent to allocate a string
 * once on the heap and have the insurance that it might grow
 * if we need to process an unexpected size.
 *
 * We also need to use this if we want to manage a vecor of strings.
 * The memory is managed by a Vector.
 * @author Phil Schatzmann
 * @copyright GPLv3
 */

class Str : public StrView {
 public:
  Str() : StrView() { is_const = false; }

  Str(int initialAllocatedLength) : Str() { maxlen = initialAllocatedLength; }

  Str(const StrView& source) : Str() { set(source); }

  Str(const Str& source) : Str() { set(source); }

  Str(const char* str) : Str() { set(str); }

  // move constructor
  Str(Str&& obj) : Str() { swap(obj); }

  // move assignment
  Str& operator=(Str&& obj) {
    if (this != &obj) swap(obj);
    return *this;
  }

  // copy assignment
  Str& operator=(const Str& obj) {
    if (this != &obj) set(obj);
    return *this;
  }

  Str& operator=(const StrView& obj) {
    if (this != &obj) set(obj);
    return *this;
  }

  using StrView::set;

  /// A Str manages its own memory: so we copy the content of the buffer
  void set(char source[], int maxlen, int len = 0,
           bool isConst = false) override {
    grow(maxlen);
    if (source == nullptr) len = 0;
    copyChars(source == nullptr ? "" : source, len);
  }

  /// clears the string and releases the memory
  void clear() override {
    vector.clear();
    vector.shrink_to_fit();
    chars = nullptr;
    len = 0;
    savedLen = -1;
  }

  /// exchanges the memory
  void swap(Str& other) {
    vector.swap(other.vector);
    chars = vector.data();
    other.chars = other.vector.data();
    int tmp = len;
    len = other.len;
    other.len = tmp;
    tmp = maxlen;
    maxlen = other.maxlen;
    other.maxlen = tmp;
    savedLen = other.savedLen = -1;
  }

  /// A view does not own any memory, so we exchange the characters: this is not
  /// possible for constants
  void swap(StrView& other) override {
    if (other.isOnHeap()) {
      swap(static_cast<Str&>(other));
    } else if (!other.isConst()) {
      Str tmp(other);
      other.set(*this);
      swap(tmp);
    }
  }

  bool isOnHeap() override { return true; }

  bool isConst() override { return false; }

  void operator=(const char* str) override { set(str); }

  void operator=(char* str) override { set((const char*)str); }

  void operator=(char c) override { set(c); }

  void operator=(int v) override { set(v); }

  void operator=(double v) override { set(v); }

  size_t capacity() { return maxlen; }

  void setCapacity(size_t newLen) { grow(newLen); }

  // make sure that the max size is allocated
  void allocate(int len = -1) {
    int new_size = len < 0 ? maxlen : len;
    grow(new_size);
    this->len = new_size;
    chars[new_size] = 0;
  }

 protected:
  // contains the characters and the terminating 0
  Vector<char> vector{0};

  bool grow(int newMaxLen) override {
    if (chars != nullptr && newMaxLen <= maxlen) return false;
    // we use at minimum the defined maxlen
    int newSize = newMaxLen > maxlen ? newMaxLen : maxlen;
    // avoid an allocation for each added character
    if (chars != nullptr && newSize < maxlen + maxlen / 2) {
      newSize = maxlen + maxlen / 2;
    }
    // the existing characters are kept and the new ones are 0
    vector.resize(newSize + 1);
    chars = vector.data();
    maxlen = newSize;
    return true;
  }
};

}  // namespace tinyhttp
