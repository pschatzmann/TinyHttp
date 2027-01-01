#pragma once

#include "TinyHttp/Extensions/ExtensionSDBase.h"
#include "TinyHttp/Server/HttpServer.h"
#include "TinyHttp/Extensions/ExtensionStreamBasic.h"
#include "TinyHttp/Server/HttpStreamedMultiOutput.h"
#include "TinyHttp/Basic/Vector.h"

namespace tinyhttp {

/**
 * @brief Extension which supports the Streaming of music files from a SD drive. The files of the directory
 * are played in an endless loop. Sub directories and hidden files are ignored.
 * 
 */
class ExtensionMusicFileStream : public ExtensionSDBase {
    public:
        ExtensionMusicFileStream(const char*url="/music", const char* startDir="/", const char* mime="audio/mpeg", const char* extension="mp3", int bufferSize=512, int cspin=-1, int delay=10)
        : ExtensionSDBase(cspin), out(mime), streaming(url, out, T_GET), file_extension(extension), start_dir(startDir) {
            HttpLogger.log(Info,"ExtensionMusicFileStream %s", url);
            this->buffer.resize(bufferSize);
            this->delay_ms = delay;
        }

        ExtensionMusicFileStream(const ExtensionMusicFileStream&) = delete;
        ExtensionMusicFileStream& operator=(const ExtensionMusicFileStream&) = delete;

        ~ExtensionMusicFileStream(){
            HttpLogger.log(Info,"~ExtensionMusicFileStream");
        }

        virtual void open(HttpServer *server) {
            HttpLogger.log(Info,"ExtensionMusicFileStream %s", "open");
            setupSD();
            // setup handler
            streaming.open(server);
            // find first music file - so that we are already ready to stream when a request arives
            getMusicFile();
        }

        /// Defines the time in ms after which we search again if no music file was found
        void setRetryDelay(unsigned long ms) {
            retry_ms = ms;
        }

    protected:
        HttpStreamedMultiOutput out;
        ExtensionStreamBasic streaming;
        Str file_extension;
        Str start_dir;
        File directory;
        File current_file;
        Vector<uint8_t> buffer{0};
        int delay_ms;
        bool is_not_found = false;
        unsigned long not_found_time = 0;
        unsigned long retry_ms = 10000;

        // incremental pushing of the next buffer size to the open clients using chunked HttpStreamedMultiOutput
        virtual void doLoop()override{
            // we actually just need to do something if we have open clients
            if (streaming.isOpen()){
                File &file = getMusicFile();
                if (file) {
                    // we just write the current data from the file to all open streams            
                    int len = file.read(buffer.data(), buffer.size());
                    if (len>0) {
                        streaming.write(buffer.data(), len);
                    } else {
                        // end of file or read error: continue with the next file
                        file.close();
                    }
                    delay(delay_ms);
                }
            }
        }

        // provides the next entry of the directory
        virtual File openNextFile() {
            // the card might have been missing
            if (!directory) directory = SD.open(start_dir.c_str());
            return directory.openNextFile();
        }

        // restarts with the first entry of the directory
        virtual void rewindDirectory() {
            if (directory) directory.rewindDirectory();
        }

        // provides the current file if it is not finished yet otherwise we move to the 
        // next music file or restart at the start directory when we reach the end. The file is
        // not open if there is no music file.
        File &getMusicFile() {
            if (current_file){
                if (current_file.available()>0) return current_file;
                current_file.close();
            }
            // do not search all the time
            if (is_not_found && millis()-not_found_time < retry_ms) return current_file;

            // check the rest of the directory and then all files from the beginning
            for (int pass=0; pass<2; pass++){
                while (true){
                    current_file = openNextFile();
                    if (!current_file) break;
                    if (isMusicFile(current_file)){
                        HttpLogger.log(Info,"ExtensionMusicFileStream::getMusicFile %s", current_file.name());
                        is_not_found = false;
                        return current_file;
                    }
                    HttpLogger.log(Debug,"ExtensionMusicFileStream::getMusicFile %s - not relevant", current_file.name());
                    current_file.close();
                }
                rewindDirectory();
            }

            HttpLogger.log(Warning,"ExtensionMusicFileStream: no %s file found in %s", file_extension.c_str(), start_dir.c_str());
            is_not_found = true;
            not_found_time = millis();
            return current_file;
        }

        bool isMusicFile(File &file) {
            if (file.isDirectory()) return false;
            // dependent on the platform the name contains the path
            const char* name = file.name();
            const char* slash = strrchr(name, '/');
            if (slash!=nullptr) name = slash+1;
            return name[0]!='.' && StrView(name).endsWithIgnoreCase(file_extension.c_str());
        }

};

}

