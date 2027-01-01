/**
 * @file webDAVClient.ino
 * @author Phil Schatzmann
 * @brief WebDAV client: we write, list, read, rename and delete files on a WebDAV server.
 * You can test it with the webDAVServer example.
 * @copyright Copyright (c) 2027
 */

#include "TinyHttp.h"

// Can be changed by the build
#ifndef WEBDAV_URL
#define WEBDAV_URL "http://192.168.1.10/dav"
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
// The default clients are used for http and https. To use your own client (e.g. from
// the Ethernet library) pass it to the constructor: HttpWebDAVClient webDAV(client);
HttpWebDAVClient webDAV;

// Prints the result of the last step: the status is e.g. 401 if the login is wrong
void printResult(const char* step, bool ok) {
    Serial.print(step);
    Serial.print(ok ? ": ok, status " : ": failed, status ");
    Serial.println(webDAV.status());
}

void printEntry(HttpWebDAVEntry &entry, void* ref) {
    Serial.print("  ");
    Serial.print(entry.path.c_str());
    if (entry.is_directory) {
        Serial.println("/");
    } else {
        Serial.print(" ");
        Serial.print(entry.size);
        Serial.println(" bytes");
    }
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

    webDAV.begin(WEBDAV_URL);
    webDAV.setLogin("user", "password");

    // the status is 405 if the directory already exists
    printResult("mkdir", webDAV.mkdir("/example"));
    printResult("put", webDAV.put("/example/hello.txt", "Hello World\n"));
    printResult("rename", webDAV.rename("/example/hello.txt", "/example/hello world.txt", true));
    printResult("list", webDAV.list("/example", printEntry));
    // the content is written to Serial: you can also use a File
    printResult("get", webDAV.get("/example/hello world.txt", Serial));
    printResult("remove", webDAV.remove("/example/hello world.txt"));
}

void loop() {}
