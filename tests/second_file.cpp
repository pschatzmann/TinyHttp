// Second file which uses all headers: the program can only be linked if the headers
// do not define any global variables or functions which are not inline
#include <Arduino.h>

#include "HttpServer.h"
#include "HttpExtensions.h"
#include "Basic/SDStack.h"
#include "Utils/WebCopy.h"

HttpLoggerClass* loggerOfSecondFile() { return &HttpLogger; }
