#pragma once
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Server/HttpLogger.h"
#include "TinyHttp/Server/HttpStreamUtils.h"
#include "Stream.h"
#include <string.h>

namespace tinyhttp {

/**
 * @brief API for http parameters: key=value&key1=value1
 *
 */
class HttpParameters {
  /**
   * @brief Key and value of a parameter
   */
  struct HttpParameterEntry {
    HttpParameterEntry() = default;
    Str key;
    Str value;
    void clear() {
      key.clear();
      value.clear();
    }
  };

public:
  /// Default Constructor
  HttpParameters(const int maxLen = 256) { max_len = maxLen < 2 ? 2 : maxLen; }

  /// Parses the parameters in the client stream. The end of the data is only detected after a
  /// timeout if you do not provide the length: see HttpServer::contentLength()
  void parse(Stream &in, long len = -1) {
    Vector<char> buffer{0};
    buffer.resize(max_len);
    char *key, *value;
    while (readParameter(in, buffer.data(), len, key, value)) {
      if (key == nullptr) continue;
      HttpParameterEntry *entry = getParameter(key);
      if (entry == nullptr) {
        parameters.push_back(HttpParameterEntry());
        entry = &parameters.back();
        entry->key = key;
      }
      entry->value = value;
    }
  }

  /// Parses the parameters in the client stream and provides the result via a
  /// callback method
  void parse(Stream &in, void (*callback)(const char *key, const char *value), long len = -1) {
    Vector<char> buffer{0};
    buffer.resize(max_len);
    char *key, *value;
    while (readParameter(in, buffer.data(), len, key, value)) {
      if (key != nullptr) callback(key, value);
    }
  }

  /// Checks if the parameter exists
  bool hasKey(const char *key) { return getParameter(key) != nullptr; }

  /// Returns a HttpParameterEntry for a parameter id: null if it does not exist
  HttpParameterEntry *getParameter(const char *key) {
    for (auto it = parameters.begin(); it != parameters.end(); ++it) {
      if ((*it).key.equals(key)) return &(*it);
    }
    return nullptr;
  }

  /// Returns the value for a parameter id as string
  const char *getValue(const char *key) {
    HttpParameterEntry *entry = getParameter(key);
    return entry == nullptr ? nullptr : entry->value.c_str();
  }

  /// Returns the value for a parameter id as float
  float getFloat(const char *key) {
    HttpParameterEntry *entry = getParameter(key);
    return entry == nullptr ? 0 : entry->value.toFloat();
  }

  /// Returns the value for a parameter id as int
  int getInt(const char *key) {
    HttpParameterEntry *entry = getParameter(key);
    return entry == nullptr ? 0 : entry->value.toInt();
  }

  /// Clears all values
  void clear() { parameters.clear(); }

protected:
  List<HttpParameterEntry> parameters;
  int max_len;

  /// Reads the next parameter: returns false at the end of the data. The key is null if the
  /// parameter is not valid. Parameters which are longer than the buffer are cut off.
  bool readParameter(Stream &in, char *buffer, long &open, char *&key, char *&value) {
    int pos = 0;
    bool has_data = false;
    key = nullptr;
    value = nullptr;
    while (open != 0) {
      if (in.available() <= 0) {
        if (open < 0 || !waitForData(in, HttpIOTimeout)) {
          open = 0;
          break;
        }
      }
      int c = in.read();
      if (c < 0) continue;
      has_data = true;
      if (open > 0) open--;
      if (c == '&') break;
      if (pos < max_len - 1) buffer[pos++] = c;
    }
    if (!has_data) return false;
    buffer[pos] = 0;
    HttpLogger.log(Info, "parameter: %s", buffer);

    // split before decoding, because the key and value can contain encoded characters
    char *delimiter = strchr(buffer, '=');
    if (delimiter != nullptr && delimiter != buffer) {
      *delimiter = 0;
      key = buffer;
      value = delimiter + 1;
      StrView::urlDecode(key, key, true);
      StrView::urlDecode(value, value, true);
      HttpLogger.log(Debug, "key: %s", key);
      HttpLogger.log(Debug, "value: %s", value);
    }
    return true;
  }
};

} // namespace tinyhttp
