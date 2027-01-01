/**
 * @file client.ino
 * @author Phil Schatzmann
 * @brief Http client: we execute a GET and a POST request and print the results.
 * @copyright Copyright (c) 2027
 */

#include "HttpRequest.h"

const char* ssid = "SSID";
const char* password = "PASSWORD";

// The default clients are used for http and https. To use your own client (e.g. from
// the Ethernet library) pass it to the constructor: HttpRequest request(client);
HttpRequest request;
Url getUrl("https://httpbin.org/get");
Url postUrl("https://httpbin.org/post");
uint8_t buffer[512];

void printResult(int status) {
    Serial.print("Status: ");
    Serial.print(status);
    Serial.print(" ");
    Serial.println(request.reply().statusMessage());
    Serial.print("Content-Type: ");
    Serial.println(request.reply().get(CONTENT_TYPE));

    // The result can have any size, because we process it in small pieces
    int len;
    while ((len = request.readBody(buffer, sizeof(buffer))) > 0) {
        Serial.write(buffer, len);
    }
    Serial.println();
    request.stop();
}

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

    printResult(request.get(getUrl));
    printResult(request.post(postUrl, "application/json", "{\"temperature\": 21}"));
}

void loop() {}
