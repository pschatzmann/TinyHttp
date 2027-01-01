#pragma once

#include <Arduino.h>
#include "Client.h"
#include "TinyHttp/Server/HttpLogger.h"

/**
 * Selection of the WiFi library: on the ESP32, ESP8266, Raspberry Pi Pico (W) and on the desktop it is included
 * automatically. Define TINYHTTP_NO_WIFI before including the library if you do not want this.
 *
 * With all other network libraries (e.g. Ethernet.h, WiFiS3.h or WiFiNINA.h) you need to include them in your
 * sketch before TinyHttp.
 *
 * TINYHTTP_WIFI is defined if there is a WiFi object. TINYHTTP_CLIENT and TINYHTTP_CLIENT_SECURE are the default
 * clients of the HttpRequest.
 */
#ifndef TINYHTTP_NO_WIFI
#  if defined(WiFiS3_h) || defined(WiFiNINA_h) || (defined(ARDUINO_ARCH_SAMD) && defined(WIFI_H))
#    define TINYHTTP_WIFI
#    define TINYHTTP_CLIENT WiFiClient
#    define TINYHTTP_CLIENT_SECURE WiFiSSLClient
#  elif defined(ARDUINO_ARCH_MBED) && defined(WiFi_h)
#    include <WiFiSSLClient.h>
#    define TINYHTTP_WIFI
#    define TINYHTTP_CLIENT WiFiClient
#    define TINYHTTP_CLIENT_SECURE WiFiSSLClient
#  elif defined(ESP8266)
#    include <ESP8266WiFi.h>
#    include <WiFiClientSecure.h>
#    define TINYHTTP_WIFI
#    define TINYHTTP_CLIENT WiFiClient
#    define TINYHTTP_CLIENT_SECURE WiFiClientSecure
#  elif defined(ESP32) || defined(HOST) || defined(IS_DESKTOP) || (defined(ARDUINO_ARCH_RP2040) && !defined(ARDUINO_ARCH_MBED))
#    include <WiFi.h>
#    include <WiFiClientSecure.h>
#    define TINYHTTP_WIFI
#    define TINYHTTP_CLIENT WiFiClient
#    define TINYHTTP_CLIENT_SECURE WiFiClientSecure
#  endif
#endif

namespace tinyhttp {

/**
 * The network libraries have slightly different methods. The first function of each group is used if the method
 * is available: an int parameter has the priority over a long parameter and this one over ...
 */
namespace network {

template <class S>
auto begin(S &server, int port, int) -> decltype(server.begin((uint16_t)port), void()) {
    server.begin((uint16_t)port);
}
template <class S>
void begin(S &server, int port, long) {
    HttpLogger.log(Info, "the port %d must be identical to the port of the server object", port);
    server.begin();
}

template <class S>
auto accept(S &server, int) -> decltype(server.accept()) {
    return server.accept();
}
template <class S>
auto accept(S &server, long) -> decltype(server.available()) {
    return server.available();
}

template <class S>
auto end(S &server, int) -> decltype(server.end(), void()) {
    server.end();
}
template <class S>
auto end(S &server, long) -> decltype(server.stop(), void()) {
    server.stop();
}
template <class S>
void end(S &server, ...) {
    HttpLogger.log(Warning, "the server object can not be stopped");
}

template <class C>
auto setNoDelay(C &client, int) -> decltype(client.setNoDelay(true), void()) {
    client.setNoDelay(true);
}
template <class C>
void setNoDelay(C &client, long) {}

template <class C>
auto setInsecure(C &client, int) -> decltype(client.setInsecure(), void()) {
    client.setInsecure();
}
template <class C>
void setInsecure(C &client, long) {}

}  // namespace network

/**
 * @brief Connection to a client, which is independent of the network library. All copies refer to the same
 * client, which is released together with the last copy.
 */
class HttpConnection {
    public:
        /// Undefined connection
        HttpConnection() = default;

        /// Takes a copy of the client: e.g. a WiFiClient or EthernetClient
        template <class C>
        HttpConnection(const C &client) {
            static_assert(!__is_abstract(C), "Use HttpServer::connection() instead of client()");
            holder = new HolderT<C>(client);
        }

        HttpConnection(const HttpConnection &other) {
            assign(other.holder);
        }

        HttpConnection& operator=(const HttpConnection &other) {
            if (holder!=other.holder){
                release();
                assign(other.holder);
            }
            return *this;
        }

        ~HttpConnection() {
            release();
        }

        /// Creates a connection with a new client for outgoing requests: certificates are not checked
        template <class C>
        static HttpConnection create() {
            HolderT<C> *new_holder = new HolderT<C>();
            network::setInsecure(new_holder->typed_client, 0);
            HttpConnection result;
            result.holder = new_holder;
            return result;
        }

        /// Returns true if there is a client
        bool isDefined() const {
            return holder!=nullptr;
        }

        /// Provides the client: only valid if isDefined() is true
        Client &client() const {
            return holder->client();
        }

        operator Client&() const {
            return client();
        }

        bool connected() const {
            return holder!=nullptr && holder->client().connected();
        }

        int available() const {
            return holder==nullptr ? 0 : holder->client().available();
        }

        void stop() const {
            if (holder!=nullptr) holder->client().stop();
        }

        /// Defines the timeout in milliseconds
        void setTimeout(unsigned long ms) const {
            if (holder!=nullptr) holder->setTimeout(ms);
        }

        /// Sends small packets immediately, if this is supported by the network library
        void setNoDelay() const {
            if (holder!=nullptr) holder->setNoDelay();
        }

    protected:
        /**
         * @brief Manages the client and the number of connections which are using it
         */
        struct Holder {
            int count = 1;
            virtual ~Holder() = default;
            virtual Client &client() = 0;
            virtual void setTimeout(unsigned long ms) = 0;
            virtual void setNoDelay() = 0;
        };

        /**
         * @brief Holder for the client class of a network library
         */
        template <class C>
        struct HolderT : public Holder {
            C typed_client;
            HolderT() = default;
            HolderT(const C &client) : typed_client(client) {}
            Client &client() override { return typed_client; }
            void setTimeout(unsigned long ms) override { typed_client.setTimeout(ms); }
            void setNoDelay() override { network::setNoDelay(typed_client, 0); }
        };

        Holder *holder = nullptr;

        void assign(Holder *newHolder) {
            holder = newHolder;
            if (holder!=nullptr) changeCount(1);
        }

        void release() {
            if (holder!=nullptr && changeCount(-1)==0) delete holder;
            holder = nullptr;
        }

        // the copies might be used by different tasks: see ExtensionESPTask
        int changeCount(int value) {
#ifdef ESP32
            return __atomic_add_fetch(&holder->count, value, __ATOMIC_ACQ_REL);
#else
            return holder->count += value;
#endif
        }
};

/**
 * @brief Server object of a network library
 */
class HttpNetworkServer {
    public:
        virtual ~HttpNetworkServer() = default;
        virtual void begin(int port) = 0;
        virtual void end() = 0;
        /// Provides the next client: it is not connected if there is none
        virtual HttpConnection accept() = 0;
};

/**
 * @brief Implementation for a specific server class: e.g. WiFiServer or EthernetServer
 */
template <class S>
class HttpNetworkServerT : public HttpNetworkServer {
    public:
        HttpNetworkServerT(S &server) : server(server) {}
        void begin(int port) override { network::begin(server, port, 0); }
        void end() override { network::end(server, 0); }
        HttpConnection accept() override {
            auto client = network::accept(server, 0);
            // do not allocate any memory if there is no client
            return client.connected() ? HttpConnection(client) : HttpConnection();
        }

    protected:
        S &server;
};

}
