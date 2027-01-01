#include <WiFi.h>
#include "TinyHttp.h"
#include "TinyHttp/Utils/WebCopy.h"
#include "WiFiClientSecure.h"

using namespace tinyhttp;

WiFiClientSecure client;

void setup() {
    Serial.begin(115200);
    // connect to WIFI
    WiFi.begin("SSID", "password");
    while (WiFi.status() != WL_CONNECTED) {
      delay(500);
      Serial.print(".");
    }

    // setup logger
    HttpLogger.begin(Serial, Info);

    // start the dump 
    WebCopy webCopy(client, false);
    webCopy.setTargetPath("/dump/home");   // default is the root directory
    webCopy.setStackFile("/dump/open.txt"); // default is /stack.txt
    webCopy.setMaxNameLength(0);            // no limit: the default of 8 is for 8.3 names
    webCopy.start("https://www.pschatzmann.ch/home");
}

void loop() {
}