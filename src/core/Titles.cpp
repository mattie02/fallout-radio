#include "core/Titles.h"

#include <cctype>
#include <cstring>

namespace radio {

void splitTitle(const std::string& name, std::string& title, std::string& artist) {
    const size_t at = name.rfind(" - ");
    if (at == std::string::npos) {
        title = name;
        artist.clear();
    } else {
        title = name.substr(0, at);
        artist = name.substr(at + 3);
    }
}

std::string titleFromFileName(const char* path) {
    const char* slash = std::strrchr(path, '/');
    std::string stem = slash ? slash + 1 : path;
    const size_t dot = stem.rfind('.');
    if (dot != std::string::npos) stem.resize(dot);
    size_t i = 0;
    while (i < stem.size() && std::isdigit(static_cast<unsigned char>(stem[i]))) ++i;
    if (i > 0 && i < stem.size() && stem[i] == '_') stem = stem.substr(i + 1);

    // Words split at "_"; a word that is only a contraction's tail joins the
    // one before: don_t -> don't, it_s -> it's.
    static const char* const kTails[] = {"t", "s", "ll", "re", "ve", "d", "m"};
    std::string out;
    size_t start = 0;
    while (start <= stem.size()) {
        size_t end = stem.find('_', start);
        if (end == std::string::npos) end = stem.size();
        std::string word = stem.substr(start, end - start);
        if (!word.empty()) {
            bool tail = false;
            for (const char* t : kTails) tail |= word == t;
            if (tail && !out.empty()) {
                out += '\'' + word;
            } else {
                word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
                if (!out.empty()) out += ' ';
                out += word;
            }
        }
        if (end == stem.size()) break;
        start = end + 1;
    }
    return out;
}

const char* categoryLabel(const std::string& category) {
    if (category == "dj") return "The disc jockey";
    if (category == "ids") return "Station identification";
    if (category == "ads") return "A word from our sponsors";
    return "";
}

std::string toAscii(const std::string& in) {
    // U+00C0..U+00FF without their accents ('?' where there's no plain letter).
    static const char kLatin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    std::string out;
    for (size_t i = 0; i < in.size();) {
        const unsigned char c = in[i];
        if (c < 0x80) {
            out += static_cast<char>(c);
            ++i;
            continue;
        }
        int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        uint32_t cp = len == 1 ? 0 : c & (0x3F >> (len - 1));
        for (int k = 1; k < len && i + k < in.size(); ++k) cp = cp << 6 | (in[i + k] & 0x3F);
        i += len;
        if (cp >= 0xC0 && cp <= 0xFF) out += kLatin1[cp - 0xC0];
        else if (cp == 0x2018 || cp == 0x2019) out += '\'';
        else if (cp == 0x201C || cp == 0x201D) out += '"';
        else if (cp == 0x2013 || cp == 0x2014) out += '-';
        else if (cp == 0x2026) out += "...";
        else if (cp == 0xA0) out += ' ';
    }
    return out;
}

void TitleFinder::start(Storage& storage, const std::string& dir, const char* path) {
    found_ = false;
    name_.clear();
    line_.clear();
    const char* slash = std::strrchr(path, '/');
    want_ = slash ? slash + 1 : path;
    const std::string folder = slash ? std::string(path, slash - path) : std::string();
    std::string titles = "/stations/" + dir + "/";
    if (!folder.empty()) titles += folder + "/";
    titles += "titles.txt";
    file_ = storage.open(titles.c_str());
}

bool TitleFinder::checkLine() {
    if (!line_.empty() && line_.back() == '\r') line_.pop_back();
    const size_t tab = line_.find('\t');
    if (tab != want_.size() || line_.compare(0, tab, want_) != 0) return false;
    name_ = line_.substr(tab + 1);
    found_ = true;
    file_.reset();
    return true;
}

bool TitleFinder::step() {
    if (!file_) return false;
    char buf[kChunk];
    const size_t n = file_->read(reinterpret_cast<uint8_t*>(buf), sizeof(buf));
    for (size_t i = 0; i < n; ++i) {
        if (buf[i] == '\n') {
            if (checkLine()) return false;
            line_.clear();
        } else if (line_.size() < kMaxLine) {
            line_ += buf[i];
        }
    }
    if (n < sizeof(buf)) {  // end of the file
        if (!checkLine()) file_.reset();
        return false;
    }
    return true;
}

}  // namespace radio
