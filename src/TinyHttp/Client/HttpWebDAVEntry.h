#pragma once

#include "TinyHttp/Basic/Str.h"

namespace tinyhttp {

/**
 * @brief Information about a file or directory which is provided by the HttpWebDAVClient
 */
struct HttpWebDAVEntry {
    Str path;          ///< path which can be used for the methods of the HttpWebDAVClient
    Str name;          ///< name without directory
    Str content_type;  ///< mime type: might be empty
    Str last_modified; ///< e.g. Thu, 01 Jan 2026 00:00:00 GMT: might be empty
    unsigned long size = 0;
    bool is_directory = false;

    void clear() {
        path = "";
        name = "";
        content_type = "";
        last_modified = "";
        size = 0;
        is_directory = false;
    }
};

}
