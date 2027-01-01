#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "TinyHttp/Client/HttpRequest.h"
#include "TinyHttp/Utils/MimeResolver.h"
#include "TinyHttp/Server/HttpLogger.h"
#include "TinyHttp/Utils/SDFileNameMgr.h"
#include "TinyHttp/Server/Url.h"
#include "TinyHttp/Utils/UrlExtractor.h"
#include "TinyHttp/Basic/SDStack.h"
#include "TinyHttp/Basic/Vector.h"

namespace tinyhttp {

/**
 * @brief Functionality which dumps a website to a SD drive. When the simulate flag is set we do the regular
 * processing but we do not write and information to the SD drive.
 * 
 * By default the files are written to the root directory with names which have a maximum length of 8
 * characters. Call setTargetPath(), setStackFile() and setMaxNameLength() before start() to change this.
 */

class WebCopy {
  public:
    /// default constructor
    WebCopy(Client &client, bool inDoLoop=true, int cpin=-1, int bufferSize=512) {
      HttpLogger.log(Info,"WebCopy");
      this->processing_in_do_loop = inDoLoop;
      this->http.setClient(client);
      this->buffer_size = bufferSize;

      // we only need the following header lines
      http.reply().put(CONTENT_TYPE,"");
      http.reply().put(CONTENT_LENGTH,"");
      http.reply().put(TRANSFER_ENCODING,"");
      http.reply().setAutoCreateLines(false);

      // setup SD
      if (cpin==-1){
          SD.begin();
      } else {
          SD.begin(cpin);
      }
    }

    /// Destructor - we release the used memory
    ~WebCopy() {
      clear();
    }

    // defines an alternative file name manager (which must be valid as long as this object is used)
    virtual void setFileNameMgr(SDFileNameMgr &fileNameMgr) {
        this->p_file_name_mgr = &fileNameMgr;
    }

    /// Defines the directory for the files: e.g. "/dump/site1". It is created if it does not exist
    void setTargetPath(const char* path) {
        p_file_name_mgr->setTargetPath(path);
    }

    /// Defines the working file with the open urls: the default is "/stack.txt". It is deleted at the end.
    bool setStackFile(const char* fileName) {
        return stack.setFileName(fileName);
    }

    /// Defines the maximum length of the names on the drive: longer names are split up into directories.
    /// The default is 8, use 0 if the file system supports long names.
    void setMaxNameLength(int len) {
        p_file_name_mgr->setMaxNameLength(len);
    }

    // starts the extraction for the indicated url
    virtual void start(const char* startUrlChar){
      HttpLogger.log(Info,"WebCopy start %s", startUrlChar);
      this->start_url.setUrl(startUrlChar);
      const char* root = start_url.urlRoot();
      HttpLogger.log(Info,"WebCopy->root %s", root);


      this->p_file_name_mgr->setRootUrl(root);
      this->url_extractor.setRootUrl(root);
      // star the dump
      createParentDirs(stack.fileName());
      stack.push(start_url.url());
      active = true;
      if (!processing_in_do_loop){
        startDump();
      }
    }

    virtual void stop() {
      HttpLogger.log(Info,"WebCopy %s", "stop");
      active = false;
    }

    bool isActive() {
      return active;
    }

    // incremental processing in Loop
    void doLoop(){
      if (processing_in_do_loop && active){
        HttpLogger.log(Info, "startDump");
        StrView url = stack.popStr();
        if(!url.isEmpty()){
          reportHeap();
          // extract the content
          processContent(url);
        } else {
          active = false;
          clear();
        }
      }
    }

  protected:
    Url start_url;
    Url url;
    HttpRequest http;
    SDFileNameMgr file_name_mgr;
    SDFileNameMgr *p_file_name_mgr = &file_name_mgr;
    Str mime_str;
    UrlExtractor url_extractor;
    SDStack stack = SDStack("/stack.txt");
    int buffer_size;
    bool active = false;
    bool processing_in_do_loop;
    static const int MaxLineBuffer = 4096;


    virtual void clear() {
      stack.reset();
      reportHeap();
    }

    /// dumps the url to a file while for all stack
    virtual void startDump(){
      HttpLogger.log(Info, "startDump");
      StrView url = stack.popStr();
      while(active && !url.isEmpty()){
        reportHeap();
        // extract the content
        processContent(url);
        url = stack.popStr();
      }
      active = false;
      clear();
    }

    void reportHeap() {
  #ifdef ESP32
      int freeHeap = ESP.getFreeHeap();
      HttpLogger.log(Info, "free memory: %d", freeHeap);
  #endif
    }

    // copies the content of the url to a file and collects the contained urls
    void processContent(StrView urlStr) {
        HttpLogger.log(Info, "processContent %s", urlStr.c_str());
        if (!urlStr.isEmpty()){
          // Determine Mime
          url.setUrl(urlStr.c_str());
          StrView mimeStr = getMime(url);
          // create the file: an existing file with content has already been processed
          Str file_name = createFile(urlStr, mimeStr);
          if (fileSize(file_name.c_str())==0){
              // get the data
              reportHeap();
              HttpLogger.log(Info, "processContent %s", url.url());
              if (http.get(url)==200){
                processFile(file_name.c_str(), mimeStr);
              } else {
                HttpLogger.log(Error, "processContent %s -> status %d", url.url(), http.reply().statusCode());
              }
              http.stop();
          }
        }
    }

    // read from URL to File
    void processFile(const char* fileName, StrView &mimeStr){
        HttpLogger.log(Info, "processFile %s", fileName);
        bool is_html = mimeStr.contains("htm");
        if (!saveContent(fileName)) return;
        if (is_html){
          // the connection can now be used for other requests
          http.stop();
          processHtml(fileName);
        }
    }

    // determines the mime type
    StrView getMime(Url &url) {
        HttpLogger.log(Info, "getMime %s", url.url());
        http.head(url);
        // we need a copy because the header is replaced by the next request
        mime_str = http.reply().get(CONTENT_TYPE);
        http.stop();
        HttpLogger.log(Info, "getMime-> %s", mime_str.isEmpty() ? "" : mime_str.c_str());
        return StrView(mime_str.isEmpty() ? "" : mime_str.c_str());
    }

    // creates an empty file for the url - returns true if an empty file was created
    bool createEmptyFile(StrView urlStr){
        Url url(urlStr.c_str());
        StrView mime = getMime(url);
        Str fileName = this->p_file_name_mgr->getName(urlStr.c_str(), mime.c_str());
        bool exists = SD.exists(fileName.c_str());
        if (!exists){
          createFile(urlStr, mime);
        }
        return !exists;
    }

    // creates the directoy and the file on the SD drive if it does not exist yet: returns the file name
    Str createFile(StrView &urlStr, StrView &mime){
        HttpLogger.log(Info, "createFile %s", urlStr.c_str());
        // determine the file name which is valid for the SD card
        Str file_name = p_file_name_mgr->getName(urlStr.c_str(), mime.c_str());
        HttpLogger.log(Info, "createFile %s", file_name.c_str());
        if (!SD.exists(file_name.c_str())){
          createParentDirs(file_name.c_str());
          File file = SD.open(file_name.c_str(), FILE_WRITE);
          if (!file){
            HttpLogger.log(Error, "could not create file %s", file_name.c_str());
          }
          file.close();
        }
        return file_name;
    }

    // creates all directories of the file: mkdir only supports a single level on some platforms
    void createParentDirs(const char* fileName){
        Str path(fileName);
        int pos = path.indexOf("/", 1);
        while (pos>0){
          path.setLength(pos);
          if (!SD.exists(path.c_str())){
            SD.mkdir(path.c_str());
          }
          path.setLengthUndo();
          pos = path.indexOf("/", pos+1);
        }
    }

    size_t fileSize(const char* fileName){
        File file = SD.open(fileName);
        size_t result = file ? file.size() : 0;
        file.close();
        return result;
    }

    // writes the data of the reply to the file
    bool saveContent(const char* fileName) {
        File file = SD.open(fileName, FILE_WRITE);
        if (!file){
          HttpLogger.log(Error, "could not write to file %s", fileName);
          return false;
        }
        Vector<uint8_t> buffer{0};
        buffer.resize(buffer_size);
        int len;
        bool ok = true;
        while(ok && (len = http.readBody(buffer.data(), buffer.size()))>0){
            ok = file.write((const uint8_t*)buffer.data(), len)==(size_t)len;
        }
        file.close();
        if (!ok) HttpLogger.log(Error, "could not write all data to file %s", fileName);
        return ok;
    }

    // extract the contained urls from the saved file. A line which is longer than the buffer
    // is split up at a position which is not inside of an url. The buffer grows if an url does not fit.
    void processHtml(const char* fileName) {
        HttpLogger.log(Info, "processHtml %s", fileName);
        File file = SD.open(fileName);
        if (!file) return;
        Vector<char> line{0};
        line.resize(buffer_size);
        int pos = 0;
        long open = file.size();
        while(open>0){
            int c = file.read();
            if (c<0) break;
            open--;
            // the processing needs a valid c string
            if (c!=0) line[pos++] = c;
            if (c=='\n' || open==0 || pos==line.size()-1){
                char* buffer = line.data();
                buffer[pos] = 0;
                int keep = 0;
                if (c!='\n' && open>0) {
                    // keep the end which might be the start of an url
                    while (keep<pos && strchr(" <>", buffer[pos-1-keep])==nullptr) keep++;
                    if (keep>pos/2 && line.size()<MaxLineBuffer) {
                        line.resize(line.size()*2);
                        continue;
                    }
                    if (keep==pos) keep = 0;
                }
                char first_kept = buffer[pos-keep];
                buffer[pos-keep] = 0;
                extractReferences((uint8_t*)buffer, pos-keep);
                buffer[pos-keep] = first_kept;
                memmove(buffer, buffer+pos-keep, keep);
                pos = keep;
            }
        }
        file.close();
    }

    // extracts the stack and puts them on the stack 
    void extractReferences(uint8_t* buffer, int len) {
        HttpLogger.log(Info, "extractReferences");
        Str url(200);
        // read a single line
        url_extractor.setString((const char*)buffer);
        
        // put all urls on stack vector
        bool found = url_extractor.nextUrl(url);
        while(found){
          if (!url.isEmpty()){
            if (createEmptyFile(url)) {
              HttpLogger.log(Info, "extractReferences %s",url.c_str());
              stack.push(url.c_str());
            }
          }
          found = url_extractor.nextUrl(url);
        }
    }

};

} // namespace

