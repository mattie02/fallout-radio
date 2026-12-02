#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "platform/Platform.h"

namespace radio {

// Song and show titles for "Now playing".
//
// The prep tool writes titles.txt next to the MP3s in each category folder:
// one line per file, "077_if_i_didn_t_care.mp3<TAB>If I Didn't Care - The Ink
// Spots", from the source file's name. Without it, the title is made from the
// card's file name ("077_if_i_didn_t_care.mp3" -> "If I Didn't Care").

// "Title - Artist" -> title and artist (split at the last " - ").
void splitTitle(const std::string& name, std::string& title, std::string& artist);

// A title from a card file name: number and extension dropped, words
// capitalized, "didn_t" -> "Didn't".
std::string titleFromFileName(const char* path);

// What a clip from this category folder is, when it has no title worth
// showing ("dj" -> "The disc jockey"); empty for songs and shows.
const char* categoryLabel(const std::string& category);

// Text for the screens' fonts, which have only ASCII: UTF-8 curly quotes and
// dashes become plain ones, accented letters lose their accents, anything else
// outside ASCII is dropped.
std::string toAscii(const std::string& utf8);

// Finds one file's line in a titles.txt a piece at a time, so a long file
// never stalls the audio: call step() from the loop until it returns false.
class TitleFinder {
public:
    // path: an entry path from the schedule, e.g. "music/077_x.mp3", in
    // station folder `dir`.
    void start(Storage& storage, const std::string& dir, const char* path);
    void stop() { file_.reset(); }
    // Reads one chunk. Returns true while there's more to do.
    bool step();
    bool busy() const { return file_ != nullptr; }
    bool found() const { return found_; }
    const std::string& name() const { return name_; }  // "Title - Artist"

private:
    bool checkLine();  // true if line_ is the one wanted

    static constexpr size_t kChunk = 512;
    static constexpr size_t kMaxLine = 256;
    std::unique_ptr<File> file_;
    std::string want_;  // file name to find
    std::string line_;  // partial line carried between chunks
    std::string name_;
    bool found_ = false;
};

}  // namespace radio
