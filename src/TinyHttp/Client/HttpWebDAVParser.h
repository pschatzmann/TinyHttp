#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "TinyHttp/Client/HttpWebDAVEntry.h"

namespace tinyhttp {

/**
 * @brief Reads the xml reply of a WebDAV server (multistatus) in small pieces and calls the callback for each
 * file or directory. The path of the entry is the (encoded) href which was provided by the server.
 */
class HttpWebDAVParser {
    public:
        HttpWebDAVParser(void (*callback)(HttpWebDAVEntry &entry, void* ref), void* ref) : callback(callback), ref(ref) {}

        /// Processes the next part of the xml
        void write(const uint8_t* data, int len) {
            for (int j=0; j<len; j++) processChar(data[j]);
        }

        /// Returns true if we have received a complete list
        bool isComplete() {
            return is_complete;
        }

    protected:
        // longer names of elements are not relevant for us
        static const int MaxTagLength = 64;
        static const int MaxTextLength = 2048;
        enum State {InText, InTag, InCData};
        void (*callback)(HttpWebDAVEntry &entry, void* ref);
        void* ref;
        HttpWebDAVEntry entry;
        State state = InText;
        Str tag{MaxTagLength+2};
        Str text{100};
        Str entity{12};
        bool is_entity = false;
        char quote = 0;
        char last1 = 0, last2 = 0;  // previous characters
        int depth = 0;
        int response_depth = 0; // 0 if we are not in a response
        int text_depth = 0;     // 0 if we do not need the text
        bool is_valid = true;
        bool is_complete = false;

        void processChar(char c) {
            switch (state) {
                case InText:
                    if (c=='<') {
                        state = InTag;
                        tag = "";
                        quote = 0;
                        last1 = last2 = 0;
                        return;
                    }
                    processText(c);
                    return;
                case InCData:
                    if (c=='>' && last1==']' && last2==']') {
                        // the brackets were added to the text
                        if (text_depth>0 && text.length()>=2) text.setLength(text.length()-2);
                        state = InText;
                        return;
                    }
                    addText(c);
                    break;
                case InTag:
                    processTag(c);
                    break;
            }
            last2 = last1;
            last1 = c;
        }

        void processTag(char c) {
            bool is_comment = strncmp(tag.c_str(), "!--", 3)==0;
            bool is_special = tag.length()>0 && (tag.c_str()[0]=='!' || tag.c_str()[0]=='?');
            if (c=='>' && (is_comment ? last1=='-' && last2=='-' : quote==0)) {
                state = InText;
                if (!is_special) endTag();
                return;
            }
            // a value might contain a >
            if (!is_special) {
                if (quote!=0) {
                    if (c==quote) quote = 0;
                } else if (c=='"' || c=='\'') {
                    quote = c;
                }
            }
            if (tag.length()<MaxTagLength) tag += c;
            if (strcmp(tag.c_str(), "![CDATA[")==0) state = InCData;
        }

        void endTag() {
            const char* name = tag.c_str();
            bool is_end = *name=='/';
            if (is_end) name++;
            // remove the attributes and the prefix: the servers use different ones
            int len = strcspn(name, " \t\r\n/");
            for (int j=0; j<len; j++) {
                if (name[j]==':') {
                    name += j+1;
                    len -= j+1;
                    break;
                }
            }
            if (is_end) {
                closeElement();
            } else {
                Str element;
                element.substring(name, 0, len);
                openElement(element.c_str());
                if (last1=='/') closeElement();
            }
        }

        static bool is(const char* name, const char* expected) {
            return strcmp(name, expected)==0;
        }

        void openElement(const char* name) {
            depth++;
            if (response_depth==0) {
                if (depth==2 && is(name, "response")) {
                    response_depth = depth;
                    entry.clear();
                    is_valid = true;
                }
                return;
            }
            // multistatus/response/href and multistatus/response/propstat/prop/...: a href is also used in the locks
            int level = depth - response_depth;
            if (level==1 && is(name, "href")) startText(&HttpWebDAVParser::setPath);
            else if (level==3 && is(name, "getcontentlength")) startText(&HttpWebDAVParser::setSize);
            else if (level==3 && is(name, "getcontenttype")) startText(&HttpWebDAVParser::setType);
            else if (level==3 && is(name, "getlastmodified")) startText(&HttpWebDAVParser::setModified);
            else if (level==4 && is(name, "collection")) entry.is_directory = true;
        }

        void closeElement() {
            if (depth==0) return;
            if (depth==text_depth) {
                text_depth = 0;
                is_entity = false;
                text.trim();
                // unknown properties are provided without a value
                if (!text.isEmpty()) (this->*setter)();
            }
            if (depth==response_depth) {
                response_depth = 0;
                if (is_valid && !entry.path.isEmpty()) callback(entry, ref);
            }
            depth--;
            if (depth==0) is_complete = true;
        }

        // the text is provided to the method when the element ends
        void (HttpWebDAVParser::*setter)() = nullptr;

        void startText(void (HttpWebDAVParser::*method)()) {
            setter = method;
            text_depth = depth;
            text = "";
            is_entity = false;
        }

        void setPath() { entry.path = text.c_str(); }
        void setSize() { entry.size = strtoul(text.c_str(), nullptr, 10); }
        void setType() { entry.content_type = text.c_str(); }
        void setModified() { entry.last_modified = text.c_str(); }

        void addText(char c) {
            if (text_depth==0) return;
            if (text.length()>=MaxTextLength) {
                is_valid = false;
                return;
            }
            text += c;
        }

        void processText(char c) {
            if (text_depth==0) return;
            if (c=='&') {
                is_entity = true;
                entity = "";
            } else if (!is_entity) {
                addText(c);
            } else if (c==';') {
                is_entity = false;
                addEntity(entity.c_str());
            } else if (entity.length()<10) {
                entity += c;
            }
        }

        void addEntity(const char* name) {
            if (is(name, "amp")) addText('&');
            else if (is(name, "lt")) addText('<');
            else if (is(name, "gt")) addText('>');
            else if (is(name, "quot")) addText('"');
            else if (is(name, "apos")) addText('\'');
            else if (name[0]=='#') addCharacter(name[1]=='x' ? strtoul(name+2, nullptr, 16) : strtoul(name+1, nullptr, 10));
        }

        // adds the character as UTF-8
        void addCharacter(uint32_t c) {
            if (c==0 || c>0x10FFFF) {
                is_valid = false;
            } else if (c<0x80) {
                addText(c);
            } else if (c<0x800) {
                addText(0xC0 | c>>6);
                addText(0x80 | (c & 0x3F));
            } else if (c<0x10000) {
                addText(0xE0 | c>>12);
                addText(0x80 | (c>>6 & 0x3F));
                addText(0x80 | (c & 0x3F));
            } else {
                addText(0xF0 | c>>18);
                addText(0x80 | (c>>12 & 0x3F));
                addText(0x80 | (c>>6 & 0x3F));
                addText(0x80 | (c & 0x3F));
            }
        }
};

}
