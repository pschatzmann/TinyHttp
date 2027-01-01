#pragma once

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tinyhttp {

/**
 * @brief A simple  wrapper to provide string functions on char*.
 * If the underlying char* is a const we do not allow any updates; The ownership
 * of the chr* must be managed externally!
 * @author Phil Schatzmann
 * @copyright GPLv3
 */

class StrView {
 public:
  StrView() = default;

  /// Creates a Str for string constant
  StrView(const char* chars) {
    if (chars != nullptr) {
      int len = strlen(chars);
      set((char*)chars, len, len, true);
    } else {
      this->is_const = true;
      clear();
    }
  }

  /// Creates a Str with the indicated buffer
  StrView(char chars[], int maxlen, int len = 0) {
    set(chars, maxlen, len, false);
  }

  StrView(const StrView&) = default;

  /// A view refers to the same characters as the source. If this is a Str we
  /// need to copy the characters, because it manages its own memory
  StrView& operator=(const StrView& alt) {
    if (this == &alt) return *this;
    if (isOnHeap()) {
      set(alt);
    } else {
      chars = alt.chars;
      is_const = alt.is_const;
      len = alt.len;
      maxlen = alt.maxlen;
      savedLen = -1;
    }
    return *this;
  }

  /// assigs a value
  virtual void set(const char* alt) {
    if (alt == nullptr) {
      if (this->isConst()) this->chars = nullptr;
      setEmpty();
    } else if (this->isConst()) {
      /// if the Str is a const we replace the pointer
      this->chars = (char*)alt;
      this->len = strlen(alt);
      this->maxlen = this->len;
    } else {
      /// if the Str is an external buffer we need to copy
      copyChars(alt, strlen(alt));
    }
  }

  /// assigs from another Str value
  virtual void set(const StrView& alt) {
    if (this->isConst()) {
      /// if the Str is a const we replace the pointer
      this->chars = alt.chars;
      this->len = alt.len;
      this->maxlen = alt.len;
    } else if (alt.chars == nullptr) {
      setEmpty();
    } else {
      /// if the Str is an external buffer we need to copy
      copyChars(alt.chars, alt.len);
    }
  }

  virtual void set(const char c) {
    setEmpty();
    add(c);
  }

  virtual void set(int value) {
    setEmpty();
    add(value);
  }

  virtual void set(double value, int precision = 2, int withd = 0) {
    setEmpty();
    add(value, precision, withd);
  }

  virtual void swap(StrView& str) {
    if (str.isOnHeap()) {
      // the other string manages its own memory
      str.swap(*this);
      return;
    }
    char* cpy_chars = chars;
    bool cpy_is_const = is_const;
    int cpy_len = len;
    int cpy_maxlen = maxlen;

    chars = str.chars;
    is_const = str.is_const;
    len = str.len;
    maxlen = str.maxlen;

    str.chars = cpy_chars;
    str.is_const = cpy_is_const;
    str.len = cpy_len;
    str.maxlen = cpy_maxlen;
    savedLen = str.savedLen = -1;
  }

  /// assigns a memory buffer
  virtual void set(char chars[], int maxlen, int len = 0,
                   bool isConst = false) {
    this->chars = chars;
    this->maxlen = maxlen;
    this->len = len;
    this->is_const = isConst;
    if (chars != nullptr && len == 0 && !isConst) {
      this->chars[0] = 0;
    }
  }

  /// adds a int value
  virtual void add(int value) {
    char number[12];
    snprintf(number, sizeof(number), "%d", value);
    add((const char*)number);
  }

  /// adds a double value
  virtual void add(double value, int precision = 2, int withd = 0) {
    char number[60];
    floatToString(number, sizeof(number), value, precision, withd);
    add((const char*)number);
  }

  /// adds a string
  virtual void add(const char* append) {
    if (!isConst() && append != nullptr) addChars(append, strlen(append));
  }

  /// adds the indicated number of characters: no terminating 0 is needed
  void add(const char* append, int appendLen) {
    if (!isConst() && append != nullptr && appendLen > 0)
      addChars(append, appendLen);
  }

  /// adds a character
  virtual void add(const char c) {
    if (!isConst()) addChars(&c, 1);
  }

  /// checks if the string equals indicated parameter string
  virtual bool equals(const char* str) {
    if (str == nullptr) return false;
    if (chars == nullptr) return *str == 0;
    return strcmp(this->chars, str) == 0;
  }

  /// checks if the string starts with the indicated substring
  virtual bool startsWith(const char* str) {
    if (str == nullptr || chars == nullptr) return false;
    int len = strlen(str);
    return strncmp(this->chars, str, len) == 0;
  }

  /// checks if the string ends with the indicated substring
  virtual bool endsWith(const char* str) {
    if (str == nullptr) return false;
    int endlen = strlen(str);
    if (endlen > len || chars == nullptr) return false;
    return strncmp(this->chars + (len - endlen), str, endlen) == 0;
  }

  /// checks if the string ends with the indicated substring
  virtual bool endsWithIgnoreCase(const char* str) {
    if (str == nullptr) return false;
    int endlen = strlen(str);
    if (endlen > len || chars == nullptr) return false;
    return strncmp_i(this->chars + (len - endlen), str, endlen) == 0;
  }

  /// virtual bool matches(const char* match){
  ///     int m_size = strlen(match);
  ///     if (length() < m_size)
  ///         return false;
  ///     if (strncmp(this->chars,match,m_size-1)!=0)
  ///         return false;
  ///     if (match[m_size-1]=='*' || match[m_size-1]==this->chars[m_size-1] ){
  ///         return true;
  ///     }
  ///     return false;
  /// }

  /// file matching supporting * and ? - replacing regex which is not supported
  /// in all environments
  virtual bool matches(const char* pattern) {
    if (chars == nullptr || pattern == nullptr) return false;
    const char* line = this->chars;
    // position after the last * and the corresponding position in the line
    const char* last_pattern_start = nullptr;
    const char* last_line_start = nullptr;
    while (*line) {
      if (*pattern == '*') {
        last_pattern_start = ++pattern;
        last_line_start = line;
      } else if (*pattern == '?' || *pattern == *line) {
        pattern++;
        line++;
      } else if (last_pattern_start != nullptr) {
        // the last * needs to cover one more character
        pattern = last_pattern_start;
        line = ++last_line_start;
      } else {
        return false;
      }
    }
    while (*pattern == '*') pattern++;
    return *pattern == '\0';
  }

  /// provides the position of the the indicated character after the indicated
  /// start position
  virtual int indexOf(const char c, int start = 0) {
    if (start < 0) start = 0;
    for (int j = start; j < len; j++) {
      if (c == chars[j]) {
        return j;
      }
    }
    return -1;
  }

  /// checks if the string contains a substring
  virtual bool contains(const char* str) { return indexOf(str) != -1; }

  /// provides the position of the the indicated substring after the indicated
  /// start position
  virtual int indexOf(const char* cont, int start = 0) {
    if (chars == nullptr || cont == nullptr) return -1;
    if (start < 0) start = 0;
    int contLen = strlen(cont);
    for (int j = start; j < len; j++) {
      char* pt = chars + j;
      if (strncmp(pt, cont, contLen) == 0) {
        return j;
      }
    }
    return -1;
  }

  /// provides the position of the last occurrence of the indicated substring
  virtual int lastIndexOf(const char* cont) {
    if (chars == nullptr || cont == nullptr) return -1;
    int contLen = strlen(cont);
    for (int j = (len - contLen); j >= 0; j--) {
      if (strncmp(cont, chars + j, contLen) == 0) {
        return j;
      }
    }
    return -1;
  }

  /// we can assign a const char*
  virtual void operator=(const char* str) { set(str); }

  /// we can assign a char*
  virtual void operator=(char* str) { set(str); }

  /// we can assign a char
  virtual void operator=(char c) { set(c); }

  /// we can assign a double
  virtual void operator=(double val) { set(val); }

  /// we can assign an int
  virtual void operator=(int value) { set(value); }

  /// shift characters to the right -> we just move the pointer
  virtual void operator<<(int n) {
    if (n <= 0 || chars == nullptr) return;
    if (n > len) n = len;
    if (isConst()) {
      this->chars += n;
    } else {
      memmove(this->chars, this->chars + n, len - n + 1);
    }
    this->len -= n;
  }

  virtual char operator[](int index) { return chars[index]; }

  /// adds a substring at the end of the string
  virtual void operator+=(const char* str) { add(str); }

  /// adds a int at the end of the string
  virtual void operator+=(int value) { add(value); }

  /// adds a double at the end of the string
  virtual void operator+=(double value) { add(value); }

  /// adds a character
  virtual void operator+=(const char value) { add(value); }

  /// checks if the indicated string is equal to the current string
  virtual bool operator==(const StrView& alt) const {
    if (this->len != alt.len) return false;
    return len == 0 || strncmp(this->chars, alt.chars, this->len) == 0;
  }

  /// checks if the indicated string is equal to the current string
  virtual bool operator==(const char* alt) const {
    if (alt == nullptr) return chars == nullptr;
    if ((size_t)this->len != strlen(alt)) return false;
    return len == 0 || strncmp(this->chars, alt, this->len) == 0;
  }

  /// checks if the indicated string is different from the current string
  virtual bool operator!=(const StrView& alt) const { return !(*this == alt); }

  /// checks if the indicated string is different from the current string
  virtual bool operator!=(const char* alt) const { return !(*this == alt); }

  /// provides the string value as const char*
  virtual const char* c_str() { return chars; }

  /// provides the current length (filled with characters) of the string -
  /// excluding the terminating 0
  virtual int length() { return len; }

  /// checks if the string is empty
  virtual bool isEmpty() { return len == 0; }

  virtual bool isNewLine() {
    if (len >= 1 && chars[0] == '\n') return true;
    if (len >= 2 && chars[0] == '\r' && chars[1] == '\n') return true;
    return false;
  }

  /// provides the maximum length of the string
  virtual int maxLength() { return maxlen; }

  /// Replaces the first instance of toReplace with  replaced
  virtual bool replace(const char* toReplace, const int replaced) {
    char number[50];
    snprintf(number, 50, "%d", replaced);
    return replace(toReplace, number);
  }

  virtual bool replace(const char* toReplace, const float replaced) {
    char number[50];
    snprintf(number, 50, "%f", replaced);
    return replace(toReplace, number);
  }

  /// Replaces the first instance of toReplace with  replaced
  virtual bool replace(const char* toReplace, const char* replaced) {
    bool result = false;
    if (toReplace == nullptr || replaced == nullptr) {
      return result;
    }
    if (!isConst()) {
      int pos = indexOf(toReplace);
      int old_len = length();
      int insert_len = 0;
      if (pos >= 0) {
        int len_replaced = strlen(replaced);
        int len_to_replace = strlen(toReplace);
        insert_len = len_replaced - len_to_replace;
        if (!reserve(old_len + insert_len)) return false;
        // save remainder and create gap
        memmove(this->chars + pos + len_replaced,
                this->chars + pos + len_to_replace,
                old_len - pos - len_to_replace + 1);
        // move new string into gap
        memmove(this->chars + pos, replaced, len_replaced);
        result = true;
        len += insert_len;
      }
    }
    return result;
  }

  /// Replaces all instances of toReplace with  replaced
  virtual bool replaceAll(const char* toReplace, const char* replaced) {
    if (isConst() || toReplace == nullptr || replaced == nullptr) return false;
    int len_to_replace = strlen(toReplace);
    int len_replaced = strlen(replaced);
    int count = 0;
    if (len_to_replace == 0) return false;
    for (int pos = indexOf(toReplace); pos >= 0;
         pos = indexOf(toReplace, pos + len_to_replace)) {
      count++;
    }
    if (count == 0) return false;

    int old_len = len;
    int new_len = len + count * (len_replaced - len_to_replace);
    const char* from = chars;
    if (new_len > old_len) {
      // move the text to the end, so that we can process it from the start
      if (!reserve(new_len)) return false;
      from = chars + new_len - old_len;
      memmove(chars + new_len - old_len, chars, old_len);
    }
    const char* end = from + old_len;
    char* to = chars;
    while (from < end) {
      if (count > 0 && end - from >= len_to_replace &&
          strncmp(from, toReplace, len_to_replace) == 0) {
        from += len_to_replace;
        memcpy(to, replaced, len_replaced);
        to += len_replaced;
        count--;
      } else {
        *to++ = *from++;
      }
    }
    len = new_len;
    chars[len] = 0;
    return true;
  }

  /// removes the indicated substring from the string
  virtual void remove(const char* toRemove) {
    if (!isConst() && chars != nullptr && toRemove != nullptr) {
      int removeLen = strlen(toRemove);
      int pos = indexOf(toRemove);
      if (pos >= 0) {
        memmove((void*)(chars + pos), (void*)(chars + pos + removeLen),
                len - (pos + removeLen) + 1);
        len -= removeLen;
      }
    }
  }

  /// removes the indicated substring from the string
  virtual void removeAll(const char* toRemove) {
    if (!isConst() && chars != nullptr && toRemove != nullptr) {
      int removeLen = strlen(toRemove);
      if (removeLen == 0) return;
      while (true) {
        int pos = indexOf(toRemove);
        if (pos == -1) {
          break;
        }
        memmove((void*)(chars + pos), (void*)(chars + pos + removeLen),
                len - (pos + removeLen) + 1);
        len -= removeLen;
      }
    }
  }

  /// limits the length of the string (by adding a delimiting 0): the string
  /// can not be extended
  virtual void setLength(int len, bool addZero = true) {
    if (!isConst() && addZero && chars != nullptr) {
      if (len > this->len) len = this->len;
      if (len < 0) len = 0;
      this->savedChar = chars[len];
      this->savedLen = this->len;
      this->len = len;
      chars[len] = 0;
    }
  }

  /// undo the last setLength call
  virtual void setLengthUndo() {
    if (savedLen >= 0) {
      chars[len] = savedChar;
      this->len = savedLen;
      savedLen = -1;
    }
  }

  /// copies a substring into the current string
  virtual void substring(StrView& from, int start, int end) {
    if (end > from.len) end = from.len;
    substring((const char*)from.chars, start, end);
  }

  /// copies a substring into the current string: if the range is not valid
  /// the result is empty
  virtual void substring(const char* from, int start, int end) {
    if (from != nullptr && start >= 0 && end > start) {
      // do not read beyond the end of the text
      const void* text_end = memchr(from, 0, end);
      if (text_end != nullptr) end = (const char*)text_end - from;
      copyChars(from + start, end > start ? end - start : 0);
    } else {
      setEmpty();
    }
  }

  /// remove leading and traling white space
  virtual void trim() {
    rtrim();
    ltrim();
  }

  /// provides the first position after the indicated start position which has a
  /// different character: this is the length if all characters are the same
  virtual int count(char c, int startPos) {
    for (int j = startPos; j < len; j++) {
      if (chars[j] != c) {
        return j;
      }
    }
    return len;
  }

  /// remove leading white space
  virtual void ltrim() {
    int n = 0;
    while (n < len && isspace((unsigned char)chars[n])) n++;
    *this << n;
  }

  /// remove trailing white space: not supported for constants
  virtual void rtrim() {
    if (!isConst()) {
      while (len > 0 && isspace((unsigned char)chars[len - 1])) {
        len--;
        chars[len] = 0;
      }
    }
  }

  /// clears the string by setting the terminating 0 at the beginning
  virtual void clear() {
    if (chars != nullptr && !isConst()) {
      chars[0] = 0;
    }
    len = 0;
  }

  /// checks if the string is on the heap
  virtual bool isOnHeap() { return false; }

  /// checks if the string is a constant that must not be changed
  virtual bool isConst() { return is_const; }

  /// inserts a substring into the string
  virtual void insert(int pos, const char* str) {
    if (!isConst() && str != nullptr) {
      int insert_len = strlen(str);
      if (!reserve(len + insert_len)) return;
      if (pos > len) pos = len;
      if (pos < 0) pos = 0;
      memmove(chars + pos + insert_len, chars + pos, len - pos);
      memcpy(chars + pos, str, insert_len);
      len += insert_len;
      chars[len] = 0;
    }
  }

  /// Compares the string ignoring the case
  virtual bool equalsIgnoreCase(const char* alt) {
    if (alt == nullptr || (size_t)len != strlen(alt)) {
      return false;
    }
    for (int j = 0; j < len; j++) {
      if (tolower((unsigned char)chars[j]) != tolower((unsigned char)alt[j]))
        return false;
    }
    return true;
  }

  /// Converts the string to an int
  int toInt() {
    int result = 0;
    if (!isEmpty()) {
      result = atoi(chars);
    }
    return result;
  }

  /// Converts the string to an long
  long toLong() {
    long result = 0;
    if (!isEmpty()) {
      result = atol(chars);
    }
    return result;
  }

  /// Converts the string to a double
  double toDouble() {
    double result = 0;
    char* eptr;
    if (!isEmpty()) {
      result = strtod(chars, &eptr);
    }
    return result;
  }

  /// Converts the string to a double
  float toFloat() {
    float result = 0;
    char* eptr;
    if (!isEmpty()) {
      result = strtod(chars, &eptr);
    }
    return result;
  }

  /// Converts the string to lowercase letters: constants are not changed
  void toLowerCase() {
    if (chars != nullptr && !isConst()) {
      for (int j = 0; j < len; j++) {
        chars[j] = tolower((unsigned char)chars[j]);
      }
    }
  }

  /// Converts the string to uppercase letters: constants are not changed
  void toUpperCase() {
    if (chars != nullptr && !isConst()) {
      for (int j = 0; j < len; j++) {
        chars[j] = toupper((unsigned char)chars[j]);
      }
    }
  }

  /// Replaces the %XX sequences of an url with the corresponding characters. In
  /// forms (but not in paths) a + stands for a space. Constants are not changed
  void urlDecode(bool plusAsSpace = false) {
    if (chars != nullptr && !isConst()) {
      len = urlDecode(chars, chars, plusAsSpace);
    }
  }

  /// Decodes the source string: the result (which is never longer) can be
  /// written to the same memory. Returns the length of the result.
  static int urlDecode(char* dst, const char* src, bool plusAsSpace) {
    char* start = dst;
    while (*src) {
      int high = *src == '%' ? hexValue(src[1]) : -1;
      int low = high >= 0 ? hexValue(src[2]) : -1;
      if (low >= 0) {
        *dst++ = (char)(high * 16 + low);
        src += 3;
      } else {
        *dst++ = plusAsSpace && *src == '+' ? ' ' : *src;
        src++;
      }
    }
    *dst = 0;
    return dst - start;
  }

  /// provides a binary string represntation: limited to the first 19 bytes
  static const char* toBinary(void const* const ptr, size_t const size) {
    static char result[160];
    unsigned char* b = (unsigned char*)ptr;
    unsigned char byte;
    int i, j, idx = 0;

    const int max_bytes = (sizeof(result) - 1) / 8;
    i = size > (size_t)max_bytes ? max_bytes : (int)size;
    for (i = i - 1; i >= 0; i--) {
      for (j = 7; j >= 0; j--) {
        byte = (b[i] >> j) & 1;
        result[idx++] = byte ? '1' : '0';
      }
    }
    result[idx] = 0;
    return result;
  }

  bool containsNumber() {
    for (int j = 0; j < len; j++) {
      if (isdigit((unsigned char)chars[j])) {
        return true;
      }
    }
    return false;
  }

  /// Returns true if the string is an integer
  bool isInteger() {
    bool result = containsNumber();
    for (int j = 0; j < len; j++) {
      char c = chars[j];
      if (!isdigit((unsigned char)c)) {
        switch (c) {
          case '-':
            // only a leading sign is valid
            if (j > 0) {
              result = false;
            }
            break;
          default:
            result = false;
            break;
        }
      }
    }
    return result;
  }

  /// Determines the number of decimals in the number string
  int numberOfDecimals() {
    int result = 0;
    int pos = indexOf(".");
    if (pos >= 0) {
      for (int j = pos + 1; j < len; j++) {
        if (isdigit((unsigned char)chars[j])) {
          result++;
        } else {
          break;
        }
      }
    }
    return result;
  }

  // Returns true if the string is a number
  bool isNumber() {
    bool result = containsNumber();
    int dot_count = 0;
    for (int j = 0; j < len; j++) {
      char c = chars[j];
      if (!isdigit((unsigned char)c)) {
        switch (c) {
          case '-':
            // only a leading sign is valid
            if (j > 0) {
              result = false;
            }
            break;
          case '.':
            dot_count++;
            if (dot_count > 1) {
              result = false;
            }
            break;
          default:
            result = false;
            break;
        }
      }
    }
    return result;
  }

 protected:
  char* chars = nullptr;
  // w/o any buffer we can only refer to a constant
  bool is_const = true;
  int len = 0;
  int maxlen = 0;
  int savedLen = -1;
  char savedChar;

  /// only supported in subclasses
  virtual bool grow(int newMaxLen) { return false; }

  /// Maximum number of characters w/o the terminating 0
  int maxChars() {
    if (chars == nullptr) return 0;
    return isOnHeap() ? maxlen : maxlen - 1;
  }

  /// Makes sure that the indicated number of characters can be stored
  bool reserve(int newLen) {
    grow(newLen);
    return newLen <= maxChars();
  }

  /// Sets the length to 0 w/o releasing any memory
  void setEmpty() {
    len = 0;
    if (chars != nullptr && !isConst()) chars[0] = 0;
  }

  /// Replaces the content: it is cut off if the memory can not be extended
  void copyChars(const char* from, int newLen) {
    if (isConst()) return;
    // the source might be part of the actual string: then it fits
    if (!reserve(newLen)) newLen = maxChars();
    if (chars == nullptr) return;
    memmove(chars, from, newLen);
    len = newLen;
    chars[len] = 0;
  }

  /// Adds the characters: they are cut off if the memory can not be extended
  void addChars(const char* from, int addLen) {
    // the source might be part of this string, which can be moved by reserve
    bool is_own = chars != nullptr && from >= chars && from <= chars + len;
    size_t offset = is_own ? from - chars : 0;
    if (!reserve(len + addLen)) addLen = maxChars() - len;
    if (chars == nullptr || addLen < 0) return;
    if (is_own) from = chars + offset;
    memmove(chars + len, from, addLen);
    len += addLen;
    chars[len] = 0;
  }

  /// We do not use printf, because %f is not supported by all processors
  static void floatToString(char* outstr, size_t size, double val,
                            int precision, int width) {
    if (precision < 0) precision = 0;
    if (precision > 9) precision = 9;
    if (val != val) {
      snprintf(outstr, size, "%*s", width, "nan");
      return;
    }
    bool negative = val < 0.0;
    if (negative) val = -val;
    unsigned long mult = 1;
    for (int i = 0; i < precision; i++) mult *= 10;
    val += 0.5 / mult;
    // the integer part needs to fit into an unsigned long
    if (val >= (double)ULONG_MAX) {
      bool is_inf = val == val * 0.5;
      const char* text = is_inf ? (negative ? "-inf" : "inf")
                                : (negative ? "-ovf" : "ovf");
      snprintf(outstr, size, "%*s", width, text);
      return;
    }
    unsigned long number = (unsigned long)val;
    unsigned long frac = (unsigned long)((val - number) * mult);
    char temp[40];
    if (precision > 0) {
      snprintf(temp, sizeof(temp), "%s%lu.%0*lu", negative ? "-" : "", number,
               precision, frac);
    } else {
      snprintf(temp, sizeof(temp), "%s%lu", negative ? "-" : "", number);
    }
    /// generate space padding
    snprintf(outstr, size, "%*s", width, temp);
  }

  /// Value of a hex digit or -1 if the character is not valid
  static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }

  static int strncmp_i(const char* s1, const char* s2, int n) {
    if (n == 0) return (0);
    do {
      if (tolower((unsigned char)*s1) != tolower((unsigned char)*s2++))
        return (*(unsigned char*)s1 - *(unsigned char*)--s2);
      if (*s1++ == 0) break;
    } while (--n != 0);
    return (0);
  }
};

}  // namespace tinyhttp
