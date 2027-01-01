/**
 * @file serverWebCopy.ino
 * @author SSID (phil.schatzmann@gmail.com)
 * @brief  We copy an external website to the SD card and start a Webserver which serves the
 * copied pages.
 * @version 0.2
 * @date 2020-11-30
 * 
 * @copyright Copyright (c) 2020
 * 
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "TinyHttp.h"
#include "TinyHttp/Extensions/ExtensionSD.h"
#include "TinyHttp/Utils/WebCopy.h"

// The desktop build uses a different port, because 80 is reserved
#ifndef HTTP_PORT
#define HTTP_PORT 80
#endif

using namespace tinyhttp;

WiFiServer wifi;
HttpServer server(wifi);
ExtensionSD sd("/dump/*");
WiFiClientSecure client;

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    // connect to WIFI
    WiFi.begin("network name", "password");
    while (WiFi.status() != WL_CONNECTED) {        
      delay(500);
      Serial.print(".");
    }

    // copy the website: this takes some time
    client.setInsecure();
    WebCopy webCopy(client, false);
    webCopy.setTargetPath("/dump");
    webCopy.setStackFile("/dump-open.txt");
    webCopy.setMaxNameLength(0); // use 8 if the SD library does not support long names
    webCopy.start("https://www.pschatzmann.ch/home");

    server.rewrite("/", "/dump/home.htm");
    server.addExtension(sd);
    server.begin(HTTP_PORT);
}

void loop(){
    server.doLoop();
}
