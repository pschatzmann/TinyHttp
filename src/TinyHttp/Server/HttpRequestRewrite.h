#pragma once

#include "TinyHttp/Basic/Str.h"

namespace tinyhttp {

/**
 * @brief Object which  information about the rewrite rule
 * 
 */
class HttpRequestRewrite {
    public:
        HttpRequestRewrite() = default;
        HttpRequestRewrite(const char *from, const char* to ) : from(from), to(to) {}
        Str from;
        Str to;

};

}
