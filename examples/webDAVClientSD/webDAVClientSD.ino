/**
 * @file webDAVClientSD.ino
 * @author Phil Schatzmann
 * @brief WebDAV client: backup of the files on the SD card to a WebDAV server. We upload the files of
 * a directory which do not exist on the server or which have a different size.
 * @copyright Copyright (c) 2027
 */

#include "TinyHttp.h"
#include <SPI.h>
#include <SD.h>
#include "TinyHttp/Server/HttpSDCard.h"

// Can be changed by the build
#ifndef WEBDAV_URL
#define WEBDAV_URL "http://192.168.1.10/dav"
#endif

// On the desktop we use a separate directory, because we do not want to upload the files of the computer
#ifdef HOST
#define DIRECTORY "webdav-backup"
#else
#define DIRECTORY "/"
#endif

const char* ssid = "SSID";
const char* password = "PASSWORD";
const char* targetDirectory = "/backup";
HttpWebDAVClient webDAV;

// Checks if the server has a file with the same name and size
bool isUploaded(List<HttpWebDAVEntry> &entries, const char* name, unsigned long size) {
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        HttpWebDAVEntry &entry = *it;
        if (!entry.is_directory && entry.size == size && entry.name.equals(name)) return true;
    }
    return false;
}

void backup() {
    List<HttpWebDAVEntry> entries;
    if (!webDAV.list(targetDirectory, entries)) {
        // 404: the directory does not exist yet
        if (webDAV.status() != 404 || !webDAV.mkdir(targetDirectory)) {
            Serial.print("No access to the server: status ");
            Serial.println(webDAV.status());
            return;
        }
    }

    File directory = SD.open(DIRECTORY);
    if (!directory) {
        Serial.println("Could not open the directory");
        return;
    }
    while (true) {
        File file = directory.openNextFile();
        if (!file) break;
        // some SD libraries provide the name with the directory
        const char* slash = strrchr(file.name(), '/');
        Str name(slash == nullptr ? file.name() : slash + 1);
        if (!file.isDirectory()) {
            Serial.print(name.c_str());
            if (isUploaded(entries, name.c_str(), file.size())) {
                Serial.println(": no change");
            } else {
                Str target(targetDirectory);
                target += "/";
                target += name.c_str();
                bool ok = webDAV.put(target.c_str(), file, file.size());
                Serial.print(ok ? ": uploaded, status " : ": failed, status ");
                Serial.println(webDAV.status());
            }
        }
        file.close();
    }
    directory.close();
    Serial.println("Backup finished");
}

void setup() {
    Serial.begin(115200);
    HttpLogger.begin(Serial, Warning);

    // Use e.g. HttpSDCard::begin(5) if your SD card does not use the standard CS pin
    if (!HttpSDCard::begin()) {
        Serial.println("No SD card");
        return;
    }

    // connect to WIFI
    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    webDAV.begin(WEBDAV_URL);
    webDAV.setLogin("user", "password");
    backup();
}

void loop() {}
