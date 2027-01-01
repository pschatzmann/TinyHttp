#pragma once

namespace tinyhttp {

/**
 * @brief Mapping from file extensions to mime types
 * 
 */
struct MimeExtension {
    const char* extension;
    const char* mime;
};

/**
 * @brief Table with the supported mime types. This is a template, because in a header only library the
 * static data of a template can be defined in the header and exists only once in the program.
 */
template <class T>
struct HttpMimeTable {
    static const MimeExtension values[18];
};

template <class T>
const MimeExtension HttpMimeTable<T>::values[18] = {
    {".htm","text/html"},
    {".html","text/html"},
    {".css","text/css"},
    {".xml","text/xml"},
    {".js","application/javascript"},
    {".png","image/png"},
    {".gif","image/gif"},
    {".jpeg","image/jpeg"},
    {".jpg","image/jpeg"},
    {".svg","image/svg+xml"},
    {".ico","image/x-icon"},
    {".pdf","application/pdf"},
    {".zip","application/zip"},
    {".txt","text/plain"},
    {".json","application/json"},
    {".mp3","audio/mpeg"},
    {".wav","audio/wav"},
    {nullptr,nullptr}
};

/// The mime types which are used by default: the last entry is null
static const MimeExtension (&defaultMimeTable)[18] = HttpMimeTable<void>::values;

} // namespace
