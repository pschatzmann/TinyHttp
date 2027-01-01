// Second file which uses all headers: the program can only be linked if the headers
// do not define any global variables or functions which are not inline
#include <Arduino.h>

#include "TinyHttp.h"
#include "TinyHttp/HttpExtensions.h"
#include "TinyHttp/Basic/SDStack.h"
#include "TinyHttp/Utils/WebCopy.h"

HttpLoggerClass* loggerOfSecondFile() { return &HttpLogger; }
