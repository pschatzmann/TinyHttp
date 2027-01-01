#pragma once
/// Include this file first: the Arduino builder only finds the library with the help of this header.
/// Http server, http client, WebSocket client and WebDAV client. The extensions are not included, because they need additional
/// libraries (e.g. SD): add TinyHttp/HttpExtensions.h if you want to use them
#include "TinyHttp/HttpServer.h"
#include "TinyHttp/HttpRequest.h"
#include "TinyHttp/HttpWebSocketClient.h"
#include "TinyHttp/HttpWebDAVClient.h"

// All classes are in the namespace tinyhttp: define TINYHTTP_NO_USING_NAMESPACE before the include if this leads
// to conflicts with other libraries
#ifndef TINYHTTP_NO_USING_NAMESPACE
using namespace tinyhttp;
#endif
