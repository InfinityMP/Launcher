#include "core/games/AppTexts.h"

#include <algorithm>
#include <fstream>
#include <iterator>

#include "core/games/ApprovedMods.h"
#include "core/games/JsonRead.h"
#include "core/games/LiveLibrary.h"
#include "core/system/Sha256.h"

namespace infinity::core::games {

namespace {

constexpr size_t kLanguages = 64, kKey = 200, kText = 4000;

bool IsLanguage(std::string_view code) {
    return code.size() >= 2 && code.size() <= 16 && std::all_of(code.begin(), code.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    });
}

bool Control(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }

// A key that a line "key = text" can have.
bool IsKey(std::string_view key) {
    return !key.empty() && key.size() <= kKey && key.front() != '#' && key.front() != ' ' && key.back() != ' ' && key.find('=') == std::string_view::npos &&
           std::none_of(key.begin(), key.end(), Control);
}

} // namespace

std::optional<ApprovedFile> TextsFile(const std::string &manifest) {
    const json::Doc doc(manifest);
    yyjson_val *texts = json::Get(doc.Root(), "texts");
    if (!yyjson_is_obj(texts)) return std::nullopt;
    return ApprovedFile{"texts", json::Str(texts, "name"), json::U64(texts, "size"), json::Str(texts, "sha256")};
}

AppTexts ReadAppTexts(const std::string &text, std::string *wrong) {
    AppTexts out;
    const auto no = [&](const std::string &said) {
        if (wrong && wrong->empty()) *wrong = said;
    };
    std::string bytes = text; // plain JSON: no comments, as the infinity.json
    const std::unique_ptr<yyjson_doc, void (*)(yyjson_doc *)> doc(yyjson_read(bytes.data(), bytes.size(), 0), yyjson_doc_free);
    yyjson_val *root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (!yyjson_is_obj(root)) {
        no("the file of \"texts\" is not a JSON object");
        return out;
    }
    size_t i, n, j, m;
    yyjson_val *code, *words, *key, *value;
    yyjson_obj_foreach(root, i, n, code, words) {
        const std::string language = json::Str(code);
        if (!IsLanguage(language) || !yyjson_is_obj(words) || out.languages.size() >= kLanguages) {
            no("\"" + language + "\" in the file of \"texts\" is not a language with its texts");
            continue;
        }
        std::string &lines = out.languages[language];
        yyjson_obj_foreach(words, j, m, key, value) {
            const std::string_view k(yyjson_get_str(key), yyjson_get_len(key));
            if (!IsKey(k) || !yyjson_is_str(value) || yyjson_get_len(value) > kText) {
                no("\"" + std::string(k.substr(0, 80)) + "\" of \"" + language + "\" in the file of \"texts\" is not a text of at most 4000 bytes under a plain key");
                continue;
            }
            lines.append(k).append(" = ");
            for (const char c : std::string_view(yyjson_get_str(value), yyjson_get_len(value))) {
                if (c == '\n') lines += "\\n";
                else if (c == '\\') lines += "\\\\";
                else if (!Control(c)) lines += c;
            }
            lines += '\n';
        }
    }
    return out;
}

std::string CheckTexts(const ApprovedFile &named, const std::filesystem::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return "\"texts\" names " + named.name + ", which is not beside it";
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    system::Sha256 sha;
    sha.Update(text.data(), text.size());
    if (const std::string hash = sha.FinalHex(); text.size() != named.size || hash != named.sha256)
        return named.name + " is another file than \"texts\" says: it has the size " + std::to_string(text.size()) + " and the SHA-256 " + hash;
    std::string wrong;
    ReadAppTexts(text, &wrong);
    return wrong;
}

GameWords::GameWords(const LiveLibrary &live, const AppTextsByApp &texts) {
    for (const i18n::GameTextFile &f : live.packs.Texts()) words_[std::string(f.game)][std::string(f.code)].append(f.text).append("\n");
    for (const auto &[game, app] : live.described_by)
        if (const auto it = texts.find(app); it != texts.end())
            for (const auto &[code, lines] : it->second->languages) words_[game][code].append(lines);
}

std::vector<i18n::GameTextFile> GameWords::Files() const {
    std::vector<i18n::GameTextFile> out;
    for (const auto &[game, languages] : words_)
        for (const auto &[code, text] : languages) out.push_back({game, code, text});
    return out;
}

} // namespace infinity::core::games
