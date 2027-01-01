#pragma once

#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Client/HttpRequest.h"
#include "TinyHttp/Client/HttpWebDAVEntry.h"
#include "TinyHttp/Client/HttpWebDAVParser.h"
#include "TinyHttp/Server/HttpBase64.h"

namespace tinyhttp {

/**
 * @brief WebDAV client: lists, reads and changes the files of a WebDAV server. This can be e.g. a NAS, a cloud
 * storage or the ExtensionWebDAV.
 *
 * All paths are relative to the url which is defined with begin() and do not need to be encoded: e.g. "/my file.txt".
 * If a method returns false you can find the reason with status(): e.g. 401 if the login is wrong, 404 if the file
 * does not exist or 0 if there was no connection or reply.
 *
 * On the platforms with WiFi you can use the default client: otherwise you need to provide one, e.g. an EthernetClient.
 * Please note that the default client does not check the certificate of a https server. If you need this, provide
 * your own client: e.g. a WiFiClientSecure for which you have called setCACert().
 *
 * The login uses basic authentication: so use https if others have access to the network.
 */
class HttpWebDAVClient {
    public:
        HttpWebDAVClient() {
            setTimeout(DefaultTimeout);
        }

        HttpWebDAVClient(Client &client) : request(client) {
            setTimeout(DefaultTimeout);
        }

        HttpWebDAVClient(const HttpWebDAVClient&) = delete;
        HttpWebDAVClient& operator=(const HttpWebDAVClient&) = delete;

        /// Defines the url of the server: e.g. http://192.168.1.10/dav. The connection is opened by the requests
        bool begin(const char* serverUrl) {
            Url url(serverUrl);
            StrView protocol(url.protocol());
            is_valid_url = (protocol.equals("http") || protocol.equals("https")) && !StrView(url.host()).isEmpty();
            if (!is_valid_url) {
                HttpLogger.log(Error, "HttpWebDAVClient: the url must start with http:// or https://");
                return false;
            }
            // without user:password@
            root = url.protocol();
            root += "://";
            root += HttpRequest::hostHeader(url).c_str();
            base = url.path();
            while (base.endsWith("/")) base.setLength(base.length()-1);
            return true;
        }

        /// Defines the user and password
        void setLogin(const char* user, const char* password) {
            Str login(user);
            login += ":";
            login += password;
            authorization = "Basic ";
            authorization += HttpBase64::encode((const uint8_t*)login.c_str(), login.length()).c_str();
        }

        /// Defines the maximum time in ms to wait for the reply: the default is 15 seconds, because the server needs
        /// some time to copy or delete a directory
        void setTimeout(unsigned long timeoutMs) {
            request.setTimeout(timeoutMs);
        }

        /// Calls the callback for each file and directory in the indicated directory. Do not use this client in the
        /// callback: if you need this, use the method which provides a List
        bool list(const char* path, void (*callback)(HttpWebDAVEntry &entry, void* ref), void* ref=nullptr) {
            Listing listing;
            listing.callback = callback;
            listing.ref = ref;
            return processList(path, "1", listing);
        }

        /// Adds each file and directory in the indicated directory to the result
        bool list(const char* path, List<HttpWebDAVEntry> &result) {
            return list(path, [](HttpWebDAVEntry &entry, void* ref) {
                static_cast<List<HttpWebDAVEntry>*>(ref)->push_back(entry);
            }, &result);
        }

        /// Provides the information about a single file or directory
        bool info(const char* path, HttpWebDAVEntry &result) {
            result.clear();
            Listing listing;
            listing.callback = [](HttpWebDAVEntry &entry, void* ref) { *static_cast<HttpWebDAVEntry*>(ref) = entry; };
            listing.ref = &result;
            listing.is_info = true;
            return processList(path, "0", listing) && listing.count>0;
        }

        /// Returns true if the file or directory exists
        bool exists(const char* path) {
            HttpWebDAVEntry entry;
            return info(path, entry);
        }

        /// Reads the file and writes the data to the output: returns false if the file is not complete
        bool get(const char* path, Print &out) {
            if (!open(path)) return false;
            Vector<uint8_t> buffer(0);
            buffer.resize(BufferSize);
            bool result = true;
            int len;
            while (result && (len = read(buffer.data(), buffer.size()))>0) {
                result = out.write(buffer.data(), len)==(size_t)len;
                if (!result) HttpLogger.log(Error, "HttpWebDAVClient: could not write the data");
            }
            return close() && result;
        }

        /// Opens a file to process it in small pieces with read(): call close() at the end
        bool open(const char* path) {
            if (!start(path)) return false;
            is_open = send(T_GET)==200;
            if (!is_open) request.stop();
            return is_open;
        }

        /// Provides the next data of the opened file: waits for the data if necessary and returns 0 at the end
        int read(uint8_t* data, int len) {
            return is_open ? request.readBody(data, len) : 0;
        }

        /// Ends the reading: returns false if we did not receive the complete file
        bool close() {
            if (!is_open) return false;
            is_open = false;
            bool result = request.isBodyComplete();
            request.stop();
            return result;
        }

        /// Writes a text file: an existing file is replaced
        bool put(const char* path, const char* text, const char* mime="text/plain") {
            return put(path, (const uint8_t*)text, strlen(text), mime);
        }

        /// Writes the data to a file: an existing file is replaced
        bool put(const char* path, const uint8_t* data, int len, const char* mime=nullptr) {
            return start(path) && end(send(T_PUT, getMime(mime), (const char*)data, len));
        }

        /// Writes the indicated number of bytes from the stream (e.g. a File) to a file: an existing file is replaced
        bool put(const char* path, Stream &in, uint32_t size, const char* mime=nullptr) {
            if (!start(path)) return false;
            last_status = request.put(url, getMime(mime), in, size);
            return end(last_status);
        }

        /// Creates a directory: if it already exists we return false and the status is 405
        bool mkdir(const char* path) {
            return start(path, true) && end(send(T_MKCOL));
        }

        /// Deletes a file or a directory with all its content
        bool remove(const char* path) {
            if (!start(path)) return false;
            if (isDirectoryRedirect(send(T_DELETE)) && start(path, true)) send(T_DELETE);
            return end(last_status);
        }

        /// Renames or moves a file or directory. If the target exists we return false and the status is 412
        bool rename(const char* from, const char* to, bool overwrite=false) {
            return processCopy(T_MOVE, from, to, overwrite);
        }

        /// Copies a file or directory. If the target exists we return false and the status is 412
        bool copy(const char* from, const char* to, bool overwrite=false) {
            return processCopy(T_COPY, from, to, overwrite);
        }

        /// Provides the http status of the last request: 0 if there was no connection or reply
        int status() {
            return last_status;
        }

    protected:
        /**
         * @brief Data to process the reply of a list request
         */
        struct Listing {
            void (*callback)(HttpWebDAVEntry &entry, void* ref) = nullptr;
            void* ref = nullptr;
            bool is_info = false; // information about the path itself
            int count = 0;
            Str path;      // requested path without / at the end
            Str full_path; // the same with the path of the url
        };

        static const unsigned long DefaultTimeout = 15000;
        static const int BufferSize = 1024;
        HttpRequest request;
        Str root; // protocol and host
        Str base; // path of the url without / at the end
        Str authorization;
        Url url;
        bool is_valid_url = false;
        bool is_open = false;
        bool is_listing = false;
        int last_status = 0;

        static const char* getMime(const char* mime) {
            return mime==nullptr ? "application/octet-stream" : mime;
        }

        /// Adds the path without / at the end: it always starts with a /
        static void addPath(Str &result, const char* path) {
            Str clean;
            if (*path!='/') clean = "/";
            clean += path;
            while (clean.endsWith("/")) clean.setLength(clean.length()-1);
            result += clean.c_str();
        }

        static void addEncodedPath(Str &result, const char* path) {
            Str clean;
            addPath(clean, path);
            if (!clean.isEmpty()) Url::addEncoded(result, clean.c_str());
        }

        /// Prepares a new request
        bool start(const char* path, bool is_directory=false) {
            last_status = 0;
            if (is_listing) {
                HttpLogger.log(Error, "HttpWebDAVClient: do not use the client in the callback of list()");
                return false;
            }
            is_open = false;
            if (!is_valid_url) {
                HttpLogger.log(Error, "HttpWebDAVClient: call begin() to define the url");
                return false;
            }
            Str full(root);
            full += base.c_str();
            addEncodedPath(full, path);
            if (is_directory) full += "/";
            url.setUrl(full.c_str());
            // the values of a failed request must not be used again
            request.header().clear();
            if (!authorization.isEmpty()) request.header().put("Authorization", authorization.c_str());
            return true;
        }

        int send(TinyMethodID method, const char* mime=nullptr, const char* data=nullptr, int len=-1) {
            last_status = request.send(method, url, mime, data, len);
            return last_status;
        }

        /// Some servers redirect the request if the / at the end of a directory is missing. We do not use the provided
        /// url, because we must not send the login to a different server
        bool isDirectoryRedirect(int status) {
            if (status!=301 && status!=302 && status!=307 && status!=308) return false;
            Url location(request.reply().get(LOCATION));
            return StrView(location.path()).endsWith("/") && !StrView(url.path()).endsWith("/");
        }

        /// Ends a request for which we do not need the data of the reply
        bool end(int status) {
            request.stop();
            // 207 is used if only a part of a directory could be processed
            bool result = status>=200 && status<300 && status!=207;
            if (!result) HttpLogger.log(Info, "HttpWebDAVClient: status %d", status);
            return result;
        }

        bool processCopy(TinyMethodID method, const char* from, const char* to, bool overwrite) {
            Str destination(root);
            destination += base.c_str();
            addEncodedPath(destination, to);
            bool is_directory = false;
            while (start(from, is_directory)) {
                request.header().put("Destination", destination.c_str());
                request.header().put("Overwrite", overwrite ? "T" : "F");
                if (!isDirectoryRedirect(send(method))) return end(last_status);
                is_directory = true;
            }
            return false;
        }

        bool processList(const char* path, const char* depth, Listing &listing) {
            addPath(listing.path, path);
            listing.full_path = base.c_str();
            listing.full_path.urlDecode();
            listing.full_path += listing.path.c_str();
            bool is_directory = !listing.is_info;
            while (true) {
                if (!start(path, is_directory)) return false;
                request.header().put("Depth", depth);
                send(T_PROPFIND, "application/xml; charset=utf-8", "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                    "<D:propfind xmlns:D=\"DAV:\"><D:prop><D:resourcetype/><D:getcontentlength/><D:getcontenttype/>"
                    "<D:getlastmodified/></D:prop></D:propfind>");
                if (!isDirectoryRedirect(last_status)) break;
                is_directory = true;
            }
            if (last_status!=207) {
                request.stop();
                return false;
            }
            HttpWebDAVParser parser(processEntry, &listing);
            Vector<uint8_t> buffer(0);
            buffer.resize(BufferSize);
            is_listing = true;
            int len;
            while ((len = request.readBody(buffer.data(), buffer.size()))>0) {
                parser.write(buffer.data(), len);
            }
            is_listing = false;
            request.stop();
            bool result = request.isBodyComplete() && parser.isComplete();
            if (!result) HttpLogger.log(Error, "HttpWebDAVClient: the list is not complete");
            return result;
        }

        /// Determines the path and name from the url which was provided by the server
        static void processEntry(HttpWebDAVEntry &entry, void* ref) {
            Listing &listing = *static_cast<Listing*>(ref);
            Url href(entry.path.c_str()); // with or without host
            Str full(href.path());
            while (full.endsWith("/")) full.setLength(full.length()-1);
            // a / in the name is encoded
            const char* slash = strrchr(full.c_str(), '/');
            Str name(slash==nullptr ? "" : slash+1);
            name.urlDecode();
            full.urlDecode();
            bool is_self = strcmp(full.c_str(), listing.full_path.c_str())==0;
            if (is_self!=listing.is_info) {
                // the list starts with the directory itself
                if (!listing.is_info) return;
                HttpLogger.log(Info, "HttpWebDAVClient: unexpected path %s", full.c_str());
            }
            entry.name = name.c_str();
            entry.path = listing.path.c_str();
            if (!listing.is_info) {
                // the name might be used for a local file: so it must not refer to a different directory
                if (!isValidName(name)) {
                    HttpLogger.log(Warning, "HttpWebDAVClient: invalid name ignored: %s", name.c_str());
                    return;
                }
                entry.path += "/";
                entry.path += name.c_str();
            } else if (entry.path.isEmpty()) {
                entry.path = "/";
            }
            listing.count++;
            listing.callback(entry, listing.ref);
        }

        static bool isValidName(Str &name) {
            const char* str = name.c_str();
            return !name.isEmpty() && strlen(str)==(size_t)name.length() && strpbrk(str, "/\\")==nullptr
                && strcmp(str, ".")!=0 && strcmp(str, "..")!=0;
        }
};

}
