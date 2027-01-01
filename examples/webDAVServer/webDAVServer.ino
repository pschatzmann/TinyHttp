/**
 * @file webDAVServer.ino
 * @author Phil Schatzmann
 * @brief Provides the files of a SD card as network drive: open http://<ip address>/dav in your file manager
 * (e.g. dav://<ip address>/dav on Linux).
 * @copyright Copyright (c) 2027
 */

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"

// The desktop build uses a different port, because 80 is reserved
#ifndef HTTP_PORT
#define HTTP_PORT 80
#endif

// On the desktop we use a separate directory, because we do not want to provide all files of the computer
#ifdef HOST
#define DIRECTORY "webdav"
#else
#define DIRECTORY "/"
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
WiFiServer wifi;
HttpServer server(wifi);
// Define the CS pin as last parameter if you do not use the standard pin
ExtensionWebDAV webDAV("/dav", DIRECTORY);

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    // by default the access is read only and there is no login
    webDAV.setWritable(true);
    webDAV.setLogin("user", "password");

    server.addExtension(webDAV);
    server.begin(HTTP_PORT, ssid, password);

#ifdef ESP32
    // the power saving of the WiFi makes each reply slower
    WiFi.setSleep(false);
#endif

#ifdef HOST
    if (!SD.exists(DIRECTORY)) SD.mkdir(DIRECTORY);
#endif
}

void loop() {
    server.doLoop();
}
