/**
 * @file serverEthernet.ino
 * @author Phil Schatzmann
 * @brief Webserver which uses the Arduino Ethernet library: e.g. with a W5500 module or an Ethernet shield.
 * The functionality is the same as with WiFi.
 * @copyright Copyright (c) 2027
 */

#include <SPI.h>
#include <Ethernet.h>   // network libraries must be included before TinyHttp
#define TINYHTTP_NO_WIFI // we do not need any WiFi
#include "HttpServer.h"

// The desktop build uses a different port, because 80 is reserved
#ifndef HTTP_PORT
#define HTTP_PORT 80
#endif

byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
EthernetServer ethernet(HTTP_PORT); // the port must be defined here
HttpServer server(ethernet);

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    // Define the CS pin if it is not 10: Ethernet.init(5);
    if (Ethernet.begin(mac) == 0) {
        Serial.println("No ip address received");
        while (true) delay(1000);
    }

    server.on("/", T_GET, "text/html", "<html><body><h1>Hello from Ethernet</h1></body></html>");
    server.on("/millis", T_GET, [](HttpServer *server, const char*, HttpRequestHandlerLine*) {
        char text[20];
        snprintf(text, sizeof(text), "%lu", millis());
        server->reply("text/plain", text);
    });

    // the W5100 supports only 4 connections, the W5500 supports 8
    server.setMaxPendingClients(2);
    server.setLocalIP(Ethernet.localIP());
    server.begin(HTTP_PORT);

    Serial.print("Server started at http://");
    Serial.println(server.localHost());
}

void loop() {
    server.doLoop();
    Ethernet.maintain(); // renews the ip address
}
