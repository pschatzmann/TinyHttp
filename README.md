# TinyHttp (Media) Server

[![Arduino Library](https://img.shields.io/badge/Arduino-Library-blue.svg)](https://www.arduino.cc/reference/en/libraries/)
[![CMake](https://img.shields.io/badge/CMake-Supported-blue.svg)](https://github.com/pschatzmann/TinyHttp/blob/main/CMakeLists.txt)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

There is a good choice of different Http Server implementations for Arduino. Somehow however I was always fighting with some restrictions: E.g the server was crashing because it was running out of memory.

So I decided to to investigate if it is possible to achieve the following goals:

- Serving of a potentially __unbounded amount of data__ 
- __concurrent__ handling of __multiple requests__.
- Support for __Extensions__ to add additional functionality

In my alternative design I try to split the processing up into many small pieces: So instead of sending a single big reply we can use the chunked http transfer encoding to feed many clients with small replies.  

This should resolve also the memory restrictions for good because we do not have any upper totoal limit for the reply any more! 

The basic HttpServer class just provides the functionality to

- receive / interpret requests
- define rewrites
- register reply handlers (callbacks)
- register extensions
- provide replies 
- forward to URL
- tunnel to URL

I also added a small http client implementation by re-using the same functionality which was needed for the Server.

This is a header only library, which works with WiFi and Ethernet.

## Documentation

- [Server](https://github.com/pschatzmann/TinyHttp/wiki/Server): basic example, network start and logging
- [Client](https://github.com/pschatzmann/TinyHttp/wiki/Client): execute http requests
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
