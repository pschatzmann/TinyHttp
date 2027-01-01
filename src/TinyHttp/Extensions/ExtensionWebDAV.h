#pragma once

#include <time.h>
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Extensions/ExtensionSDBase.h"
#include "TinyHttp/Server/HttpStreamUtils.h"
#include "TinyHttp/Server/HttpRandom.h"
#include "TinyHttp/Server/HttpServer.h"
#include "TinyHttp/Utils/MimeResolver.h"

namespace tinyhttp {

/**
 * @brief Extension which provides the files of a SD card via WebDAV, so that you can use them like a network
 * drive: e.g. with the url http://192.168.1.10/dav
 *
 * By default the access is read only: call setWritable() to allow changes and setLogin() to protect the files.
 *
 * The files are sent and received in small pieces by the loop of the server, so that it can process other requests
 * at the same time. To copy or delete a directory is a single step which blocks the server. An upload replaces the
 * file directly: if it is interrupted, the incomplete file is deleted.
 */
class ExtensionWebDAV : public ExtensionSDBase {
    public:
        /// Defines the url (without any special characters) and the directory on the SD card
        ExtensionWebDAV(const char* url="/dav", const char* directory="/", int cspin=-1) : ExtensionSDBase(cspin) {
            HttpLogger.log(Info, "ExtensionWebDAV %s", url);
            setPath(prefix, url);
            setPath(root, directory);
            Str pattern(prefix);
            setupHandler(handler_root, pattern.isEmpty() ? "/" : pattern.c_str());
            pattern += "/*";
            setupHandler(handler_files, pattern.c_str());
        }

        ExtensionWebDAV(const ExtensionWebDAV&) = delete;
        ExtensionWebDAV& operator=(const ExtensionWebDAV&) = delete;

        ~ExtensionWebDAV() {
            // the server must not use us any more
            unregister();
            while (!transfers.empty()) {
                delete transfers.back();
                transfers.pop_back();
            }
            while (!uploads.empty()) {
                removeIncomplete(*uploads.back());
                delete uploads.back();
                uploads.pop_back();
            }
        }

        /// Allows to create, change and delete files: the default is false
        void setWritable(bool flag) {
            is_writable = flag;
        }

        /// Defines the user and password: by default there is no login. Without https they can be read by others in
        /// the same network
        void setLogin(const char* newUser, const char* newPassword) {
            user = newUser;
            password = newPassword;
        }

        void open(HttpServer *server) override {
            setupSD();
            server->addHandler(&handler_root);
            server->addHandler(&handler_files);
        }

    protected:
        /**
         * @brief File which is just sent to a client
         */
        struct Transfer {
            File file;
            HttpConnection client;
            Str name;
            uint32_t open = 0; // remaining bytes
            ~Transfer() {
                file.close();
                client.stop();
            }
        };

        /**
         * @brief File which is just received from a client. If there was an error we only read the data, because most
         * clients do not expect the reply before they have sent everything
         */
        struct Upload {
            enum ChunkState {Size, Data, DataEnd, Trailer};
            File file;
            HttpConnection client;
            Str name;
            bool is_file_open = false;
            int status = 201;
            const char* message = "Created";
            unsigned long last_receive = 0;
            bool is_done = false;
            bool is_chunked = false;
            uint32_t open = 0; // remaining bytes of the file or chunk
            ChunkState chunk_state = Size;
            bool is_size_valid = false; // the actual line has at least one digit
            bool is_size_end = false;   // we ignore the extension after the size
            bool is_line_empty = true;  // actual line of the trailer
            ~Upload() {
                if (is_file_open) file.close();
                client.stop();
            }
            void setStatus(int newStatus, const char* newMessage) {
                status = newStatus;
                message = newMessage;
            }
        };

        /**
         * @brief Lock of a file or directory (incl. its content)
         */
        struct Lock {
            Str name;
            Str token;
            bool is_shared = false;
            unsigned long start = 0;
            unsigned long duration = 0; // in seconds
            bool isExpired() {
                return (millis()-start)/1000 >= duration;
            }
        };

        static const int BufferSize = 1024;
        // maximum time in ms which is used for each file before we process the other requests
        static const unsigned long MaxTransferTime = 20;
        static const long MaxIgnoredBody = 8192;
        static const unsigned long UploadTimeout = 10000;
        static const int MaxLocks = 20;
        static const unsigned long MaxLockTime = 600;
        static const int MaxDirectoryDepth = 16;

        Str prefix; // url without / at the end
        Str root;   // directory without / at the end
        HttpRequestHandlerLine handler_root{1};
        HttpRequestHandlerLine handler_files{1};
        List<Transfer*> transfers;
        List<Upload*> uploads;
        List<Lock> locks;
        bool is_writable = false;
        Str user;
        Str password;
        Vector<uint8_t> buffer{0};
        MimeResolver mime_resolver;

        static void setPath(Str &result, const char* path) {
            result = path==nullptr ? "" : path;
            while (result.endsWith("/")) result.setLength(result.length()-1);
        }

        void setupHandler(HttpRequestHandlerLine &hl, const char* path) {
            hl.setPath(path);
            hl.method = T_ANY;
            hl.context[0] = this;
            hl.fn = [](HttpServer *server, const char* requestPath, HttpRequestHandlerLine *hl) {
                static_cast<ExtensionWebDAV*>(hl->context[0])->process(*server, requestPath);
            };
        }

        void process(HttpServer &server, const char* request_path) {
            TinyMethodID method = server.requestHeader().method();
            HttpReplyHeader &reply = server.replyHeader();
            if (method==T_PUT && is_writable) {
                processPut(server, request_path);
                return;
            }
            Str body;
            readBody(server, body);
            if (method==T_OPTIONS) {
                reply.put("DAV", is_writable ? "1, 2" : "1");
                reply.put("MS-Author-Via", "DAV");
                reply.put("Allow", allowedMethods());
                server.reply(200, "OK");
                return;
            }
            if (!user.isEmpty() && !server.requireLogin(user.c_str(), password.c_str())) return;

            bool is_read = method==T_GET || method==T_HEAD || method==T_PROPFIND;
            bool is_change = method==T_DELETE || method==T_MKCOL || method==T_COPY || method==T_MOVE
                || method==T_PROPPATCH || method==T_LOCK || method==T_UNLOCK;
            if (!is_read && !(is_change && is_writable)) {
                reply.put("Allow", allowedMethods());
                server.reply(405, "Method Not Allowed");
                return;
            }
            Str path; // relative to our url and directory
            if (!getPath(request_path, path)) {
                server.replyNotFound();
                return;
            }
            Str name = fileName(path);
            bool exists = isFile(path, name);
            if (is_change && !isConditionValid(server)) {
                server.reply(412, "Precondition Failed");
                return;
            }
            switch (method) {
                case T_MKCOL:
                    processMkcol(server, name, exists, !body.isEmpty());
                    return;
                case T_LOCK:
                    processLock(server, path, name, exists, body);
                    return;
                case T_UNLOCK:
                    processUnlock(server, name);
                    return;
                default:
                    break;
            }
            if (!exists) {
                server.replyNotFound();
                return;
            }
            switch (method) {
                case T_DELETE:
                    processDelete(server, path, name);
                    break;
                case T_COPY:
                case T_MOVE:
                    processCopy(server, path, name, method==T_MOVE);
                    break;
                case T_PROPPATCH:
                    processPropPatch(server, path, name);
                    break;
                default:
                    processRead(server, path, name, method);
                    break;
            }
        }

        void processRead(HttpServer &server, Str &path, Str &name, TinyMethodID method) {
            File file = SD.open(name.c_str());
            if (!file) {
                // e.g. no SD card or too many open files
                HttpLogger.log(Error, "ExtensionWebDAV: could not open %s", name.c_str());
                server.reply(503, "Service Unavailable");
                return;
            }
            bool is_directory = file.isDirectory();
            if (method==T_PROPFIND) {
                replyProperties(server, path, name, file);
                file.close();
            } else if (is_directory) {
                file.close();
                server.replyHeader().put("Allow", "OPTIONS, PROPFIND");
                server.reply(405, "Method Not Allowed");
            } else if (isUploading(name)) {
                file.close();
                server.reply(423, "Locked");
            } else {
                replyFile(server, name, file, method==T_HEAD);
            }
        }

        const char* allowedMethods() {
            return is_writable ? "OPTIONS, GET, HEAD, PROPFIND, PROPPATCH, PUT, DELETE, MKCOL, COPY, MOVE, LOCK, UNLOCK"
                : "OPTIONS, GET, HEAD, PROPFIND";
        }

        /// The body must be read: otherwise the client might not receive our reply. We only provide the beginning
        void readBody(HttpServer &server, Str &body) {
            long open = server.contentLength();
            if (open>MaxIgnoredBody) open = MaxIgnoredBody;
            char data[64];
            while (open>0 && waitForData(server.client(), 1000)) {
                int len = server.client().read((uint8_t*)data, open<(long)sizeof(data) ? open : sizeof(data));
                if (len<=0) break;
                if (body.length()<BufferSize) body.add(data, len);
                open -= len;
            }
        }

        /// Determines the path of the file relative to our url: it is empty or starts with a /
        bool getPath(const char* request_path, Str &path) {
            // a # is never sent: if the client forgot to encode it, we would use the wrong file
            if (strchr(request_path, '#')!=nullptr) return false;
            Str decoded;
            decoded.add(request_path, strcspn(request_path, "?"));
            decoded.urlDecode();
            // do not leave the directory; a 0 would hide the rest of the name
            if (strlen(decoded.c_str())!=(size_t)decoded.length() || hasParentDir(decoded.c_str())) {
                HttpLogger.log(Error, "invalid path: %s", request_path);
                return false;
            }
            while (decoded.endsWith("/")) decoded.setLength(decoded.length()-1);
            int prefix_len = prefix.length();
            if (decoded.length()<prefix_len || (prefix_len>0 && strncmp(decoded.c_str(), prefix.c_str(), prefix_len)!=0)) return false;
            if (decoded.length()>prefix_len && decoded.c_str()[prefix_len]!='/') return false;
            path = decoded.c_str()+prefix.length();
            return true;
        }

        Str fileName(Str &path) {
            Str result(root);
            result += path.c_str();
            if (result.isEmpty()) result = "/";
            return result;
        }

        /// The directory which we provide always exists: some libraries do not support this request for the root
        bool isFile(Str &path, Str &name) {
            return path.isEmpty() || SD.exists(name.c_str());
        }

        static bool isDirectory(Str &name) {
            File file = SD.open(name.c_str());
            bool result = file && file.isDirectory();
            if (file) file.close();
            return result;
        }

        /// Checks if the directory which contains the file exists
        static bool hasDirectory(Str &name) {
            const char* slash = strrchr(name.c_str(), '/');
            if (slash==nullptr || slash==name.c_str()) return true;
            Str directory;
            directory.add(name.c_str(), slash-name.c_str());
            return SD.exists(directory.c_str()) && isDirectory(directory);
        }

        /// The names on a SD card are usually not case sensitive: we do not know the rules for special characters, so
        /// we treat them as identical
        static bool isSameStart(const char* a, const char* b, int len) {
            for (int j=0;j<len;j++) {
                unsigned char c1 = a[j], c2 = b[j];
                if (c1>=0x80 && c2>=0x80) continue;
                if (tolower(c1)!=tolower(c2)) return false;
            }
            return true;
        }

        static bool isSameName(Str &a, Str &b) {
            return a.length()==b.length() && isSameStart(a.c_str(), b.c_str(), a.length());
        }

        /// Checks if the name is the indicated directory or if it is inside of it
        static bool isInside(Str &name, Str &directory) {
            int len = directory.length();
            if (len==1 && directory.c_str()[0]=='/') return true;
            return name.length()>=len && isSameStart(name.c_str(), directory.c_str(), len)
                && (name.length()==len || name.c_str()[len]=='/');
        }

        // ---- changes

        bool isUploading(Str &name) {
            for (auto it = uploads.begin(); it != uploads.end(); ++it) {
                if ((*it)->is_file_open && isInside((*it)->name, name)) return true;
            }
            return false;
        }

        /// Checks if the file (or any file in the directory) is just sent or received
        bool isBusy(Str &name) {
            for (auto it = transfers.begin(); it != transfers.end(); ++it) {
                if (isInside((*it)->name, name)) return true;
            }
            return isUploading(name);
        }

        /// Checks if the file can not be changed by the actual request
        bool isLocked(HttpServer &server, Str &name) {
            if (isBusy(name)) return true;
            removeExpiredLocks();
            const char* tokens = server.requestHeader().get("If");
            bool is_covered = false, is_confirmed = false;
            for (auto it = locks.begin(); it != locks.end(); ++it) {
                Lock &lock = *it;
                bool has_token = hasToken(tokens, lock);
                if (isInside(name, lock.name)) {
                    // one of multiple shared locks is sufficient
                    is_covered = true;
                    if (has_token) is_confirmed = true;
                } else if (isInside(lock.name, name) && !has_token) {
                    return true;
                }
            }
            return is_covered && !is_confirmed;
        }

        /// Checks if the header line contains the token of the lock
        static bool hasToken(const char* header, Lock &lock) {
            if (header==nullptr) return false;
            Str token("<");
            token += lock.token.c_str();
            token += ">";
            return strstr(header, token.c_str())!=nullptr;
        }

        /// Returns false if the client refers to a lock which does not exist (any more): then the file might have been
        /// changed by others
        bool isConditionValid(HttpServer &server) {
            const char* tokens = server.requestHeader().get("If");
            // a condition which starts with Not is fulfilled if there is no such lock
            if (tokens==nullptr || strstr(tokens, "(<")==nullptr || strstr(tokens, "(Not <")!=nullptr) return true;
            removeExpiredLocks();
            for (auto it = locks.begin(); it != locks.end(); ++it) {
                if (hasToken(tokens, *it)) return true;
            }
            return false;
        }

        void removeExpiredLocks() {
            for (int pos=(int)locks.size()-1; pos>=0; pos--) {
                if (locks[pos].isExpired()) locks.erase(locks.begin()+pos);
            }
        }

        /// The locks end together with the files
        void removeLocks(Str &name) {
            for (int pos=(int)locks.size()-1; pos>=0; pos--) {
                if (isInside(locks[pos].name, name)) locks.erase(locks.begin()+pos);
            }
        }

        void processMkcol(HttpServer &server, Str &name, bool exists, bool has_body) {
            if (has_body) {
                server.reply(415, "Unsupported Media Type");
            } else if (exists) {
                server.reply(405, "Method Not Allowed");
            } else if (!hasDirectory(name)) {
                server.reply(409, "Conflict");
            } else if (isLocked(server, name)) {
                server.reply(423, "Locked");
            } else if (SD.mkdir(name.c_str())) {
                server.reply(201, "Created");
            } else {
                server.reply(507, "Insufficient Storage");
            }
        }

        void processDelete(HttpServer &server, Str &path, Str &name) {
            if (path.isEmpty()) {
                server.reply(403, "Forbidden");
            } else if (isLocked(server, name)) {
                server.reply(423, "Locked");
            } else if (removeAll(name)) {
                removeLocks(name);
                server.reply(204, "No Content");
            } else {
                server.reply(500, "Internal Server Error");
            }
        }

        /// Deletes a file or a directory with its content
        static bool removeAll(Str &name, int depth=0) {
            if (!isDirectory(name)) return SD.remove(name.c_str());
            if (depth>=MaxDirectoryDepth) return false;
            while (true) {
                // we start again after each change, because the directory must not be changed while it is open
                File directory = SD.open(name.c_str());
                if (!directory) return false;
                File entry = directory.openNextFile();
                Str entry_name(name);
                bool is_found = entry;
                if (is_found) {
                    addName(entry_name, entry);
                    entry.close();
                }
                directory.close();
                if (!is_found) break;
                if (!removeAll(entry_name, depth+1)) return false;
                yield();
            }
            return SD.rmdir(name.c_str());
        }

        /// Adds the name of a directory entry: some platforms provide the full path
        static void addName(Str &directory, File &entry) {
            const char* name = entry.name();
            const char* slash = strrchr(name, '/');
            if (!directory.endsWith("/")) directory += "/";
            directory += slash!=nullptr ? slash+1 : name;
        }

        void processCopy(HttpServer &server, Str &path, Str &name, bool is_move) {
            HttpRequestHeader &request = server.requestHeader();
            const char* destination = request.get("Destination");
            if (destination==nullptr) {
                server.reply(400, "Bad Request");
                return;
            }
            // the header line might have been cut off
            if ((int)strlen(destination)+(int)sizeof("Destination:")>=request.maxLineLength()-2) {
                server.reply(414, "URI Too Long");
                return;
            }
            Url url(destination);
            Str to_path;
            if (!isSameHost(url, request.get(HOST_C)) || !getPath(url.path(), to_path)) {
                server.reply(502, "Bad Gateway");
                return;
            }
            Str to_name = fileName(to_path);
            bool is_same = isSameName(name, to_name);
            bool is_rename = is_same && is_move && strcmp(name.c_str(), to_name.c_str())!=0;
            if (path.isEmpty() || to_path.isEmpty() || (is_same && !is_rename)
            || (!is_same && (isInside(name, to_name) || isInside(to_name, name)))) {
                server.reply(403, "Forbidden");
                return;
            }
            if (!hasDirectory(to_name)) {
                server.reply(409, "Conflict");
                return;
            }
            const char* overwrite = request.get("Overwrite");
            bool exists = !is_same && SD.exists(to_name.c_str());
            if (exists && overwrite!=nullptr && (*overwrite=='F' || *overwrite=='f')) {
                server.reply(412, "Precondition Failed");
                return;
            }
            if (is_move ? isLocked(server, name) : isUploading(name)) {
                server.reply(423, "Locked");
                return;
            }
            if (isLocked(server, to_name)) {
                server.reply(423, "Locked");
                return;
            }
            if (is_rename) {
                // e.g. only upper and lower case is different: we must not delete the target because it might be the
                // same file
                if (renameFile(SD, name.c_str(), to_name.c_str(), 0)) {
                    removeLocks(name);
                    server.reply(201, "Created");
                } else {
                    server.reply(403, "Forbidden");
                }
                return;
            }
            if (exists && !removeAll(to_name)) {
                server.reply(500, "Internal Server Error");
                return;
            }
            bool is_ok = is_move && renameFile(SD, name.c_str(), to_name.c_str(), 0);
            if (!is_ok) {
                const char* depth = request.get("Depth");
                bool is_deep = is_move || depth==nullptr || strcmp(depth, "0")!=0;
                if (!copyAll(name, to_name, is_deep)) {
                    if (SD.exists(to_name.c_str())) removeAll(to_name);
                    server.reply(507, "Insufficient Storage");
                    return;
                }
                if (is_move && !removeAll(name)) {
                    server.reply(500, "Internal Server Error");
                    return;
                }
            }
            if (is_move) removeLocks(name);
            if (exists) {
                server.reply(204, "No Content");
            } else {
                server.reply(201, "Created");
            }
        }

        /// Compares the host without the port: a relative url has no host
        static bool isSameHost(Url &url, const char* host) {
            if (*url.host()==0 || host==nullptr) return true;
            int len = strlen(url.host());
            if (*host=='[') host++; // IPv6
            return strncasecmp(url.host(), host, len)==0 && (host[len]==0 || host[len]==':' || host[len]==']');
        }

        /// Renaming is not supported by all SD libraries
        template <class FS>
        static auto renameFile(FS &fs, const char* from, const char* to, int) -> decltype((bool)fs.rename(from, to)) {
            return fs.rename(from, to);
        }
        template <class FS>
        static bool renameFile(FS &fs, const char* from, const char* to, long) {
            return false;
        }

        /// Copies a file or a directory with its content
        static bool copyAll(Str &from, Str &to, bool is_deep, int depth=0) {
            if (!isDirectory(from)) return copyFile(from, to);
            if (depth>=MaxDirectoryDepth || !SD.mkdir(to.c_str())) return false;
            if (!is_deep) return true;
            File directory = SD.open(from.c_str());
            if (!directory) return false;
            bool is_ok = true;
            while (is_ok) {
                File entry = directory.openNextFile();
                if (!entry) break;
                Str entry_from(from);
                Str entry_to(to);
                addName(entry_from, entry);
                addName(entry_to, entry);
                entry.close();
                is_ok = copyAll(entry_from, entry_to, true, depth+1);
            }
            directory.close();
            return is_ok;
        }

        static bool copyFile(Str &from, Str &to) {
            File in = SD.open(from.c_str());
            if (!in) return false;
            File out = SD.open(to.c_str(), FILE_WRITE);
            if (!out) {
                in.close();
                return false;
            }
            uint8_t data[256];
            uint32_t open = in.size();
            bool is_ok = true;
            while (is_ok && open>0) {
                int len = in.read(data, open<sizeof(data) ? open : sizeof(data));
                is_ok = len>0 && out.write(data, len)==(size_t)len;
                if (is_ok) open -= len;
                yield();
            }
            in.close();
            out.close();
            return is_ok;
        }

        /// It is not possible to change any properties: the modification time is defined by the SD library
        void processPropPatch(HttpServer &server, Str &path, Str &name) {
            if (isLocked(server, name)) {
                server.reply(423, "Locked");
                return;
            }
            Str xml("<?xml version=\"1.0\" encoding=\"utf-8\"?><D:multistatus xmlns:D=\"DAV:\"><D:response><D:href>");
            xml += prefix.c_str();
            Url::addEncoded(xml, path.c_str());
            xml += "</D:href><D:propstat><D:prop/><D:status>HTTP/1.1 403 Forbidden</D:status></D:propstat></D:response></D:multistatus>";
            server.reply(xmlMime(), xml.c_str(), 207, "Multi-Status");
        }

        // ---- locks

        void processLock(HttpServer &server, Str &path, Str &name, bool exists, Str &body) {
            removeExpiredLocks();
            unsigned long duration = MaxLockTime;
            const char* timeout = server.requestHeader().get("Timeout");
            if (timeout!=nullptr && strncasecmp(timeout, "Second-", 7)==0) {
                unsigned long seconds = strtoul(timeout+7, nullptr, 10);
                if (seconds>0 && seconds<duration) duration = seconds;
            }
            if (body.isEmpty()) {
                // extend an existing lock
                const char* tokens = server.requestHeader().get("If");
                for (auto it = locks.begin(); it != locks.end(); ++it) {
                    Lock &lock = *it;
                    if (isInside(name, lock.name) && hasToken(tokens, lock)) {
                        lock.start = millis();
                        lock.duration = duration;
                        replyLock(server, lock, 200, "OK");
                        return;
                    }
                }
                server.reply(412, "Precondition Failed");
                return;
            }
            Lock lock;
            lock.name = name;
            lock.is_shared = strstr(body.c_str(), ":shared")!=nullptr || strstr(body.c_str(), "<shared")!=nullptr;
            for (auto it = locks.begin(); it != locks.end(); ++it) {
                if ((isInside(name, (*it).name) || isInside((*it).name, name)) && !(lock.is_shared && (*it).is_shared)) {
                    server.reply(423, "Locked");
                    return;
                }
            }
            if ((int)locks.size()>=MaxLocks) {
                server.reply(503, "Service Unavailable");
                return;
            }
            if (!exists) {
                // the name is reserved with an empty file
                if (!hasDirectory(name)) {
                    server.reply(409, "Conflict");
                    return;
                }
                File file = SD.open(name.c_str(), FILE_WRITE);
                if (!file) {
                    server.reply(507, "Insufficient Storage");
                    return;
                }
                file.close();
            }
            uint32_t id[4];
            for (int j=0;j<4;j++) id[j] = HttpRandom::value();
            char token[60];
            snprintf(token, sizeof(token), "opaquelocktoken:%08lx-%04lx-4%03lx-a%03lx-%04lx%08lx", (unsigned long)id[0],
                (unsigned long)(id[1]>>16), (unsigned long)(id[1] & 0xFFF), (unsigned long)(id[2]>>20),
                (unsigned long)(id[2] & 0xFFFF), (unsigned long)id[3]);
            lock.token = (const char*)token;
            lock.start = millis();
            lock.duration = duration;
            locks.push_back(lock);
            Str header("<");
            header += (const char*)token;
            header += ">";
            server.replyHeader().put("Lock-Token", header.c_str());
            replyLock(server, lock, exists ? 200 : 201, exists ? "OK" : "Created");
        }

        void replyLock(HttpServer &server, Lock &lock, int status, const char* msg) {
            Str xml("<?xml version=\"1.0\" encoding=\"utf-8\"?><D:prop xmlns:D=\"DAV:\"><D:lockdiscovery>");
            addLock(xml, lock);
            xml += "</D:lockdiscovery></D:prop>";
            server.reply(xmlMime(), xml.c_str(), status, msg);
        }

        void addLock(Str &xml, Lock &lock) {
            xml += "<D:activelock><D:locktype><D:write/></D:locktype><D:lockscope>";
            xml += lock.is_shared ? "<D:shared/>" : "<D:exclusive/>";
            xml += "</D:lockscope><D:depth>infinity</D:depth><D:timeout>Second-";
            char number[12];
            snprintf(number, sizeof(number), "%lu", lock.duration-(millis()-lock.start)/1000);
            xml += (const char*)number;
            xml += "</D:timeout><D:locktoken><D:href>";
            xml += lock.token.c_str();
            xml += "</D:href></D:locktoken><D:lockroot><D:href>";
            xml += prefix.c_str();
            Url::addEncoded(xml, lock.name.c_str()+root.length());
            xml += "</D:href></D:lockroot></D:activelock>";
        }

        void processUnlock(HttpServer &server, Str &name) {
            const char* token = server.requestHeader().get("Lock-Token");
            removeExpiredLocks();
            for (int pos=0; pos<(int)locks.size(); pos++) {
                Lock &lock = locks[pos];
                if (isInside(name, lock.name) && hasToken(token, lock)) {
                    locks.erase(locks.begin()+pos);
                    server.reply(204, "No Content");
                    return;
                }
            }
            server.reply(409, "Conflict");
        }

        // ---- upload

        void processPut(HttpServer &server, const char* request_path) {
            HttpRequestHeader &request = server.requestHeader();
            Upload *upload = new Upload();
            upload->client = server.connection();
            upload->is_chunked = request.isChunked();
            upload->last_receive = millis();
            const char* length = request.get(CONTENT_LENGTH);
            upload->open = upload->is_chunked || length==nullptr ? 0 : strtoul(length, nullptr, 10);
            upload->is_done = !upload->is_chunked && upload->open==0;

            Str path;
            if (!user.isEmpty() && !server.isLoginValid(user.c_str(), password.c_str())) {
                upload->setStatus(401, "Unauthorized");
            } else if (!upload->is_chunked && length==nullptr) {
                upload->setStatus(411, "Length Required");
            } else if (request.get("Content-Range")!=nullptr) {
                upload->setStatus(400, "Bad Request");
            } else if (!getPath(request_path, path)) {
                upload->setStatus(404, "Not Found");
            } else {
                openUpload(server, *upload, path);
            }

            // the client waits for our confirmation before it sends the data
            if (HttpHeader::listContains(request.get("Expect"), "100-continue")) {
                if (upload->is_file_open) {
                    upload->client.client().print("HTTP/1.1 100 Continue\r\n\r\n");
                } else {
                    upload->is_done = true;
                }
            }
#if defined(HOST) || defined(IS_DESKTOP)
            // on the desktop available() waits for the data
            upload->client.setTimeout(1);
#endif
            uploads.push_back(upload);
        }

        void openUpload(HttpServer &server, Upload &upload, Str &path) {
            upload.name = fileName(path);
            bool exists = isFile(path, upload.name);
            const char* none_match = server.requestHeader().get("If-None-Match");
            if (exists && isDirectory(upload.name)) {
                upload.setStatus(405, "Method Not Allowed");
            } else if (!hasDirectory(upload.name)) {
                upload.setStatus(409, "Conflict");
            } else if ((exists && none_match!=nullptr && strcmp(none_match, "*")==0) || !isConditionValid(server)) {
                upload.setStatus(412, "Precondition Failed");
            } else if (isLocked(server, upload.name)) {
                upload.setStatus(423, "Locked");
            } else {
                // some libraries would add the data at the end of an existing file
                if (exists) {
                    SD.remove(upload.name.c_str());
                    upload.setStatus(204, "No Content");
                }
                upload.file = SD.open(upload.name.c_str(), FILE_WRITE);
                upload.is_file_open = upload.file;
                if (!upload.is_file_open) upload.setStatus(507, "Insufficient Storage");
            }
        }

        /// Receives the next data: returns false at the end
        bool receive(Upload &upload) {
            unsigned long start = millis();
            Client &client = upload.client.client();
            while (!upload.is_done && millis()-start<MaxTransferTime) {
                int len = client.available();
                if (len>0) {
                    if (len>BufferSize) len = BufferSize;
                    len = client.read(buffer.data(), len);
                }
                if (len<=0) {
                    if (client.connected() && millis()-upload.last_receive<UploadTimeout) return true;
                    HttpLogger.log(Warning, "ExtensionWebDAV: the upload was interrupted");
                    removeIncomplete(upload);
                    return false;
                }
                upload.last_receive = millis();
                processData(upload, buffer.data(), len);
            }
            if (!upload.is_done) return true;
            if (upload.is_file_open) {
                upload.file.close();
                upload.is_file_open = false;
            }
            HttpReplyHeader reply;
            reply.setValues(upload.status, upload.message);
            if (upload.status==401) HttpServer::putLoginRequest(reply, "TinyHttp");
            reply.put(CONTENT_LENGTH, 0);
            reply.put(CONNECTION, CON_CLOSE);
            reply.write(client);
            return false;
        }

        void processData(Upload &upload, const uint8_t* data, int len) {
            while (len>0 && !upload.is_done) {
                if (!upload.is_chunked || upload.chunk_state==Upload::Data) {
                    int count = upload.open<(uint32_t)len ? upload.open : len;
                    if (upload.is_file_open && upload.file.write(data, count)!=(size_t)count) {
                        HttpLogger.log(Error, "ExtensionWebDAV: could not write the file");
                        removeIncomplete(upload);
                        upload.setStatus(507, "Insufficient Storage");
                    }
                    data += count;
                    len -= count;
                    upload.open -= count;
                    if (upload.open==0) {
                        if (upload.is_chunked) upload.chunk_state = Upload::DataEnd;
                        else upload.is_done = true;
                    }
                } else {
                    processChunkHeader(upload, *data++);
                    len--;
                }
            }
        }

        /// Processes the characters between the data of a chunked upload
        void processChunkHeader(Upload &upload, char c) {
            switch (upload.chunk_state) {
                case Upload::Size: {
                    int digit = c>='0' && c<='9' ? c-'0' : c>='a' && c<='f' ? c-'a'+10 : c>='A' && c<='F' ? c-'A'+10 : -1;
                    if (c=='\n') {
                        if (!upload.is_size_valid) {
                            invalidChunk(upload);
                            return;
                        }
                        upload.chunk_state = upload.open==0 ? Upload::Trailer : Upload::Data;
                        upload.is_line_empty = true;
                        upload.is_size_valid = false;
                        upload.is_size_end = false;
                    } else if (upload.is_size_end) {
                        return;
                    } else if (digit>=0) {
                        if (upload.open>0x0FFFFFFFUL) {
                            invalidChunk(upload);
                            return;
                        }
                        upload.open = upload.open<<4 | digit;
                        upload.is_size_valid = true;
                    } else if (c==';' || c=='\r' || c==' ' || c=='\t') {
                        upload.is_size_end = true;
                    } else {
                        invalidChunk(upload);
                    }
                    break;
                }
                case Upload::DataEnd:
                    if (c=='\n') upload.chunk_state = Upload::Size;
                    else if (c!='\r') invalidChunk(upload);
                    break;
                case Upload::Trailer:
                    // the request ends with an empty line
                    if (c=='\n') {
                        if (upload.is_line_empty) upload.is_done = true;
                        upload.is_line_empty = true;
                    } else if (c!='\r') {
                        upload.is_line_empty = false;
                    }
                    break;
                default:
                    break;
            }
        }

        void invalidChunk(Upload &upload) {
            removeIncomplete(upload);
            upload.setStatus(400, "Bad Request");
            upload.is_done = true;
        }

        void removeIncomplete(Upload &upload) {
            if (!upload.is_file_open) return;
            upload.file.close();
            upload.is_file_open = false;
            SD.remove(upload.name.c_str());
        }

        // ---- directory

        static const char* xmlMime() {
            return "application/xml; charset=utf-8";
        }

        void replyProperties(HttpServer &server, Str &path, Str &name, File &file) {
            const char* depth = server.requestHeader().get("Depth");
            bool is_directory = file.isDirectory();
            bool is_list = depth!=nullptr && strcmp(depth, "1")==0;
            if (is_directory && !is_list && (depth==nullptr || strcmp(depth, "0")!=0)) {
                // all levels (which is the default) might be too much for a microcontroller
                server.reply(xmlMime(), "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                    "<D:error xmlns:D=\"DAV:\"><D:propfind-finite-depth/></D:error>", 403, "Forbidden");
                return;
            }
            server.replyChunked(xmlMime(), 207, "Multi-Status");
            // small packets are slow: so we collect the entries and send each chunk with a single write
            Str chunk(BufferSize + 768);
            chunk = chunkStart();
            chunk += "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:multistatus xmlns:D=\"DAV:\">";
            Str href(prefix);
            Url::addEncoded(href, path.c_str());
            removeExpiredLocks();
            addProperties(chunk, href, name, file);
            if (is_directory && is_list) {
                while (server.client().connected()) {
                    File entry = file.openNextFile();
                    if (!entry) break;
                    Str entry_name(name);
                    addName(entry_name, entry);
                    Str entry_href(href);
                    entry_href += "/";
                    Url::addEncoded(entry_href, strrchr(entry_name.c_str(), '/')+1);
                    addProperties(chunk, entry_href, entry_name, entry);
                    entry.close();
                    if (chunk.length()>=BufferSize) {
                        if (!writeChunk(server.client(), chunk, "\r\n")) {
                            server.endClient();
                            return;
                        }
                        chunk = chunkStart();
                    }
                }
            }
            chunk += "</D:multistatus>";
            writeChunk(server.client(), chunk, "\r\n0\r\n\r\n");
            server.endClient();
        }

        /// Place for the size of the chunk: it is known only when the chunk is complete
        static const char* chunkStart() {
            return "0000\r\n";
        }

        /// Sends the chunk which was started with chunkStart()
        static bool writeChunk(Client &client, Str &chunk, const char* end) {
            char size[5];
            snprintf(size, sizeof(size), "%04X", (unsigned)(chunk.length()-strlen(chunkStart())) & 0xFFFF);
            memcpy((char*)chunk.c_str(), size, 4);
            chunk += end;
            return writeAll(client, (const uint8_t*)chunk.c_str(), chunk.length())==(size_t)chunk.length();
        }

        /// Adds the entry for the file or directory
        void addProperties(Str &xml, Str &href, Str &name, File &file) {
            xml += "<D:response><D:href>";
            xml += href.c_str();
            // the url of a directory ends with a /
            if (file.isDirectory()) xml += "/";
            xml += "</D:href><D:propstat><D:prop>";
            if (file.isDirectory()) {
                xml += "<D:resourcetype><D:collection/></D:resourcetype>";
            } else {
                char size[12];
                snprintf(size, sizeof(size), "%lu", (unsigned long)file.size());
                xml += "<D:resourcetype/><D:getcontentlength>";
                xml += (const char*)size;
                xml += "</D:getcontentlength><D:getcontenttype>";
                xml += getMime(href.c_str());
                xml += "</D:getcontenttype>";
            }
            char date[32];
            if (getLastModified(file, date, sizeof(date), 0)) {
                xml += "<D:getlastmodified>";
                xml += (const char*)date;
                xml += "</D:getlastmodified>";
            }
            if (is_writable) {
                xml += "<D:supportedlock>"
                    "<D:lockentry><D:lockscope><D:exclusive/></D:lockscope><D:locktype><D:write/></D:locktype></D:lockentry>"
                    "<D:lockentry><D:lockscope><D:shared/></D:lockscope><D:locktype><D:write/></D:locktype></D:lockentry>"
                    "</D:supportedlock><D:lockdiscovery>";
                for (auto it = locks.begin(); it != locks.end(); ++it) {
                    if (isInside(name, (*it).name)) addLock(xml, *it);
                }
                xml += "</D:lockdiscovery>";
            }
            xml += "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>";
        }

        const char* getMime(const char* name) {
            const char* mime = mime_resolver.getMime(name);
            return mime==nullptr ? "application/octet-stream" : mime;
        }

        /// The modification time is not supported by all SD libraries
        template <class F>
        static auto getLastModified(F &file, char* result, size_t len, int) -> decltype(file.getLastWrite(), bool()) {
            time_t time = file.getLastWrite();
            // the clock was not set if the year is before 2000
            if (time<946684800) return false;
            struct tm tm;
            gmtime_r(&time, &tm);
            return strftime(result, len, "%a, %d %b %Y %H:%M:%S GMT", &tm)>0;
        }
        template <class F>
        static bool getLastModified(F &file, char* result, size_t len, long) {
            return false;
        }

        // ---- files

        void replyFile(HttpServer &server, Str &name, File &file, bool is_head) {
            HttpReplyHeader &reply = server.replyHeader();
            uint32_t size = file.size();
            uint32_t start = 0;
            uint32_t len = size;
            char text[50];
            bool is_range = false;
            if (!is_head && !getRange(server.requestHeader().get("Range"), size, start, len, is_range)) {
                file.close();
                snprintf(text, sizeof(text), "bytes */%lu", (unsigned long)size);
                reply.put("Content-Range", text);
                server.reply(416, "Range Not Satisfiable");
                return;
            }
            if (is_range) {
                reply.setValues(206, "Partial Content");
                snprintf(text, sizeof(text), "bytes %lu-%lu/%lu", (unsigned long)start, (unsigned long)(start+len-1), (unsigned long)size);
                reply.put("Content-Range", text);
            } else {
                reply.setValues(200, "OK");
            }
            snprintf(text, sizeof(text), "%lu", (unsigned long)len);
            reply.put(CONTENT_LENGTH, text);
            reply.put(CONTENT_TYPE, getMime(name.c_str()));
            reply.put("Accept-Ranges", "bytes");
            if (getLastModified(file, text, sizeof(text), 0)) reply.put("Last-Modified", text);
            reply.put(CONNECTION, CON_CLOSE);
            reply.write(server.client());
            file.close();
            if (is_head || len==0) {
                server.endClient();
                return;
            }
            // the data is sent by doLoop(): the File can not be copied on all platforms
            Transfer *transfer = new Transfer();
            transfer->client = server.connection();
            transfer->name = name;
            transfer->file = SD.open(name.c_str());
            transfer->open = len;
            if (!transfer->file || (start>0 && !transfer->file.seek(start))) {
                HttpLogger.log(Error, "ExtensionWebDAV: could not open %s", name.c_str());
                delete transfer;
                return;
            }
            transfers.push_back(transfer);
        }

        /// Evaluates a single range: e.g. bytes=0-99, bytes=100- or bytes=-100. Anything else is ignored. Returns
        /// false if the range is outside of the file
        static bool getRange(const char* range, uint32_t size, uint32_t &start, uint32_t &len, bool &is_range) {
            if (range==nullptr || strncmp(range, "bytes=", 6)!=0 || strchr(range, ',')!=nullptr) return true;
            const char* pos = range+6;
            char* end;
            if (*pos=='-') {
                // the last bytes
                if (!isDigit(pos[1])) return true;
                uint32_t count = strtoul(pos+1, &end, 10);
                if (*end!=0) return true;
                if (count==0 || size==0) return false;
                if (count>size) count = size;
                start = size-count;
                len = count;
            } else {
                if (!isDigit(*pos)) return true;
                uint32_t first = strtoul(pos, &end, 10);
                if (*end!='-') return true;
                uint32_t last = size-1;
                if (end[1]!=0) {
                    if (!isDigit(end[1])) return true;
                    last = strtoul(end+1, &end, 10);
                    if (*end!=0 || last<first) return true;
                }
                if (first>=size) return false;
                if (last>=size) last = size-1;
                start = first;
                len = last-first+1;
            }
            is_range = true;
            return true;
        }

        static bool isDigit(char c) {
            return c>='0' && c<='9';
        }

        void doLoop() override {
            if (transfers.empty() && uploads.empty()) return;
            buffer.resize(BufferSize);
            for (int pos=(int)transfers.size()-1; pos>=0; pos--) {
                Transfer *transfer = transfers[pos];
                if (!copy(*transfer)) {
                    transfers.erase(transfers.begin()+pos);
                    delete transfer;
                }
            }
            for (int pos=(int)uploads.size()-1; pos>=0; pos--) {
                Upload *upload = uploads[pos];
                if (!receive(*upload)) {
                    uploads.erase(uploads.begin()+pos);
                    delete upload;
                }
            }
            // release the memory when it is not needed any more
            if (transfers.empty() && uploads.empty()) {
                buffer.clear();
                buffer.shrink_to_fit();
            }
        }

        /// Sends the next data: returns false at the end
        bool copy(Transfer &transfer) {
            unsigned long start = millis();
            do {
                int len = transfer.open<(uint32_t)BufferSize ? transfer.open : BufferSize;
                len = transfer.file.read(buffer.data(), len);
                if (len<=0) {
                    HttpLogger.log(Error, "ExtensionWebDAV: could not read the file");
                    return false;
                }
                if (writeAll(transfer.client.client(), buffer.data(), len)!=(size_t)len) return false;
                transfer.open -= len;
            } while (transfer.open>0 && millis()-start<MaxTransferTime);
            return transfer.open>0;
        }
};

}
