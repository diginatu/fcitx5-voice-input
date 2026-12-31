#pragma once

#include <cstring>
#include <string>
#include <utility>
#include <vector>

// Minimal JSON-string helpers for the word arrays emitted by tinyasr_file_next.
// Header-only so the parser can be unit-tested without linking TinyASR.
namespace tinyasr_json {

inline void appendUtf8(std::string &out, unsigned cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline bool parseHex4(const char *p, unsigned &cp) {
    cp = 0;
    for (int i = 0; i < 4; ++i) {
        cp <<= 4;
        const char c = p[i];
        if (c >= '0' && c <= '9') {
            cp += static_cast<unsigned>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            cp += static_cast<unsigned>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            cp += static_cast<unsigned>(c - 'A' + 10);
        } else {
            return false;
        }
    }
    return true;
}

inline const char *readJsonString(const char *p, std::string &out) {
    out.clear();
    if (*p != '"') {
        return p;
    }
    ++p;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            ++p;
            switch (*p) {
            case '"':
            case '\\':
            case '/':
                out.push_back(*p);
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                unsigned cp = 0;
                if (std::strlen(p + 1) < 4 || !parseHex4(p + 1, cp)) {
                    appendUtf8(out, 0xFFFD);
                    break;
                }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    bool paired = false;
                    if (p[1] == '\\' && p[2] == 'u' &&
                        std::strlen(p + 3) >= 4) {
                        unsigned lo = 0;
                        if (parseHex4(p + 3, lo) && lo >= 0xDC00 &&
                            lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) +
                                 (lo - 0xDC00);
                            p += 6;
                            paired = true;
                        }
                    }
                    if (!paired) {
                        cp = 0xFFFD;
                    }
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    cp = 0xFFFD;
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                out.push_back(*p);
                break;
            }
            ++p;
        } else {
            out.push_back(*p++);
        }
    }
    if (*p == '"') {
        ++p;
    }
    return p;
}

struct Word {
    std::string text;
    bool join = false;
};

inline const char *skipWhitespace(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        ++p;
    }
    return p;
}

// Looks at the rest of the current flat word object for `"join":true`.
inline bool hasJoinFlag(const char *p) {
    while (*p && *p != '}' && *p != '{') {
        if (*p == '"') {
            std::string key;
            p = readJsonString(p, key);
            p = skipWhitespace(p);
            if (*p != ':') {
                continue;
            }
            p = skipWhitespace(p + 1);
            if (key == "join") {
                return p[0] == 't' && p[1] == 'r' && p[2] == 'u' &&
                       p[3] == 'e';
            }
            if (*p == '"') {
                std::string ignored;
                p = readJsonString(p, ignored);
            } else {
                while (*p && *p != ',' && *p != '}' && *p != '{') {
                    ++p;
                }
            }
        } else {
            ++p;
        }
    }
    return false;
}

// Extracts word objects from the JSON events emitted by tinyasr_file_next.
inline void parseWords(const char *json, std::vector<Word> &words) {
    const char *p = json;
    while (*p) {
        if (*p == '"') {
            std::string key;
            p = readJsonString(p, key);
            const char *q = skipWhitespace(p);
            if (key == "text" && *q == ':') {
                q = skipWhitespace(q + 1);
                if (*q == '"') {
                    Word word;
                    p = readJsonString(q, word.text);
                    word.join = hasJoinFlag(p);
                    words.push_back(std::move(word));
                    continue;
                }
            }
        } else {
            ++p;
        }
    }
}

inline void parseTexts(const char *json, std::vector<std::string> &words) {
    std::vector<Word> parsed;
    parseWords(json, parsed);
    words.reserve(words.size() + parsed.size());
    for (auto &word : parsed) {
        words.push_back(std::move(word.text));
    }
}

} // namespace tinyasr_json
