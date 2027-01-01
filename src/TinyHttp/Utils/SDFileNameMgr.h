#pragma once

#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Server/HttpCommon.h"
#include "TinyHttp/Utils/MimeResolver.h"

namespace tinyhttp {

/**
 * @brief The file names on an SD can only be 8 characters long. 
 * 
 * In order to support longer names we automatically split up the file name into directories and
 * add a file extension to be able to recover the mime type.
 * 
 * Use setMaxNameLength(0) if the file system supports long names and setTargetPath() to define the
 * directory for the files.
 * 
 */
class SDFileNameMgr {
    public:
        SDFileNameMgr(MimeExtension *extensions=nullptr) {
            if (extensions!=nullptr)
                mime_resolver.setValues(extensions);
        }

        // defines the root url which is the prefix that will be cut off the file name
        void setRootUrl(const char *root_url){
            this->root_url = root_url;
        }

        /// Defines the directory for the files: e.g. /dump/site1. The default is the root directory
        void setTargetPath(const char *path){
            target_path = path;
            while (target_path.endsWith("/")){
                target_path.setLength(target_path.length()-1);
            }
            if (!target_path.isEmpty() && !target_path.startsWith("/")){
                target_path.insert(0, "/");
            }
        }

        const char* targetPath() {
            return target_path.isEmpty() ? "" : target_path.c_str();
        }

        /// Defines the maximum length of a file or directory name. Longer names are split up into
        /// directories. Use 0 if there is no limit. The default is 8.
        void setMaxNameLength(int len){
            max_name_length = len;
        }

        // e.g. https://www.pschatzmann.ch/test/longpathname/test [text/html] -> /test/longpath/name/path/test.html
        // builds a compliant file name with an extension triggered by the mime
        virtual StrView& getName(const char *originalName, const char* mime="text/html") {
            name_buffer = originalName;

            if (!root_url.isEmpty() && name_buffer.startsWith(root_url.c_str())){
                // remove leading root by left shift
                name_buffer << root_url.length();
            }

            if (!name_buffer.startsWith("/")){
                name_buffer.insert(0, "/");
            }
            
            replaceInvalidChars();

            // split up the name to be max 8 char long
            if (max_name_length>0){
                split();
            }

            // add extension: with long names we can keep an existing one
            const char* current_mime = mime_resolver.getMime(name_buffer.c_str());
            bool has_extension = max_name_length<=0 && mime!=nullptr && current_mime!=nullptr
                && StrView(mime).startsWith(current_mime);
            if (!has_extension){
                name_buffer += mime_resolver.getExtension(mime);
            }

            name_buffer.insert(0, targetPath());
            return name_buffer;
        }

            
        const char* root() {
            return root_url.c_str();
        }

    protected:
        Str root_url = Str(80);
        Str name_buffer = Str(40);
        Str target_path;
        int max_name_length = 8;
        MimeResolver mime_resolver;

        // replaces the characters which are not supported by the FAT file system: e.g. the ? of a query.
        // We also make sure that the name does not refer to a parent directory
        void replaceInvalidChars() {
            Str result(name_buffer.length());
            for (int j=0; j<name_buffer.length(); j++){
                char c = name_buffer[j];
                bool is_valid = (unsigned char)c>=' ' && strchr("?:*\"<>|#\\", c)==nullptr;
                result += is_valid ? c : '_';
            }
            result.replaceAll("..", "__");
            name_buffer = result;
        }

        void split() {
            int start = 0;
            int end;
            while (true){
                start = name_buffer.indexOf("/", start);
                end = name_buffer.indexOf("/",start+1);
                if (start == -1){
                    break;
                }    
                // the last name ends with the string
                if (end == -1){
                    end = name_buffer.length();
                }
                // insert delimiting /
                if (end - start > max_name_length+1){
                    end = start+max_name_length+1;
                    name_buffer.insert(end, "/");
                } 
                start = end;    
            }
        }   
};

}

