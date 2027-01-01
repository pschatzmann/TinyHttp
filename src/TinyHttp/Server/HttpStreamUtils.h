#pragma once

#include <stddef.h>
#include <stdint.h>

namespace tinyhttp {

/// Time in ms after which we give up when there is no progress
const unsigned long HttpIOTimeout = 5000;

/**
 * @brief Writes all the data: a network client might accept only a part of it.
 * Returns the number of bytes which were written: this is less than len if the
 * connection was closed or if there was no progress.
 */
template <class T>
size_t writeAll(T &client, const uint8_t *data, size_t len, unsigned long timeout = HttpIOTimeout) {
    size_t written = 0;
    unsigned long start = millis();
    while (written < len) {
        size_t open = len - written;
        size_t result = client.write(data + written, open);
        // some implementations return -1 as size_t if the buffer is full
        if (result > 0 && result <= open) {
            written += result;
            start = millis();
        } else {
            if (!client.connected() || millis() - start >= timeout) break;
            delay(1);
        }
    }
    return written;
}

/// Waits until some data is available: returns false after the timeout
template <class T>
bool waitForData(T &in, unsigned long timeout) {
    unsigned long start = millis();
    while (in.available() <= 0) {
        if (millis() - start >= timeout) return false;
        delay(1);
    }
    return true;
}

}
