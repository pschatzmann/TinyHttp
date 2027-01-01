#pragma once

#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Server/HttpLock.h"
#include "TinyHttp/Server/HttpLogger.h"
#include "TinyHttp/Server/HttpNetwork.h"
#include "TinyHttp/Server/HttpStreamUtils.h"
#include "TinyHttp/WebSocket/HttpSHA1.h"

namespace tinyhttp {

class HttpWebSocket;

/**
 * @brief Received message: the data is only valid in the callback
 */
struct HttpWebSocketMessage {
    /// A 0 was added after the data, so that you can use it as string
    const uint8_t* data = nullptr;
    size_t length = 0;
    /// true for text (UTF-8) and false for binary data
    bool is_text = true;

    const char* c_str() const {
        return (const char*)data;
    }
};

/**
 * @brief Callbacks and settings of a WebSocket: all connections of a server are using the same
 */
struct HttpWebSocketConfig {
    void (*on_open)(HttpWebSocket &ws) = nullptr;
    void (*on_message)(HttpWebSocket &ws, HttpWebSocketMessage &msg) = nullptr;
    void (*on_close)(HttpWebSocket &ws, int code, const char* reason) = nullptr;
    size_t max_message_length = 4096;
    unsigned long ping_interval = 30000;
    void* reference = nullptr;
};

/**
 * @brief A single WebSocket connection (RFC 6455), which is used by the HttpWebSocketClient and by the
 * ExtensionWebSocket.
 *
 * Messages can be sent by any task, but the callbacks are always executed by the one which is calling loop().
 * Pings are answered automatically and we send a ping if nothing was received for some time, so that we recognize
 * connections which are not working any more. Extensions (e.g. compression) are not supported.
 */
class HttpWebSocket {
    public:
        // Status codes for close()
        static const int CloseNormal = 1000;
        static const int CloseGoingAway = 1001;
        static const int CloseProtocolError = 1002;
        static const int CloseNoStatus = 1005;    // never sent: the close message had no status
        static const int CloseAbnormal = 1006;    // never sent: the connection was lost
        static const int CloseInvalidData = 1007;
        static const int CloseTooBig = 1009;

        HttpWebSocket(HttpWebSocketConfig &config) : config(config) {
            user_reference = config.reference;
        }

        HttpWebSocket(const HttpWebSocket&) = delete;
        HttpWebSocket& operator=(const HttpWebSocket&) = delete;

        /// Starts the processing after a successful handshake: the client must be valid as long as we use it
        void begin(Client &client, bool isClient) {
            {
                HttpLockGuard guard(lock);
                client_ptr = &client;
                is_client = isClient;
#if defined(HOST) || defined(IS_DESKTOP)
                // on the desktop available() waits for the data
                client.setTimeout(1);
#endif
                session++;
                header_len = 0;
                is_payload = false;
                message_type = 0;
                message_len = 0;
                close_code = CloseAbnormal;
                close_reason = "";
                is_ping_open = false;
                is_close_reported = false;
                last_receive = millis();
                state = Open;
            }
            if (config.on_open!=nullptr) config.on_open(*this);
        }

        /// Same as above for a connection of the server
        void begin(const HttpConnection &newConnection) {
            connection = newConnection;
            begin(connection.client(), false);
        }

        /// Returns true if we can send messages
        bool isOpen() {
            return state==Open;
        }

        /// Sends a text message, which must be valid UTF-8: returns false if this was not possible
        bool sendText(const char* text) {
            return sendText(text, text==nullptr ? 0 : strlen(text));
        }

        bool sendText(const char* text, size_t len) {
            return send(OpText, (const uint8_t*)text, len);
        }

        /// Sends a binary message: returns false if this was not possible
        bool sendBinary(const void* data, size_t len) {
            return send(OpBinary, (const uint8_t*)data, len);
        }

        /// Sends a ping: this is usually not necessary because it is done automatically
        bool ping() {
            return send(OpPing, nullptr, 0);
        }

        /// Informs the other side that we want to end the connection. It is closed by loop() after the confirmation
        void close(int code=CloseNormal, const char* reason="") {
            HttpLockGuard guard(lock);
            if (state!=Open) return;
            close_code = code;
            close_reason = reason;
            sendClose(code, reason);
            if (state==Open) {
                state = Closing;
                close_start = millis();
            }
        }

        /// Ends the connection immediately
        void stop() {
            HttpLockGuard guard(lock);
            if (state==Closed) return;
            state = Closed;
            client_ptr->stop();
        }

        /// Processes the received data and calls the callbacks: returns false if the connection has ended
        bool loop() {
            if (state!=Closed) {
                int active_session = session;
                receive();
                // a callback has started a new connection
                if (active_session!=session) return true;
                checkTimeouts();
            }
            if (state!=Closed) return true;
            if (!is_close_reported) {
                is_close_reported = true;
                releaseMessage(0);
                HttpLogger.log(Info, "HttpWebSocket closed: %d", close_code);
                if (config.on_close!=nullptr) config.on_close(*this, close_code, close_reason.c_str());
            }
            return state!=Closed;
        }

        /// Any object which you need in the callbacks
        void setReference(void* ref) {
            user_reference = ref;
        }

        void* reference() {
            return user_reference;
        }

        /// Provides the client, e.g. to determine the address of the other side. Do not read from it!
        Client &client() {
            return *client_ptr;
        }

        // ---- helper functions for the handshake

        /// Determines the Sec-WebSocket-Accept for the indicated Sec-WebSocket-Key
        static Str acceptKey(const char* key) {
            static const char* const guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
            HttpSHA1 sha;
            sha.update((const uint8_t*)key, strlen(key));
            sha.update((const uint8_t*)guid, strlen(guid));
            uint8_t hash[HttpSHA1::HashLength];
            sha.finish(hash);
            return base64(hash, sizeof(hash));
        }

        /// Creates a new Sec-WebSocket-Key
        static Str createKey() {
            uint8_t data[16];
            for (int j=0;j<16;j+=4) {
                uint32_t value = random32();
                memcpy(data+j, &value, 4);
            }
            return base64(data, sizeof(data));
        }

    protected:
        enum State {Closed, Open, Closing};
        enum OpCode {OpContinuation = 0, OpText = 1, OpBinary = 2, OpClose = 8, OpPing = 9, OpPong = 10};
        static const size_t MaxControlLength = 125;
        // maximum number of bytes which are processed by one loop(), to give the other clients a chance
        static const int MaxReceive = 16384;
        // small buffers are kept for the next message
        static const size_t KeepLength = 512;
        static const unsigned long CloseTimeout = 1000;
        static const unsigned long CloseDrainTimeout = 100;

        HttpWebSocketConfig &config;
        HttpConnection connection; // only used by the server
        Client *client_ptr = nullptr;
        HttpLock lock;
        volatile State state = Closed;
        bool is_client = false;
        int session = 0;
        void* user_reference = nullptr;
        // actual frame
        uint8_t header[14];
        int header_len = 0;
        bool is_payload = false;
        size_t payload_len = 0;
        size_t payload_pos = 0;
        uint8_t control[MaxControlLength+1];
        // actual message: it might consist of multiple frames
        int message_type = 0;
        size_t message_len = 0;
        Vector<uint8_t> message{0};
        // closing
        int close_code = CloseAbnormal;
        Str close_reason;
        unsigned long close_start = 0;
        bool is_close_reported = true;
        // supervision
        unsigned long last_receive = 0;
        unsigned long ping_start = 0;
        bool is_ping_open = false;

        // ---- helper functions

        /// Encodes the data as base64
        static Str base64(const uint8_t* data, int len) {
            static const char* const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            Str result((len+2)/3*4+1);
            for (int j=0;j<len;j+=3) {
                int open = len-j;
                uint32_t value = (uint32_t)data[j]<<16;
                if (open>1) value |= (uint32_t)data[j+1]<<8;
                if (open>2) value |= data[j+2];
                char out[5] = {chars[value>>18 & 63], chars[value>>12 & 63],
                    open>1 ? chars[value>>6 & 63] : '=', open>2 ? chars[value & 63] : '=', 0};
                result += (const char*)out;
            }
            return result;
        }

        /// Random number: we use the hardware if this is supported
        static uint32_t random32() {
#if defined(ESP32)
            return esp_random();
#elif defined(ESP8266)
            return ESP.random();
#else
            // the sequence of random() is always the same if it was not initialized
            uint32_t value = ((uint32_t)random(0x10000L) << 16) | (uint32_t)random(0x10000L);
            return value ^ ((uint32_t)micros() * 2654435761UL);
#endif
        }

        /// Checks if the data is valid UTF-8
        static bool isUTF8(const uint8_t* data, size_t len) {
            size_t pos = 0;
            while (pos<len) {
                uint8_t c = data[pos++];
                if (c<0x80) continue;
                int count;
                uint8_t min = 0x80, max = 0xBF; // valid range of the 2nd byte
                if (c>=0xC2 && c<=0xDF) {
                    count = 1;
                } else if (c>=0xE0 && c<=0xEF) {
                    count = 2;
                    if (c==0xE0) min = 0xA0; // not the shortest form
                    if (c==0xED) max = 0x9F; // surrogates
                } else if (c>=0xF0 && c<=0xF4) {
                    count = 3;
                    if (c==0xF0) min = 0x90; // not the shortest form
                    if (c==0xF4) max = 0x8F; // > U+10FFFF
                } else {
                    return false;
                }
                for (int j=0;j<count;j++) {
                    if (pos>=len || data[pos]<min || data[pos]>max) return false;
                    pos++;
                    min = 0x80;
                    max = 0xBF;
                }
            }
            return true;
        }

        bool isControl() {
            return header[0] & 0x08;
        }

        // ---- sending

        bool send(int op, const uint8_t* data, size_t len) {
            HttpLockGuard guard(lock);
            if (state!=Open) return false;
            return writeFrame(op, data, data==nullptr ? 0 : len);
        }

        bool writeFrame(int op, const uint8_t* data, size_t len) {
            uint8_t buffer[256];
            size_t pos = 0;
            uint8_t mask_bit = is_client ? 0x80 : 0;
            buffer[pos++] = 0x80 | op;
            if (len<126) {
                buffer[pos++] = mask_bit | len;
            } else {
                int count = len<=0xFFFF ? 2 : 8;
                buffer[pos++] = mask_bit | (count==2 ? 126 : 127);
                for (int j=count-1;j>=0;j--) buffer[pos++] = (uint8_t)((uint64_t)len >> (j*8));
            }
            uint8_t mask[4] = {0};
            if (is_client) {
                uint32_t value = random32();
                memcpy(mask, &value, 4);
                memcpy(buffer+pos, mask, 4);
                pos += 4;
            }
            // the header and the first data are sent together
            size_t done = 0;
            do {
                while (done<len && pos<sizeof(buffer)) {
                    buffer[pos++] = data[done] ^ mask[done & 3];
                    done++;
                }
                if (!write(buffer, pos)) return false;
                pos = 0;
                if (!is_client && done<len) {
                    // no mask: so there is no need for a copy
                    return write(data+done, len-done);
                }
            } while (done<len);
            return true;
        }

        // a frame which was only sent partially can not be continued
        bool write(const uint8_t* data, size_t len) {
            if (writeAll(*client_ptr, data, len)==len) return true;
            HttpLogger.log(Warning, "HttpWebSocket: could not send the data");
            stop();
            return false;
        }

        void sendClose(int code, const char* reason) {
            uint8_t data[MaxControlLength];
            size_t len = 0;
            // these codes must not be sent
            if (code!=CloseNoStatus && code!=CloseAbnormal) {
                data[0] = code >> 8;
                data[1] = code & 0xFF;
                size_t reason_len = reason==nullptr ? 0 : strlen(reason);
                if (reason_len>MaxControlLength-2) {
                    reason_len = MaxControlLength-2;
                    // do not cut a character into pieces
                    while (reason_len>0 && ((uint8_t)reason[reason_len] & 0xC0)==0x80) reason_len--;
                }
                if (reason_len>0) memcpy(data+2, reason, reason_len);
                len = reason_len + 2;
            }
            writeFrame(OpClose, data, len);
        }

        // ---- receiving

        void receive() {
            uint8_t data[256];
            int active_session = session;
            int open = MaxReceive;
            while (open>0 && state!=Closed && session==active_session) {
                int len = 0;
                bool is_lost = false;
                {
                    // a TLS client must not be used by two tasks at the same time
                    HttpLockGuard guard(lock);
                    if (state==Closed) return;
                    int available = client_ptr->available();
                    if (available>0) {
                        len = client_ptr->read(data, available<(int)sizeof(data) ? available : sizeof(data));
                    } else {
                        // data might have arrived in the meantime
                        is_lost = !client_ptr->connected() && client_ptr->available()<=0;
                    }
                }
                if (is_lost) stop();
                if (len<=0) return;
                last_receive = millis();
                is_ping_open = false;
                open -= len;
                parse(data, len);
            }
        }

        void parse(const uint8_t* data, size_t len) {
            int active_session = session;
            // the callbacks might close the connection or open a new one
            while (len>0 && state!=Closed && session==active_session) {
                if (!is_payload) {
                    header[header_len++] = *data++;
                    len--;
                    if (header_len==2 && !checkHeader()) return;
                    if (header_len<2 || header_len<headerLength()) continue;
                    if (!startPayload()) return;
                } else {
                    size_t count = payload_len-payload_pos;
                    if (count>len) count = len;
                    const uint8_t* mask = header+header_len-4;
                    uint8_t* target = isControl() ? control+payload_pos : message.data()+message_len;
                    for (size_t j=0;j<count;j++) {
                        target[j] = is_client ? data[j] : data[j] ^ mask[(payload_pos+j) & 3];
                    }
                    if (!isControl()) message_len += count;
                    payload_pos += count;
                    data += count;
                    len -= count;
                }
                if (payload_pos==payload_len) {
                    is_payload = false;
                    header_len = 0;
                    endFrame();
                }
            }
        }

        int headerLength() {
            int len = header[1] & 0x7F;
            return 2 + (len==126 ? 2 : len==127 ? 8 : 0) + (is_client ? 0 : 4);
        }

        // checks the first two bytes
        bool checkHeader() {
            int op = header[0] & 0x0F;
            bool is_final = header[0] & 0x80;
            bool is_masked = header[1] & 0x80;
            bool is_valid = (header[0] & 0x70)==0    // no extensions
                && is_masked!=is_client;             // only the client uses a mask
            if (op==OpClose || op==OpPing || op==OpPong) {
                is_valid = is_valid && is_final && (header[1] & 0x7F)<=(int)MaxControlLength;
            } else if (op==OpContinuation) {
                is_valid = is_valid && message_type!=0;
            } else {
                is_valid = is_valid && (op==OpText || op==OpBinary) && message_type==0;
            }
            if (!is_valid) fail(CloseProtocolError, "protocol error");
            return is_valid;
        }

        bool startPayload() {
            uint64_t len = header[1] & 0x7F;
            if (len>=126) {
                int count = len==126 ? 2 : 8;
                len = 0;
                for (int j=0;j<count;j++) len = len<<8 | header[2+j];
            }
            if (!isControl()) {
                if (len > config.max_message_length-message_len) {
                    fail(CloseTooBig, "message too big");
                    return false;
                }
                int op = header[0] & 0x0F;
                if (op!=OpContinuation) message_type = op;
                // with the terminating 0
                size_t size = message_len+(size_t)len+1;
                if ((size_t)message.size()<size) message.resize(size);
            }
            payload_len = len;
            payload_pos = 0;
            is_payload = true;
            return true;
        }

        void endFrame() {
            switch (header[0] & 0x0F) {
                case OpPing:
                    send(OpPong, control, payload_len);
                    break;
                case OpPong:
                    break;
                case OpClose:
                    processClose();
                    break;
                default:
                    if (header[0] & 0x80) processMessage();
                    break;
            }
        }

        void processMessage() {
            HttpWebSocketMessage msg;
            msg.is_text = message_type==OpText;
            msg.data = message.data();
            msg.length = message_len;
            message[message_len] = 0;
            message_type = 0;
            message_len = 0;
            // ignore messages which arrive after our close
            if (state!=Open) return;
            if (msg.is_text && !isUTF8(msg.data, msg.length)) {
                fail(CloseInvalidData, "invalid UTF-8");
                return;
            }
            if (config.on_message!=nullptr) config.on_message(*this, msg);
            releaseMessage(KeepLength);
        }

        void releaseMessage(size_t maxLength) {
            if ((size_t)message.size()>maxLength) {
                message.clear();
                message.shrink_to_fit();
            }
        }

        void processClose() {
            int code = CloseNoStatus;
            bool is_valid = payload_len!=1;
            control[payload_len] = 0;
            if (payload_len>=2) {
                code = (int)((unsigned)control[0]<<8 | control[1]);
                is_valid = isValidCode((unsigned)control[0]<<8 | control[1]);
                if (is_valid && !isUTF8(control+2, payload_len-2)) {
                    fail(CloseInvalidData, "invalid UTF-8");
                    return;
                }
            }
            if (!is_valid) {
                fail(CloseProtocolError, "invalid close");
                return;
            }
            HttpLockGuard guard(lock);
            if (state==Open) {
                close_code = code;
                close_reason = payload_len>2 ? (const char*)control+2 : "";
                // confirm
                sendClose(code, "");
            }
            stop();
        }

        static bool isValidCode(unsigned code) {
            return (code>=1000 && code<=1014 && code!=1004 && code!=1005 && code!=1006) || (code>=3000 && code<5000);
        }

        // The other side does not follow the protocol: it is not possible to process any further data, but if we
        // stopped immediately it might not receive the reason
        void fail(int code, const char* reason) {
            HttpLogger.log(Warning, "HttpWebSocket: %s", reason);
            close(code, reason);
            HttpLockGuard guard(lock);
            if (state==Closed) return;
            uint8_t data[64];
            unsigned long start = millis();
            while (millis()-start<CloseDrainTimeout && client_ptr->connected()) {
                int available = client_ptr->available();
                if (available>0) {
                    client_ptr->read(data, available<(int)sizeof(data) ? available : sizeof(data));
                } else {
                    delay(1);
                }
            }
            stop();
        }

        void checkTimeouts() {
            unsigned long now = millis();
            if (state==Closing) {
                // no confirmation
                if (now-close_start>=CloseTimeout) stop();
            } else if (state==Open && config.ping_interval>0) {
                if (is_ping_open) {
                    if (now-ping_start>=config.ping_interval) {
                        HttpLogger.log(Warning, "HttpWebSocket: no reply to ping");
                        stop();
                    }
                } else if (now-last_receive>=config.ping_interval) {
                    is_ping_open = true;
                    ping_start = now;
                    ping();
                }
            }
        }
};

}
