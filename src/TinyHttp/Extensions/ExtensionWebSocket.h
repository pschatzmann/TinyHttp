#pragma once

#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Server/HttpLock.h"
#include "TinyHttp/Server/HttpServer.h"
#include "TinyHttp/WebSocket/HttpWebSocket.h"

namespace tinyhttp {

/**
 * @brief Extension which provides WebSockets: register the callbacks and add it to the server.
 *
 * The connections are processed by the loop of the server. They can also be used in other tasks: the data is
 * sent immediately. A HttpWebSocket is valid until its onClose callback has ended.
 */
class ExtensionWebSocket : public Extension {
    public:
        ExtensionWebSocket(const char* url) {
            HttpLogger.log(Info, "ExtensionWebSocket");
            hl.setPath(url);
            hl.method = T_GET;
            hl.context[0] = this;
            hl.fn = [](HttpServer *server, const char* requestPath, HttpRequestHandlerLine *hl) {
                static_cast<ExtensionWebSocket*>(hl->context[0])->upgrade(*server, requestPath);
            };
        }

        ExtensionWebSocket(const ExtensionWebSocket&) = delete;
        ExtensionWebSocket& operator=(const ExtensionWebSocket&) = delete;

        /// Ends all connections
        ~ExtensionWebSocket() {
            // the server must not use us any more
            unregister();
            for (auto it = sockets.begin(); it != sockets.end(); ++it) {
                (*it)->close(HttpWebSocket::CloseGoingAway);
                (*it)->stop();
                delete *it;
            }
        }

        /// Called for each new connection
        void onOpen(void (*callback)(HttpWebSocket &ws)) {
            config.on_open = callback;
        }

        /// Called for each received message: to reply use ws.sendText() or ws.sendBinary()
        void onMessage(void (*callback)(HttpWebSocket &ws, HttpWebSocketMessage &msg)) {
            config.on_message = callback;
        }

        /// Called when a connection has ended
        void onClose(void (*callback)(HttpWebSocket &ws, int code, const char* reason)) {
            config.on_close = callback;
        }

        /// Optional check of new connections: return false to refuse it. Browsers allow any web page to open a
        /// connection, so you might want to check the Origin in server.requestHeader()
        void onAccept(bool (*callback)(HttpServer &server, const char* requestPath)) {
            on_accept = callback;
        }

        /// Sends the text to all clients: returns the number of clients
        int sendText(const char* text) {
            return sendText(text, text==nullptr ? 0 : strlen(text));
        }

        int sendText(const char* text, size_t len) {
            HttpLockGuard guard(lock);
            int count = 0;
            for (auto it = sockets.begin(); it != sockets.end(); ++it) {
                if ((*it)->sendText(text, len)) count++;
            }
            return count;
        }

        /// Sends binary data to all clients: returns the number of clients
        int sendBinary(const void* data, size_t len) {
            HttpLockGuard guard(lock);
            int count = 0;
            for (auto it = sockets.begin(); it != sockets.end(); ++it) {
                if ((*it)->sendBinary(data, len)) count++;
            }
            return count;
        }

        /// Number of open connections
        int clientCount() {
            HttpLockGuard guard(lock);
            int count = 0;
            for (auto it = sockets.begin(); it != sockets.end(); ++it) {
                if ((*it)->isOpen()) count++;
            }
            return count;
        }

        /// Returns true if there is any open connection
        bool isOpen() {
            return clientCount()>0;
        }

        /// Closes all connections
        void close(int code=HttpWebSocket::CloseGoingAway, const char* reason="") {
            HttpLockGuard guard(lock);
            for (auto it = sockets.begin(); it != sockets.end(); ++it) {
                (*it)->close(code, reason);
            }
        }

        /// Defines the maximum number of connections: the default is 8
        void setMaxClients(int count) {
            max_clients = count;
        }

        /// Defines the maximum length of a received message: the default is 4096 bytes. The memory is only
        /// allocated if it is needed
        void setMaxMessageLength(size_t len) {
            config.max_message_length = len;
        }

        /// Defines after which time (in ms) without any data we check if the client is still there: 0 deactivates
        /// the check. The default is 30 seconds.
        void setPingInterval(unsigned long ms) {
            config.ping_interval = ms;
        }

        /// Defines the supported subprotocol: it is confirmed if the client has requested it
        void setProtocol(const char* name) {
            protocol = name;
        }

        /// Initial value of HttpWebSocket::reference()
        void setReference(void* ref) {
            config.reference = ref;
        }

        void open(HttpServer *server) override {
            server->addHandler(&hl);
        }

    protected:
        HttpRequestHandlerLine hl{1};
        HttpWebSocketConfig config;
        bool (*on_accept)(HttpServer &server, const char* requestPath) = nullptr;
        HttpLock lock;
        List<HttpWebSocket*> sockets;
        int max_clients = 8;
        Str protocol;

        // processes the handshake
        void upgrade(HttpServer &server, const char* path) {
            HttpRequestHeader &request = server.requestHeader();
            const char* key = request.get(SEC_WEBSOCKET_KEY);
            const char* version = request.get(SEC_WEBSOCKET_VERSION);
            if (!request.contains(UPGRADE, WEBSOCKET)
            || !request.contains(CONNECTION, UPGRADE)) {
                server.replyHeader().put(UPGRADE, WEBSOCKET);
                server.reply(426, "Upgrade Required");
                return;
            }
            if (version==nullptr || strcmp(version, "13")!=0) {
                server.replyHeader().put(SEC_WEBSOCKET_VERSION, "13");
                server.reply(426, "Upgrade Required");
                return;
            }
            // 16 bytes as base64
            if (key==nullptr || strlen(key)!=24) {
                server.reply(400, "Bad Request");
                return;
            }
            if (on_accept!=nullptr && !on_accept(server, path)) {
                server.reply(403, "Forbidden");
                return;
            }

            HttpLockGuard guard(lock);
            if ((int)sockets.size()>=max_clients) {
                HttpLogger.log(Warning, "ExtensionWebSocket: too many clients");
                server.reply(503, "Service Unavailable");
                return;
            }
            HttpReplyHeader reply;
            reply.setValues(101, "Switching Protocols");
            reply.put(UPGRADE, WEBSOCKET);
            reply.put(CONNECTION, UPGRADE);
            reply.put(SEC_WEBSOCKET_ACCEPT, HttpWebSocket::acceptKey(key).c_str());
            if (!protocol.isEmpty()
            && request.contains(SEC_WEBSOCKET_PROTOCOL, protocol.c_str())) {
                reply.put(SEC_WEBSOCKET_PROTOCOL, protocol.c_str());
            }
            reply.write(server.client());

            HttpWebSocket *ws = new HttpWebSocket(config);
            sockets.push_back(ws);
            ws->begin(server.connection());
        }

        void doLoop() override {
            HttpLockGuard guard(lock);
            for (int pos=0; pos<(int)sockets.size();) {
                HttpWebSocket *ws = sockets[pos];
                if (ws->loop()) {
                    pos++;
                } else {
                    sockets.erase(sockets.begin()+pos);
                    delete ws;
                }
            }
        }
};

}
