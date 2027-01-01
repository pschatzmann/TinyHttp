/**
 * @file server.ino
 * @author SSID (phil.schatzmann@gmail.com)
 * @brief  We start a Webserver. No processing is required in the loop! 
 * @version 0.1
 * @date 2020-11-30
 * 
 * @copyright Copyright (c) 2020
 * 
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
#ifdef ESP32
ExtensionESPTask task;  // calls server.doLoop(); in an ESP32 task
#endif

void setup() {
    Serial.begin(115200);
    // connect to WIFI
    HttpLogger.begin(Serial,Info);

    const char*htmlHallo = 
        "<!DOCTYPE html>"
        "<html>"
        "<body style='background-color:black; color:white'>"
        "<h1>Arduino Http Server</h1>"
        "<p>Hallo world...</p>"
        "</body>"
        "</html>";

    // define urls
    server.rewrite("/","/hallo.html");
    server.rewrite("/index.html","/hallo.html");
    server.on("/hallo.html",T_GET,"text/html",htmlHallo);

    // start server with task
#ifdef ESP32
    server.addExtension(task);
#endif
    server.begin(HTTP_PORT, ssid, password);
    
}

void loop(){
#ifndef ESP32
    // tasks are only supported by the ESP32
    server.doLoop();
#endif
}