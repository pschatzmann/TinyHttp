/**
 * @file webSocketServer.ino
 * @author Phil Schatzmann
 * @brief A simple chat: open the page in multiple browser windows. The messages are forwarded to all
 * clients and we send the uptime every second.
 * @copyright Copyright (c) 2027
 */

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"

// The desktop build uses a different port, because 80 is reserved
#ifndef HTTP_PORT
#define HTTP_PORT 80
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
WiFiServer wifi;
HttpServer server(wifi);
ExtensionWebSocket webSocket("/ws");
unsigned long lastTime = 0;

const char* html = R"(<!DOCTYPE html>
<html>
<body>
  <h1>WebSocket Chat</h1>
  <p>Uptime: <span id='uptime'>-</span></p>
  <form id='form'><input id='text' autocomplete='off'><button>Send</button></form>
  <div id='log'></div>
  <script>
    const show = text => {
      const line = document.createElement('div');
      line.textContent = text;
      document.getElementById('log').prepend(line);
    };
    let ws;
    const connect = () => {
      ws = new WebSocket('ws://' + location.host + '/ws');
      ws.onopen = () => show('connected');
      ws.onclose = () => { show('disconnected'); setTimeout(connect, 2000); };
      ws.onmessage = event => {
        if (event.data.startsWith('uptime:')) {
          document.getElementById('uptime').textContent = event.data.substring(7);
        } else {
          show(event.data);
        }
      };
    };
    document.getElementById('form').onsubmit = event => {
      event.preventDefault();
      const input = document.getElementById('text');
      ws.send(input.value);
      input.value = '';
    };
    connect();
  </script>
</body>
</html>)";

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    webSocket.onOpen([](HttpWebSocket &ws) {
        // only sent to the new client
        ws.sendText("Welcome!");
    });
    webSocket.onMessage([](HttpWebSocket &ws, HttpWebSocketMessage &msg) {
        Serial.print("received: ");
        Serial.println(msg.c_str());
        // sent to all clients
        webSocket.sendText(msg.c_str());
    });
    webSocket.onClose([](HttpWebSocket &ws, int code, const char* reason) {
        Serial.print("closed: ");
        Serial.println(code);
    });

    server.on("/", T_GET, "text/html", html);
    server.addExtension(webSocket);
    server.begin(HTTP_PORT, ssid, password);
}

void loop() {
    server.doLoop();

    if (millis() - lastTime >= 1000) {
        lastTime = millis();
        char text[30];
        snprintf(text, sizeof(text), "uptime:%lu", millis() / 1000);
        webSocket.sendText(text);
    }
}
