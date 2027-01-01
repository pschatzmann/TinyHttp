/**
 * @file webSocketClient.ino
 * @author Phil Schatzmann
 * @brief WebSocket client: we send a message every 2 seconds to an echo server and print the replies.
 * To test it with the webSocketServer example use ws://<ip address>/ws
 * @copyright Copyright (c) 2027
 */

#include "TinyHttp.h"

// Can be changed by the build
#ifndef WEBSOCKET_URL
#define WEBSOCKET_URL "wss://echo.websocket.org/"
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
// The default clients are used for ws and wss. To use your own client (e.g. from
// the Ethernet library) pass it to the constructor: HttpWebSocketClient webSocket(client);
HttpWebSocketClient webSocket;
unsigned long lastTime = 0;
int count = 0;

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    // connect to WIFI
    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    webSocket.onOpen([](HttpWebSocket &ws) {
        Serial.println("connected");
    });
    webSocket.onMessage([](HttpWebSocket &ws, HttpWebSocketMessage &msg) {
        Serial.print("received: ");
        if (msg.is_text) {
            Serial.println(msg.c_str());
        } else {
            Serial.print(msg.length);
            Serial.println(" bytes");
        }
    });
    webSocket.onClose([](HttpWebSocket &ws, int code, const char* reason) {
        Serial.print("disconnected: ");
        Serial.println(code);
    });

    // try again after 5 seconds if the connection was lost
    webSocket.setReconnect(5000);
    webSocket.begin(WEBSOCKET_URL);
}

void loop() {
    webSocket.loop();

    if (webSocket.isOpen() && millis() - lastTime >= 2000) {
        lastTime = millis();
        char text[30];
        snprintf(text, sizeof(text), "message %d", ++count);
        webSocket.sendText(text);
    }
}
