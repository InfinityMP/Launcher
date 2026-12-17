#pragma once

// Small readers over yyjson for the games' data files: a missing or mistyped key reads as empty, never fails.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <yyjson.h>

namespace infinity::core::games::json {

inline yyjson_val *Get(yyjson_val *obj, const char *key) { return yyjson_is_obj(obj) ? yyjson_obj_get(obj, key) : nullptr; }

inline std::string Str(yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    return s ? s : "";
}
inline std::string Str(yyjson_val *obj, const char *key) { return Str(Get(obj, key)); }

inline bool Bool(yyjson_val *obj, const char *key, bool fallback = false) {
    yyjson_val *v = Get(obj, key);
    return yyjson_is_bool(v) ? yyjson_get_bool(v) : fallback;
}

inline double Num(yyjson_val *obj, const char *key, double fallback = 0) {
    yyjson_val *v = Get(obj, key);
    return yyjson_is_num(v) ? yyjson_get_num(v) : fallback;
}

inline uint64_t U64(yyjson_val *obj, const char *key) {
    yyjson_val *v = Get(obj, key);
    if (yyjson_is_uint(v)) return yyjson_get_uint(v);
    if (yyjson_is_num(v) && yyjson_get_num(v) > 0) return static_cast<uint64_t>(yyjson_get_num(v));
    return 0;
}

// A string, or an array of strings (other items skipped).
inline std::vector<std::string> Strings(yyjson_val *v) {
    std::vector<std::string> out;
    if (yyjson_is_str(v)) out.push_back(Str(v));
    if (!yyjson_is_arr(v)) return out;
    size_t i, n;
    yyjson_val *item;
    yyjson_arr_foreach(v, i, n, item) if (yyjson_is_str(item)) out.push_back(Str(item));
    return out;
}
inline std::vector<std::string> Strings(yyjson_val *obj, const char *key) { return Strings(Get(obj, key)); }

// An object of strings (numbers and booleans written as text).
inline std::map<std::string, std::string> Map(yyjson_val *v) {
    std::map<std::string, std::string> out;
    if (!yyjson_is_obj(v)) return out;
    size_t i, n;
    yyjson_val *key, *val;
    yyjson_obj_foreach(v, i, n, key, val) {
        if (yyjson_is_str(val)) out[Str(key)] = Str(val);
        else if (yyjson_is_bool(val)) out[Str(key)] = yyjson_get_bool(val) ? "true" : "false";
        else if (yyjson_is_int(val)) out[Str(key)] = std::to_string(yyjson_get_sint(val));
        else if (yyjson_is_num(val)) out[Str(key)] = std::to_string(yyjson_get_num(val));
    }
    return out;
}
inline std::map<std::string, std::string> Map(yyjson_val *obj, const char *key) { return Map(Get(obj, key)); }

// Recomp Launcher's "places": paths as strings or {"path": ...} objects.
inline std::vector<std::string> Places(yyjson_val *v) {
    std::vector<std::string> out;
    if (yyjson_is_str(v)) out.push_back(Str(v));
    if (yyjson_is_obj(v)) out.push_back(Str(v, "path"));
    if (!yyjson_is_arr(v)) return out;
    size_t i, n;
    yyjson_val *item;
    yyjson_arr_foreach(v, i, n, item) {
        if (yyjson_is_str(item)) out.push_back(Str(item));
        else if (yyjson_is_obj(item) && !Str(item, "path").empty()) out.push_back(Str(item, "path"));
    }
    return out;
}

// A parsed document, freed with its owner.
class Doc {
  public:
    explicit Doc(std::string_view text)
        : doc_(yyjson_read(text.data(), text.size(), YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_COMMENTS)) {}
    ~Doc() { yyjson_doc_free(doc_); }
    Doc(const Doc &) = delete;
    Doc &operator=(const Doc &) = delete;
    yyjson_val *Root() const { return doc_ ? yyjson_doc_get_root(doc_) : nullptr; }

  private:
    yyjson_doc *doc_;
};

} // namespace infinity::core::games::json
