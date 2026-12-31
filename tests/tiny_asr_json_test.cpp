#include "tiny_asr_json.h"

#include <iostream>
#include <string>
#include <vector>

namespace {
int failures = 0;
void expectWords(const std::string &json,
                 const std::vector<std::string> &expected,
                 const std::string &label) {
    std::vector<std::string> words;
    tinyasr_json::parseTexts(json.c_str(), words);
    if (words != expected) {
        std::cerr << "FAIL: " << label << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    expectWords(R"([{"text":"hello","t0":0}])", {"hello"}, "one word");
    expectWords(R"([{"text":"hello"},{"text":"world"}])", {"hello", "world"},
                "two words");
    expectWords(R"([{"t0":1,"text":"a"},{"text":"b"},{"t1":2}])",
                {"a", "b"}, "key order");
    expectWords(R"([{"text":"say \"hi\"\n"}])", {"say \"hi\"\n"},
                "escapes");
    expectWords(R"([{"text":"\u0986"}])", {"\xE0\xA6\x86"}, "bmp unicode");
    expectWords(R"([{"text":"\uD83D\uDE00"}])", {"\xF0\x9F\x98\x80"},
                "surrogate pair");
    expectWords(R"([{"text":""}])", {""}, "empty text");
    expectWords(R"([{"other":"ignored"}])", {}, "ignore other keys");
    expectWords(R"([{"text":"A\u"}])", {"A\xEF\xBF\xBD"},
                "truncated unicode escape");
    expectWords(R"([{"text":"A\u12"}])",
                {"A\xEF\xBF\xBD" "12"}, "short unicode escape");
    expectWords(R"([{"text":"A\uD83D"}])", {"A\xEF\xBF\xBD"},
                "lone high surrogate");
    expectWords(R"([{"text":"A\uD83D\uDE"}])",
                {"A\xEF\xBF\xBD\xEF\xBF\xBD" "DE"},
                "truncated surrogate pair");
    expectWords(R"([{"text":"A\uDC00"}])", {"A\xEF\xBF\xBD"},
                "lone low surrogate");
    {
        std::vector<tinyasr_json::Word> words;
        tinyasr_json::parseWords(
            R"([{"text":"a"},{"text":"b","start":1,"join":true},{"text":"c","join":false}])",
            words);
        const std::vector<tinyasr_json::Word> expected = {
            {"a", false}, {"b", true}, {"c", false}};
        bool ok = words.size() == expected.size();
        for (size_t i = 0; ok && i < words.size(); ++i) {
            ok = words[i].text == expected[i].text &&
                 words[i].join == expected[i].join;
        }
        if (!ok) {
            std::cerr << "FAIL: join flag extraction\n";
            ++failures;
        }
    }
    if (failures == 0) {
        std::cout << "tiny_asr_json_test: OK\n";
    }
    return failures == 0 ? 0 : 1;
}
