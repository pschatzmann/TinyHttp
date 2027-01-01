#pragma once
#include "TinyHttp/Extensions/ExtensionStream.h"
#include "TinyHttp/Extensions/ExtensionLoggingStream.h"
#include "TinyHttp/Extensions/ExtensionWebSocket.h"

#ifndef TINYHTTP_NO_SD
#include "TinyHttp/Extensions/ExtensionSD.h"
#include "TinyHttp/Extensions/ExtensionSDStreamed.h"
#include "TinyHttp/Extensions/ExtensionMusicFileStream.h"
#include "TinyHttp/Extensions/ExtensionWebDAV.h"
#endif

#ifdef ESP32
#include "TinyHttp/Extensions/ExtensionESPTask.h"
#endif
