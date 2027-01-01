#pragma once

#include <string.h>
#include "Client.h"
#include "TinyHttp/Server/HttpStreamUtils.h"

namespace tinyhttp {

/**
 * @brief Collects small writes in the indicated buffer, because each write to a client might
 * lead to a separate network packet. Reading is directly forwarded to the client.
 * You need to call flush() at the end.
 */
class HttpBufferedStream : public Stream {
    public:
        HttpBufferedStream(Client &client, char *buffer, size_t size)
            : client(client), buffer(buffer), size(size) {}

        size_t write(uint8_t c) override {
            return write(&c, 1);
        }

        size_t write(const uint8_t *data, size_t len) override {
            if (is_error) return 0;
            if (pos + len > size) flush();
            if (len >= size) {
                // no need to copy big data
                size_t result = is_error ? 0 : writeAll(client, data, len);
                if (result != len) is_error = true;
                return result;
            }
            memcpy(buffer + pos, data, len);
            pos += len;
            return len;
        }

        using Print::write;

        void flush() override {
            if (pos > 0 && !is_error) {
                is_error = writeAll(client, (const uint8_t*)buffer, pos) != pos;
            }
            pos = 0;
        }

        int available() override { return client.available(); }
        int read() override { return client.read(); }
        int peek() override { return client.peek(); }

    protected:
        Client &client;
        char *buffer;
        size_t size;
        size_t pos = 0;
        bool is_error = false;
};

}
