#pragma once

#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Client/HttpRequest.h"
#include "TinyHttp/WebSocket/HttpWebSocket.h"

namespace tinyhttp {

/**
 * @brief WebSocket client: define the callbacks, call begin() with the url (ws:// or wss://) and loop() in your loop.
 *
 * On the platforms with WiFi you can use the default client: otherwise you need to provide one, e.g. an EthernetClient.
 * Please note that the default client does not check the certificate of a wss server. If you need this, provide
 * your own client: e.g. a WiFiClientSecure for which you have called setCACert().
 */
class HttpWebSocketClient {
    public:
        HttpWebSocketClient() = default;

        HttpWebSocketClient(Client &client) : request(client) {}

        HttpWebSocketClient(const HttpWebSocketClient&) = delete;
        HttpWebSocketClient& operator=(const HttpWebSocketClient&) = delete;

        ~HttpWebSocketClient() {
            socket.close(HttpWebSocket::CloseGoingAway);
            socket.stop();
        }

        /// Called after a connection was opened
        void onOpen(void (*callback)(HttpWebSocket &ws)) {
            config.on_open = callback;
        }

        /// Called for each received message: to reply use ws.sendText() or ws.sendBinary()
        void onMessage(void (*callback)(HttpWebSocket &ws, HttpWebSocketMessage &msg)) {
            config.on_message = callback;
        }

        /// Called when the connection has ended: not if it could not be opened
        void onClose(void (*callback)(HttpWebSocket &ws, int code, const char* reason)) {
            config.on_close = callback;
        }

        /// Opens the connection to the indicated url: e.g. ws://192.168.1.10/ws. Returns false if this was not
        /// possible, but loop() will try it again if you have called setReconnect().
        bool begin(const char* wsUrl) {
            end();
            StrView url_str(wsUrl==nullptr ? "" : wsUrl);
            Str http_url;
            // the handshake is a regular http request
            if (url_str.startsWith("ws://")) {
                http_url = "http://";
                http_url += url_str.c_str()+5;
            } else if (url_str.startsWith("wss://")) {
                http_url = "https://";
                http_url += url_str.c_str()+6;
            } else {
                HttpLogger.log(Error, "HttpWebSocketClient: the url must start with ws:// or wss://");
                return false;
            }
            url.setUrl(http_url.c_str());
            is_active = true;
            return connect();
        }

        /// Closes the connection
        void end() {
            is_active = false;
            if (socket.isOpen()) socket.close();
            // wait for the confirmation: loop() ends the connection after the timeout
            while (socket.loop()) delay(1);
        }

        /// Call this method in your loop: it processes the received messages and calls the callbacks
        bool loop() {
            bool result = socket.loop();
            if (!result && is_active && reconnect_interval>0 && millis()-last_connect>=reconnect_interval) {
                result = connect();
            }
            return result;
        }

        /// Returns true if we can send messages
        bool isOpen() {
            return socket.isOpen();
        }

        operator bool() {
            return isOpen();
        }

        /// Sends a text message: returns false if this was not possible
        bool sendText(const char* text) {
            return socket.sendText(text);
        }

        bool sendText(const char* text, size_t len) {
            return socket.sendText(text, len);
        }

        /// Sends a binary message: returns false if this was not possible
        bool sendBinary(const void* data, size_t len) {
            return socket.sendBinary(data, len);
        }

        /// Defines the time in ms after which loop() opens a lost connection again: by default (0) this is not done.
        /// Please note that loop() is blocked while we are connecting
        void setReconnect(unsigned long ms) {
            reconnect_interval = ms;
        }

        /// Defines the maximum length of a received message: the default is 4096 bytes. The memory is only
        /// allocated if it is needed
        void setMaxMessageLength(size_t len) {
            config.max_message_length = len;
        }

        /// Defines after which time (in ms) without any data we check if the server is still there: 0 deactivates
        /// the check. The default is 30 seconds.
        void setPingInterval(unsigned long ms) {
            config.ping_interval = ms;
        }

        /// Defines the maximum time in ms to wait for the reply to the handshake
        void setTimeout(unsigned long ms) {
            timeout = ms;
        }

        /// Requests a subprotocol: multiple values are separated by a comma
        void setProtocol(const char* names) {
            protocol = names;
        }

        /// Adds a header line to the handshake: e.g. Authorization
        void setHeader(const char* key, const char* value) {
            for (auto it = headers.begin(); it != headers.end(); ++it) {
                if ((*it).key.equalsIgnoreCase(key)) {
                    (*it).value = value;
                    return;
                }
            }
            HttpHeaderLine line;
            line.key = key;
            line.value = value;
            headers.push_back(line);
        }

        /// Initial value of HttpWebSocket::reference()
        void setReference(void* ref) {
            config.reference = ref;
            socket.setReference(ref);
        }

        /// Provides the reply to the handshake: e.g. the status code if begin() has failed
        HttpReplyHeader &reply() {
            return request.reply();
        }

        /// Provides the connection, e.g. to close it with a specific status code
        HttpWebSocket &webSocket() {
            return socket;
        }

    protected:
        HttpRequest request;
        HttpWebSocketConfig config;
        HttpWebSocket socket{config};
        Url url;
        List<HttpHeaderLine> headers;
        Str protocol;
        bool is_active = false;
        unsigned long timeout = HttpIOTimeout;
        unsigned long reconnect_interval = 0;
        unsigned long last_connect = 0;

        bool connect() {
            Str key = HttpWebSocket::createKey();
            request.setTimeout(timeout);
            request.setConnection(UPGRADE);
            HttpRequestHeader &header = request.header();
            header.put(UPGRADE, WEBSOCKET);
            header.put(SEC_WEBSOCKET_KEY, key.c_str());
            header.put(SEC_WEBSOCKET_VERSION, "13");
            if (!protocol.isEmpty()) header.put(SEC_WEBSOCKET_PROTOCOL, protocol.c_str());
            for (auto it = headers.begin(); it != headers.end(); ++it) {
                header.put((*it).key.c_str(), (*it).value.c_str());
            }
            int status = request.get(url);
            last_connect = millis();
            if (status!=101 || !isValidReply(key.c_str())) {
                HttpLogger.log(Error, "HttpWebSocketClient: could not connect to %s: status %d", url.url(), status);
                request.stop();
                return false;
            }
            socket.begin(*request.client(), true);
            return socket.isOpen();
        }

        bool isValidReply(const char* key) {
            HttpReplyHeader &header = request.reply();
            const char* accept = header.get(SEC_WEBSOCKET_ACCEPT);
            const char* selected = header.get(SEC_WEBSOCKET_PROTOCOL);
            return header.contains(UPGRADE, WEBSOCKET)
                && header.contains(CONNECTION, UPGRADE)
                && accept!=nullptr && strcmp(accept, HttpWebSocket::acceptKey(key).c_str())==0
                // the server can only select a protocol which we have requested
                && (selected==nullptr || HttpHeader::listContains(protocol.c_str(), selected))
                // we did not ask for any extension
                && header.get("Sec-WebSocket-Extensions")==nullptr;
        }
};

}
