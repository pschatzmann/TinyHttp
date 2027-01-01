// The library must be usable without the global "using namespace tinyhttp"
#define TINYHTTP_NO_USING_NAMESPACE
#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"
#include "TinyHttp/Utils/WebCopy.h"

// our own classes have no conflict with the ones of the library
class HttpServer {};
class Url {};
class List {};
HttpServer server;
Url url;
List list;

WiFiServer wifi;
tinyhttp::HttpServer tinyServer(wifi);
tinyhttp::HttpRequest request;
tinyhttp::HttpWebSocketClient webSocket;
tinyhttp::ExtensionWebSocket extension("/ws");
