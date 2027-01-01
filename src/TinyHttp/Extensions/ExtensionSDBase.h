#pragma once

#include "TinyHttp/Extensions/Extension.h"
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Server/HttpLogger.h"
#include <SPI.h>
#include <SD.h>

namespace tinyhttp {

/**
 * @brief Common functionality of the extensions which provide files from a SD card
 */
class ExtensionSDBase : public Extension {
    protected:
        int sd_cs = -1;
        bool is_open = false;

        ExtensionSDBase(int cspin) : sd_cs(cspin) {}

        void setupSD() {
            if (!is_open) {
                if (sd_cs==-1){
                    SD.begin();
                } else {
                    SD.begin(sd_cs);
                }
                is_open = true;
            }
        }

        /// Opens the file for the path of a request, which can contain a query and encoded characters. For a
        /// directory we provide the index.html. Returns false if there is no such file
        static bool openFile(const char* requestPath, Str &fileName, File &file){
            if (requestPath==nullptr) return false;
            // remove query and fragment
            fileName = "";
            fileName.add(requestPath, strcspn(requestPath, "?#"));
            fileName.urlDecode();
            // do not leave the directory; a 0 would hide the rest of the name
            if (strlen(fileName.c_str())!=(size_t)fileName.length() || hasParentDir(fileName.c_str())){
                HttpLogger.log(Error, "invalid path: %s", requestPath);
                return false;
            }
            bool is_dir = false;
            while (fileName.endsWith("/")){
                is_dir = true;
                fileName.setLength(fileName.length()-1);
            }
            if (!is_dir){
                if (!SD.exists(fileName.c_str())) return false;
                file = SD.open(fileName.c_str());
                if (!file) return false;
                if (!file.isDirectory()) return true;
                file.close();
            }
            fileName += "/index.html";
            if (!SD.exists(fileName.c_str())) return false;
            file = SD.open(fileName.c_str());
            if (!file) return false;
            if (!file.isDirectory()) return true;
            file.close();
            return false;
        }

        /// Checks if the path contains .. as directory name
        static bool hasParentDir(const char* path){
            const char* name = path;
            while (true){
                int len = strcspn(name, "/\\");
                if (len==2 && name[0]=='.' && name[1]=='.') return true;
                if (name[len]==0) return false;
                name += len+1;
            }
        }
};

}
