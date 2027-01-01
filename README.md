# TinyHttp

[![Arduino Library](https://img.shields.io/badge/Arduino-Library-blue.svg)](https://www.arduino.cc/reference/en/libraries/)
[![CMake](https://img.shields.io/badge/CMake-Supported-blue.svg)](https://github.com/pschatzmann/TinyHttp/blob/main/CMakeLists.txt)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

TinyHttp is a header-only HTTP and WebSocket library for Arduino. It provides a server and a client, and works on microcontrollers with WiFi or Ethernet as well as on the desktop.

## Why another Library?

There are many HTTP servers for Arduino, but I kept running into the same restriction: they ran out of memory and crashed as soon as the replies got bigger.

TinyHttp avoids this by splitting the work into many small pieces. A reply does not need to fit into memory, because it can be sent in small chunks, and open streams are fed to several clients in turn. So you can serve

- __data of any size__, e.g. big files from an SD card or endless audio streams
- __several clients at the same time__, e.g. to send the same log or music to all open browsers

Everything which goes beyond the basic functionality is provided by __extensions__: you only use what you need, and you can add your own.

## Features

- __Server__: request handlers for strings, streams and callbacks, url rewriting, redirects and tunnels to other servers
- __Client__: GET, POST, PUT, DELETE and HEAD requests with http and https
- __WebSockets__: server and client
- __WebDAV__: server (to use the SD card as network drive) and client
- __Extensions__: serve files from SD, stream data, music or log messages to the browser, or run the server in a separate ESP32 task. You can also write your own.
- __Any network library__: WiFi on ESP32, ESP8266, Raspberry Pi Pico W and Arduino boards, or Ethernet

## Documentation

- [Server](https://github.com/pschatzmann/TinyHttp/wiki/Server): basic example, network start and logging
- [Client](https://github.com/pschatzmann/TinyHttp/wiki/Client): execute http requests
- [WebSockets](https://github.com/pschatzmann/TinyHttp/wiki/WebSockets): server and client
- [WebDAV](https://github.com/pschatzmann/TinyHttp/wiki/WebDAV): server and client
- [Extensions](https://github.com/pschatzmann/TinyHttp/wiki/Extensions): streaming, logging, music and files from SD
- [Network Libraries](https://github.com/pschatzmann/TinyHttp/wiki/Network-Libraries): supported boards, WiFi and Ethernet
- [Forms and Webservices](https://github.com/pschatzmann/TinyHttp/wiki/Forms-and-Webservices)
- [Desktop Build and Tests](https://github.com/pschatzmann/TinyHttp/wiki/Desktop-Build-and-Tests)
- [Examples](https://github.com/pschatzmann/TinyHttp/tree/main/examples)
- [Class Documentation](https://pschatzmann.github.io/TinyHttp/annotated.html)
- [Blog Posts](https://www.pschatzmann.ch/home/tag/tinyhttp/)

## Installation in Arduino

You can download the library as zip and call include Library -> zip library. Or you can git clone this project into the Arduino libraries folder e.g. with

```
cd  ~/Documents/Arduino/libraries
git clone https://github.com/pschatzmann/TinyHttp.git
```

I recommend to use git because you can easily update to the latest version just by executing the ```git pull``` command in the project folder.
