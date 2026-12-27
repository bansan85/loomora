// Field matrix harness (spec 004, T010 and T011): loads core/tests/format/field_matrix.json (written by
// tools/gen_field_matrix.py without any Loomora code), builds a project from it through the PUBLIC editor
// API, and compares what the reader gives back with the expected content, field by field. A difference
// names `kind.field`, as tools/gen_field_matrix.py --check does. Header only, C++11, Catch2 and RapidJSON.
//
// The editor allocates item identifiers itself (1, 2, 3, ... and never 0 or 0xFFFFFFFF), so the items whose
// matrix identifier is 0 or 4294967295 (the "min" and "max" rows) are added last and get the next identifiers;
// IdMaps remembers matrix identifier -> identifier in the project, and the expected content is rewritten
// with it before the comparison. Every other identifier is unchanged.
#ifndef LOOMORA_TESTS_FORMAT_FIELD_MATRIX_HPP
#define LOOMORA_TESTS_FORMAT_FIELD_MATRIX_HPP

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "../../include/loomora.h"
#include "format/sha256.hpp"

#ifndef FMT_FIELD_MATRIX
#define FMT_FIELD_MATRIX ""
#endif

namespace fm {

typedef std::vector<std::uint8_t> Bytes;
typedef rapidjson::Value Value;
typedef rapidjson::Document Document;

inline Bytes to_bytes(const std::string &s) { return Bytes(s.begin(), s.end()); }
inline std::string to_string(const Bytes &b) { return std::string(b.begin(), b.end()); }
inline std::string sha_of(const Bytes &b) { return loomora::format::sha256_hex(b.empty() ? static_cast<const void *>("") : static_cast<const void *>(&b[0]), b.size()); }

inline std::string dump(const Value &v) {
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    v.Accept(w);
    return std::string(sb.GetString(), sb.GetSize());
}

inline std::shared_ptr<Document> parse(const std::string &text) {
    std::shared_ptr<Document> d(new Document);
    d->Parse<rapidjson::kParseNanAndInfFlag>(text.c_str());
    return d;
}

inline std::shared_ptr<Document> copy_of(const Value &v) {
    std::shared_ptr<Document> d(new Document);
    d->CopyFrom(v, d->GetAllocator());
    return d;
}

inline Bytes base64_decode(const std::string &s) {
    static const char *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Bytes out;
    unsigned acc = 0;
    int bits = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '=')
            break;
        const char *p = std::strchr(alphabet, s[i]);
        REQUIRE(p != nullptr);
        acc = (acc << 6) | static_cast<unsigned>(p - alphabet);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return out;
}

// ---- the image the generator calls {"format":"png","width","height","channels"} (stored deflate blocks) ----

inline void be32(Bytes &b, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8)
        b.push_back(static_cast<std::uint8_t>(v >> s));
}
inline std::uint32_t crc32_of(const std::uint8_t *d, std::size_t n) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= d[i];
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
inline void png_chunk(Bytes &png, const char *type, const Bytes &data) {
    be32(png, static_cast<std::uint32_t>(data.size()));
    Bytes body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    be32(png, crc32_of(&body[0], body.size()));
}
inline Bytes generated_png(unsigned w, unsigned h, unsigned channels) {
    Bytes raw;
    for (unsigned y = 0; y < h; ++y) {
        raw.push_back(0);
        for (unsigned x = 0; x < w; ++x) {
            if (channels == 1) {
                raw.push_back(static_cast<std::uint8_t>((x * 7 + y * 3) & 255));
            } else {
                raw.push_back(static_cast<std::uint8_t>((x * 5 + y) & 255));
                raw.push_back(static_cast<std::uint8_t>((x + y * 5) & 255));
                raw.push_back(static_cast<std::uint8_t>((x * 3 + y * 3) & 255));
            }
        }
    }
    Bytes z;
    z.push_back(0x78);
    z.push_back(0x01);
    std::size_t pos = 0;
    do {
        const std::size_t n = raw.size() - pos > 65535 ? 65535 : raw.size() - pos;
        z.push_back(pos + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n & 0xFF));
        z.push_back(static_cast<std::uint8_t>(n >> 8));
        z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
        z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos), raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
    } while (pos < raw.size());
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    be32(z, (b << 16) | a);
    Bytes png;
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), sig, sig + 8);
    Bytes ihdr;
    be32(ihdr, w);
    be32(ihdr, h);
    ihdr.push_back(8);
    ihdr.push_back(channels == 1 ? 0 : 2);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    png_chunk(png, "IHDR", ihdr);
    png_chunk(png, "IDAT", z);
    png_chunk(png, "IEND", Bytes());
    return png;
}

// ---- the matrix ----

// One expected file entry.
struct Spec {
    std::string compare;            // "json", "bytes" or "thumbnail"
    Bytes bytes;                    // the content (a json entry: its compact text)
    std::string sha256;             // of the content as the generator wrote it
    std::shared_ptr<Document> doc;  // a json entry
};
typedef std::map<std::string, Spec> Entries;

inline Spec spec_from(const Value &v) {
    Spec s;
    REQUIRE(v.IsObject());
    s.compare = v["compare"].GetString();
    s.sha256 = v["sha256"].GetString();
    if (s.compare == "json") {
        s.doc = copy_of(v["json"]);
        s.bytes = to_bytes(dump(*s.doc));
    } else if (v.HasMember("base64")) {
        s.bytes = base64_decode(v["base64"].GetString());
    } else if (v.HasMember("text")) {
        s.bytes = to_bytes(v["text"].GetString());
    } else {
        const Value &g = v["generate"];
        REQUIRE(std::string(g["format"].GetString()) == "png");
        s.bytes = generated_png(g["width"].GetUint(), g["height"].GetUint(), g["channels"].GetUint());
    }
    return s;
}

class Matrix {
  public:
    static const Matrix &get() {
        static Matrix m;
        return m;
    }
    const Document &root() const { return root_; }
    // The expected entries of the base project ("matrix") or of a variant (see field_matrix.json "variants").
    Entries entries(const std::string &variant) const {
        Entries out;
        const Value &e = root_["entries"];
        for (Value::ConstMemberIterator it = e.MemberBegin(); it != e.MemberEnd(); ++it)
            out[it->name.GetString()] = spec_from(it->value);
        if (variant != "matrix") {
            REQUIRE(root_["variants"].HasMember(variant.c_str()));
            const Value &v = root_["variants"][variant.c_str()];
            for (Value::ConstValueIterator r = v["remove"].Begin(); r != v["remove"].End(); ++r)
                out.erase(r->GetString());
            for (Value::ConstMemberIterator it = v["replace"].MemberBegin(); it != v["replace"].MemberEnd(); ++it)
                out[it->name.GetString()] = spec_from(it->value);
        }
        return out;
    }
    std::vector<std::string> fields() const {
        std::vector<std::string> out;
        const Value &f = root_["fields"];
        for (Value::ConstValueIterator it = f.Begin(); it != f.End(); ++it)
            out.push_back(it->GetString());
        return out;
    }
    std::vector<std::string> variants() const {
        std::vector<std::string> out;
        const Value &v = root_["variants"];
        for (Value::ConstMemberIterator it = v.MemberBegin(); it != v.MemberEnd(); ++it)
            out.push_back(it->name.GetString());
        return out;
    }

  private:
    Matrix() {
        const std::string path = FMT_FIELD_MATRIX;
        REQUIRE_FALSE(path.empty());
        std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
        REQUIRE(in.is_open());
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        root_.Parse(text.c_str());
        REQUIRE_FALSE(root_.HasParseError());
    }
    Document root_;
};

// ---- identifiers ----

struct IdMaps {
    std::map<std::uint32_t, std::uint32_t> kind[8]; // index: LOOMORA_KIND_*
    std::uint32_t get(int k, std::uint32_t id) const {
        std::map<std::uint32_t, std::uint32_t>::const_iterator it = kind[k].find(id);
        return it == kind[k].end() ? id : it->second;
    }
};

inline std::vector<std::string> split(const std::string &s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += s[i];
        }
    }
    out.push_back(cur);
    return out;
}
inline std::string join(const std::vector<std::string> &v, char sep) {
    std::string s;
    for (std::size_t i = 0; i < v.size(); ++i)
        s += (i ? std::string(1, sep) : std::string()) + v[i];
    return s;
}
inline std::string dec(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%lu", static_cast<unsigned long>(v));
    return b;
}
inline std::uint32_t undec(const std::string &s) { return static_cast<std::uint32_t>(std::strtoul(s.c_str(), nullptr, 10)); }

// "frames/3/layouts/7/nails.json" with the identifiers of the project.
inline std::string map_name(const std::string &name, const IdMaps &ids) {
    std::vector<std::string> t = split(name, '/');
    if (t.size() >= 2 && t[0] == "frames") {
        t[1] = dec(ids.get(LOOMORA_KIND_FRAME, undec(t[1])));
        if (t.size() >= 4 && t[2] == "layouts")
            t[3] = dec(ids.get(LOOMORA_KIND_LAYOUT, undec(t[3])));
    } else if (t.size() >= 2 && t[0] == "images") {
        t[1] = dec(ids.get(LOOMORA_KIND_IMAGE, undec(t[1])));
        if (t.size() >= 4 && t[2] == "anchored")
            t[3] = dec(ids.get(LOOMORA_KIND_ANCHORED, undec(t[3])));
    } else if (t.size() >= 2 && t[0] == "results") {
        t[1] = dec(ids.get(LOOMORA_KIND_RESULT, undec(t[1])));
    }
    return join(t, '/');
}

// The kind of an entry for the names of the differences: manifest, frame, layout, nails, image, result,
// spools, jobs, settings, or "" (a binary or unknown entry).
inline std::string entry_kind(const std::string &name) {
    const std::vector<std::string> t = split(name, '/');
    const std::string &last = t.back();
    if (name == "manifest.json")
        return "manifest";
    if (name == "spools.json")
        return "spools";
    if (name == "compute.json")
        return "jobs";
    if (t[0] == "frames" && last == "frame.json" && t.size() == 3)
        return "frame";
    if (t[0] == "frames" && last == "layout.json")
        return "layout";
    if (t[0] == "frames" && last == "nails.json")
        return "nails";
    if (t[0] == "images" && last == "image.json")
        return "image";
    if (t[0] == "images" && t.size() == 5 && t[2] == "anchored" && last == "anchored.json")
        return "anchored";
    if (t[0] == "results" && last == "result.json")
        return "result";
    if (t[0] == "results" && last == "settings.json")
        return "settings";
    return "";
}

inline void set_uint(Value &obj, const char *key, std::uint32_t v) {
    if (obj.IsObject() && obj.HasMember(key))
        obj[key].SetUint(v);
}
inline void map_entry_member(Value &obj, const char *key, const IdMaps &ids, Document::AllocatorType &a) {
    if (obj.IsObject() && obj.HasMember(key) && obj[key].IsObject() && obj[key].HasMember("entry")) {
        const std::string mapped = map_name(obj[key]["entry"].GetString(), ids);
        obj[key]["entry"].SetString(mapped.c_str(), static_cast<rapidjson::SizeType>(mapped.size()), a);
    }
}

// The checked results of the export settings `settings` (manifest.json "export") with the
// identifiers `ids`.
inline void map_checked_results(Value &settings, const IdMaps &ids) {
    if (!settings.HasMember("transfer"))
        return;
    Value &checked = settings["transfer"]["checked"];
    for (Value::ValueIterator i = checked.Begin(); i != checked.End(); ++i)
        i->SetUint(ids.get(LOOMORA_KIND_RESULT, i->GetUint()));
}

// The expected entries of a project whose identifiers are `ids` (see the top of this file).
inline Entries remap(const Entries &in, const IdMaps &ids) {
    Entries out;
    for (Entries::const_iterator it = in.begin(); it != in.end(); ++it) {
        Spec s = it->second;
        const std::string kind = entry_kind(it->first);
        if (s.doc) {
            s.doc = copy_of(*s.doc);
            Document &d = *s.doc;
            Document::AllocatorType &a = d.GetAllocator();
            if (kind == "frame") {
                set_uint(d, "id", ids.get(LOOMORA_KIND_FRAME, d["id"].GetUint()));
                if (d.HasMember("mesh") && d["mesh"].HasMember("attached_source")) {
                    const std::string m = map_name(d["mesh"]["attached_source"].GetString(), ids);
                    d["mesh"]["attached_source"].SetString(m.c_str(), static_cast<rapidjson::SizeType>(m.size()), a);
                }
            } else if (kind == "layout") {
                set_uint(d, "id", ids.get(LOOMORA_KIND_LAYOUT, d["id"].GetUint()));
                set_uint(d, "frame", ids.get(LOOMORA_KIND_FRAME, d["frame"].GetUint()));
            } else if (kind == "image") {
                set_uint(d, "id", ids.get(LOOMORA_KIND_IMAGE, d["id"].GetUint()));
                map_entry_member(d, "source", ids, a);
                map_entry_member(d, "target", ids, a);
                map_entry_member(d, "thumbnail", ids, a);
            } else if (kind == "anchored") {
                set_uint(d, "id", ids.get(LOOMORA_KIND_ANCHORED, d["id"].GetUint()));
                set_uint(d, "image", ids.get(LOOMORA_KIND_IMAGE, d["image"].GetUint()));
            } else if (kind == "result") {
                set_uint(d, "id", ids.get(LOOMORA_KIND_RESULT, d["id"].GetUint()));
                set_uint(d, "frame", ids.get(LOOMORA_KIND_FRAME, d["frame"].GetUint()));
                if (d.HasMember("layout")) // an anchored result has no layout
                    set_uint(d, "layout", ids.get(LOOMORA_KIND_LAYOUT, d["layout"].GetUint()));
                for (Value::ValueIterator i = d["images"].Begin(); i != d["images"].End(); ++i)
                    set_uint(*i, "image", ids.get(LOOMORA_KIND_IMAGE, (*i)["image"].GetUint()));
                for (Value::ValueIterator i = d["spools"].Begin(); i != d["spools"].End(); ++i)
                    set_uint(*i, "spool", ids.get(LOOMORA_KIND_SPOOL, (*i)["spool"].GetUint()));
                map_entry_member(d, "thumbnail", ids, a);
                map_entry_member(d, "settings", ids, a);
            } else if (kind == "spools") {
                for (Value::ValueIterator i = d["spools"].Begin(); i != d["spools"].End(); ++i)
                    set_uint(*i, "id", ids.get(LOOMORA_KIND_SPOOL, (*i)["id"].GetUint()));
            } else if (kind == "manifest") {
                static const char *orders[5] = {"frames", "layouts", "images", "spools", "results"};
                static const int kinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE,
                                             LOOMORA_KIND_SPOOL, LOOMORA_KIND_RESULT};
                static const char *nexts[5] = {"frame", "layout", "image", "spool", "result"};
                for (int k = 0; k < 5; ++k) {
                    std::uint32_t top = 0;
                    Value &ord = d["order"][orders[k]];
                    for (Value::ValueIterator i = ord.Begin(); i != ord.End(); ++i) {
                        i->SetUint(ids.get(kinds[k], i->GetUint()));
                        top = std::max(top, i->GetUint());
                    }
                    d["next_id"][nexts[k]].SetUint(top + 1);
                }
                if (d.HasMember("export"))
                    map_checked_results(d["export"], ids);
            }
            s.bytes = to_bytes(dump(d));
        }
        out[map_name(it->first, ids)] = s;
    }
    return out;
}

// ---- reading the produced project ----

// What a reader gives for every entry name: the real reader, or a double wrapped around it.
struct Source {
    std::map<std::string, Bytes> data;
    bool read(const std::string &name, Bytes &out) const {
        std::map<std::string, Bytes>::const_iterator it = data.find(name);
        if (it == data.end())
            return false;
        out = it->second;
        return true;
    }
};

inline Bytes read_entry_bytes(const loomora_project *p, const std::string &name, bool *found = nullptr) {
    Bytes out;
    const std::int64_t n = loomora_project_entry_size(p, name.c_str());
    if (found != nullptr)
        *found = n >= 0;
    if (n <= 0)
        return out;
    out.resize(static_cast<std::size_t>(n));
    REQUIRE(loomora_project_read_entry(p, name.c_str(), 0, &out[0], out.size()) == n);
    return out;
}

inline Bytes manifest_bytes(const loomora_project *p) {
    const std::int64_t n = loomora_project_manifest(p, nullptr, 0);
    REQUIRE(n > 0);
    Bytes b(static_cast<std::size_t>(n));
    REQUIRE(loomora_project_manifest(p, &b[0], b.size()) == n);
    return b;
}

// Every entry of an open project: mimetype, manifest.json and the entries the manifest lists.
inline Source read_all(const loomora_project *p) {
    Source s;
    s.data["manifest.json"] = manifest_bytes(p);
    bool found = false;
    s.data["mimetype"] = read_entry_bytes(p, "mimetype", &found);
    if (!found)
        s.data.erase("mimetype");
    std::shared_ptr<Document> m = parse(to_string(s.data["manifest.json"]));
    REQUIRE(m->IsObject());
    REQUIRE(m->HasMember("entries"));
    const Value &e = (*m)["entries"];
    for (Value::ConstMemberIterator it = e.MemberBegin(); it != e.MemberEnd(); ++it) {
        Bytes b = read_entry_bytes(p, it->name.GetString(), &found);
        REQUIRE(found);
        s.data[it->name.GetString()] = b;
    }
    return s;
}

// ---- the comparison ----

struct Failure {
    std::string key;  // kind.field, array positions as [], free object keys as *
    std::string what;
};
typedef std::vector<Failure> Failures;
typedef std::set<std::string> Ignore;

inline std::string short_text(const Value &v) {
    std::string s = dump(v);
    return s.size() <= 60 ? s : s.substr(0, 57) + "...";
}
inline const char *type_name(const Value &v) {
    if (v.IsBool())
        return "a boolean";
    if (v.IsObject())
        return "an object";
    if (v.IsArray())
        return "an array";
    if (v.IsString())
        return "a string";
    if (v.IsNull())
        return "null";
    return "a number";
}
inline bool same_value(const Value &a, const Value &b) {
    if (a.IsBool() || b.IsBool())
        return a.IsBool() && b.IsBool() && a.GetBool() == b.GetBool();
    if (a.IsNumber() && b.IsNumber())
        return a.GetDouble() == b.GetDouble();
    if (a.IsString() && b.IsString())
        return std::strcmp(a.GetString(), b.GetString()) == 0 && a.GetStringLength() == b.GetStringLength();
    return a.IsNull() && b.IsNull();
}

// "frame.outline.polyline[2][0]" -> "frame.outline.polyline[][]". The item ids of jobs.json
// (layouts, images, anchored, strings) -> *.
inline std::string normal_key(const std::string &kind, const std::string &path) {
    std::string out;
    std::size_t i = 0;
    while (i < path.size()) {
        if (path[i] == '[') {
            const std::size_t close = path.find(']', i);
            out += "[]";
            i = close + 1;
        } else {
            out += path[i++];
        }
    }
    if (kind == "jobs") {
        std::vector<std::string> t = split(out, '.');
        if (t.size() >= 2 &&
            (t[0] == "layouts" || t[0] == "images" || t[0] == "anchored" || t[0] == "strings"))
            t[1] = "*";
        out = join(t, '.');
    }
    return out.empty() ? kind : kind + "." + out;
}

struct Context {
    const Source *source;
    const Ignore *ignore;
};


// Optional members the writer always writes with their default, or leaves out: absent equals the default
// (data-model.md: has_uvs false, domain exterior, no params is an empty object).
inline const char *default_of(const std::string &key) {
    if (key == "frame.mesh.has_uvs")
        return "false";
    if (key == "spool.domain")
        return "\"exterior\"";
    if (key == "frame.exclusions[].params" || key == "frame.outline.params")
        return "{}";
    return nullptr;
}
inline bool is_default(const std::string &key, const Value &v) {
    const char *d = default_of(key);
    if (d == nullptr)
        return false;
    std::shared_ptr<Document> dd = parse(d);
    return same_value(*dd, v) || (dd->IsObject() && v.IsObject() && v.MemberCount() == 0);
}

// An entry reference ({"entry", and optionally "format" and "size"}): the writer derives format and size from
// the image it stores, so they may be absent; when present they must describe the entry.
inline bool is_entry_ref(const Value &v) { return v.IsObject() && v.HasMember("entry") && v["entry"].IsString(); }

inline const char *sniff_format(const Bytes &b) {
    static const std::uint8_t png[4] = {0x89, 'P', 'N', 'G'};
    if (b.size() >= 4 && std::memcmp(&b[0], png, 4) == 0)
        return "png";
    if (b.size() >= 3 && b[0] == 0xFF && b[1] == 0xD8)
        return "jpeg";
    if (b.size() >= 12 && std::memcmp(&b[0], "RIFF", 4) == 0 && std::memcmp(&b[8], "WEBP", 4) == 0)
        return "webp";
    return "";
}

inline void compare_json(const Value &exp, const Value &act, const std::string &path, const std::string &kind,
                         const Context &ctx, Failures &fails, bool top = true) {
    const std::string key = path.empty() ? kind : normal_key(kind, path);
    if (!path.empty() && ctx.ignore->count(key))
        return;
    if (exp.IsObject()) {
        if (!act.IsObject()) {
            fails.push_back(Failure{key, std::string("expected an object, got ") + type_name(act)});
            return;
        }
        const bool ref = is_entry_ref(exp) && is_entry_ref(act);
        for (Value::ConstMemberIterator it = exp.MemberBegin(); it != exp.MemberEnd(); ++it) {
            const std::string k = it->name.GetString();
            const std::string p = path.empty() ? k : path + "." + k;
            const std::string fk = normal_key(kind, p);
            if (top && kind == "manifest" && k == "entries")
                continue;
            if (ref && (k == "format" || k == "size"))
                continue; // derived, checked below
            if (!act.HasMember(k.c_str())) {
                if (!ctx.ignore->count(fk) && !is_default(fk, it->value))
                    fails.push_back(Failure{fk, "missing (expected " + short_text(it->value) + ")"});
                continue;
            }
            compare_json(it->value, act[k.c_str()], p, kind, ctx, fails, false);
        }
        for (Value::ConstMemberIterator it = act.MemberBegin(); it != act.MemberEnd(); ++it) {
            const std::string k = it->name.GetString();
            if (top && kind == "manifest" && k == "entries")
                continue;
            if (ref && (k == "format" || k == "size"))
                continue;
            if (!exp.HasMember(k.c_str())) {
                const std::string fk = normal_key(kind, path.empty() ? k : path + "." + k);
                if (!ctx.ignore->count(fk) && !is_default(fk, it->value))
                    fails.push_back(Failure{fk, "unexpected field (value " + short_text(it->value) + ")"});
            }
        }
        if (ref) {
            Bytes held;
            if (ctx.source->read(act["entry"].GetString(), held)) {
                const std::string sk = normal_key(kind, path + ".size"), fk = normal_key(kind, path + ".format");
                if (act.HasMember("size") && !ctx.ignore->count(sk) &&
                    !(act["size"].IsNumber() && act["size"].GetDouble() == static_cast<double>(held.size())))
                    fails.push_back(Failure{sk, "says " + short_text(act["size"]) + " bytes, the entry " + act["entry"].GetString() +
                                                    " holds " + dec(static_cast<std::uint32_t>(held.size()))});
                if (act.HasMember("format") && !ctx.ignore->count(fk) &&
                    !(act["format"].IsString() && std::string(act["format"].GetString()) == sniff_format(held)))
                    fails.push_back(Failure{fk, "says " + short_text(act["format"]) + ", the entry " + act["entry"].GetString() +
                                                    " is " + sniff_format(held)});
            } else if (act.HasMember("size") || act.HasMember("format")) {
                fails.push_back(Failure{normal_key(kind, path), std::string("entry ") + act["entry"].GetString() + " not found"});
            }
        }
    } else if (exp.IsArray()) {
        if (!act.IsArray()) {
            fails.push_back(Failure{key, std::string("expected an array, got ") + type_name(act)});
            return;
        }
        if (exp.Size() != act.Size()) {
            fails.push_back(Failure{key, "expected " + dec(exp.Size()) + " items, got " + dec(act.Size())});
            return;
        }
        if (key == "manifest.required_features") {
            // A set of names: the order is not part of the content.
            for (rapidjson::SizeType i = 0; i < exp.Size(); ++i) {
                bool found = false;
                for (rapidjson::SizeType j = 0; j < act.Size(); ++j)
                    found = found || same_value(exp[i], act[j]);
                if (!found)
                    fails.push_back(Failure{key + "[]", "missing " + short_text(exp[i])});
            }
            for (rapidjson::SizeType j = 0; j < act.Size(); ++j) {
                bool found = false;
                for (rapidjson::SizeType i = 0; i < exp.Size(); ++i)
                    found = found || same_value(exp[i], act[j]);
                if (!found)
                    fails.push_back(Failure{key + "[]", "unexpected " + short_text(act[j])});
            }
            return;
        }
        for (rapidjson::SizeType i = 0; i < exp.Size(); ++i)
            compare_json(exp[i], act[i], path + "[" + dec(i) + "]", kind, ctx, fails, false);
    } else if (!same_value(exp, act)) {
        fails.push_back(Failure{key, "expected " + short_text(exp) + ", got " + short_text(act)});
    }
}

inline bool png_dims(const Bytes &b, std::uint32_t *w, std::uint32_t *h) {
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (b.size() < 24 || std::memcmp(&b[0], sig, 8) != 0 || std::memcmp(&b[12], "IHDR", 4) != 0)
        return false;
    *w = (static_cast<std::uint32_t>(b[16]) << 24) | (static_cast<std::uint32_t>(b[17]) << 16) |
         (static_cast<std::uint32_t>(b[18]) << 8) | b[19];
    *h = (static_cast<std::uint32_t>(b[20]) << 24) | (static_cast<std::uint32_t>(b[21]) << 16) |
         (static_cast<std::uint32_t>(b[22]) << 8) | b[23];
    return true;
}

// The nails and the spools are arrays inside one entry: each element is compared as an item of its own
// kind ("nail.x", "spool.name"), the way the field list of the matrix names them.
inline void compare_items(const Value &exp_items, const Value &act_items, const std::string &kind, const Context &ctx,
                          Failures &fails, const std::string &entry) {
    if (!act_items.IsArray()) {
        fails.push_back(Failure{kind, entry + ": the list is missing or is not an array"});
        return;
    }
    if (exp_items.Size() != act_items.Size()) {
        fails.push_back(Failure{kind, entry + ": expected " + dec(exp_items.Size()) + " items, got " + dec(act_items.Size())});
        return;
    }
    for (rapidjson::SizeType i = 0; i < exp_items.Size(); ++i)
        compare_json(exp_items[i], act_items[i], "", kind, ctx, fails, false);
}

// Compares the entries a reader gave with the expected ones. `ignore` holds kind.field names the producer
// sets by itself.
inline Failures compare(const Entries &expected, const Source &actual, const Ignore &ignore, bool complete = true) {
    Failures fails;
    Context ctx = {&actual, &ignore};
    for (Entries::const_iterator it = expected.begin(); it != expected.end(); ++it) {
        const std::string &name = it->first;
        const Spec &spec = it->second;
        Bytes got;
        if (!actual.read(name, got)) {
            fails.push_back(Failure{"entry", name + ": missing entry"});
            continue;
        }
        Failures local;
        if (spec.compare == "json") {
            std::shared_ptr<Document> d = parse(to_string(got));
            if (d->HasParseError()) {
                fails.push_back(Failure{"entry", name + ": not valid JSON"});
                continue;
            }
            const std::string kind = entry_kind(name);
            if (kind == "nails") {
                compare_items((*spec.doc)["nails"], d->IsObject() && d->HasMember("nails") ? (*d)["nails"] : *d, "nail", ctx, local, name);
            } else if (kind == "spools") {
                compare_items((*spec.doc)["spools"], d->IsObject() && d->HasMember("spools") ? (*d)["spools"] : *d, "spool", ctx, local, name);
            } else {
                compare_json(*spec.doc, *d, "", kind.empty() ? "entry" : kind, ctx, local);
            }
            if (kind == "manifest" && d->IsObject()) {
                std::set<std::string> want;
                for (Entries::const_iterator e = expected.begin(); e != expected.end(); ++e)
                    if (e->first != "mimetype" && e->first != "manifest.json")
                        want.insert(e->first);
                if (!d->HasMember("entries") || !(*d)["entries"].IsObject()) {
                    local.push_back(Failure{"manifest.entries", "missing or not an object"});
                } else {
                    const Value &have = (*d)["entries"];
                    std::set<std::string> listed;
                    for (Value::ConstMemberIterator e = have.MemberBegin(); e != have.MemberEnd(); ++e) {
                        const std::string en = e->name.GetString();
                        listed.insert(en);
                        if (!want.count(en)) {
                            local.push_back(Failure{"manifest.entries", "lists unexpected entry " + en});
                            continue;
                        }
                        if (!e->value.IsObject()) {
                            local.push_back(Failure{"manifest.entries.*", en + ": not an object"});
                            continue;
                        }
                        Bytes data;
                        if (!actual.read(en, data))
                            continue;
                        if (!e->value.HasMember("size") || !e->value["size"].IsNumber() ||
                            e->value["size"].GetDouble() != static_cast<double>(data.size()))
                            local.push_back(Failure{"manifest.entries.*.size", en + ": differs from the size of the entry"});
                        if (!e->value.HasMember("sha256") || !e->value["sha256"].IsString() ||
                            e->value["sha256"].GetString() != sha_of(data))
                            local.push_back(Failure{"manifest.entries.*.sha256", en + ": differs from the content of the entry"});
                    }
                    for (std::set<std::string>::const_iterator w = want.begin(); w != want.end(); ++w)
                        if (!listed.count(*w))
                            local.push_back(Failure{"manifest.entries", "does not list " + *w});
                }
            }
        } else if (spec.compare == "thumbnail") {
            std::uint32_t w = 0, h = 0;
            if (!png_dims(got, &w, &h))
                local.push_back(Failure{"entry", name + ": is not a PNG file"});
            else if (std::max(w, h) > 256 || got.size() > 65536)
                local.push_back(Failure{"entry", name + ": thumbnail over the limits"});
        } else if (sha_of(got) != spec.sha256 && got != spec.bytes) {
            local.push_back(Failure{"entry", name + ": content differs (sha256 " + sha_of(got).substr(0, 12) +
                                                 ", expected " + spec.sha256.substr(0, 12) + ")"});
        }
        for (std::size_t i = 0; i < local.size(); ++i) {
            if (local[i].key == "entry")
                fails.push_back(local[i]);
            else
                fails.push_back(Failure{local[i].key, name + ": " + local[i].what});
        }
    }
    for (std::map<std::string, Bytes>::const_iterator it = actual.data.begin(); complete && it != actual.data.end(); ++it)
        if (!expected.count(it->first))
            fails.push_back(Failure{"entry", it->first + ": unexpected entry"});
    return fails;
}

inline std::string describe(const Failures &f) {
    std::string s;
    for (std::size_t i = 0; i < f.size() && i < 400; ++i)
        s += "\n  " + f[i].key + ": " + f[i].what;
    if (f.size() > 40)
        s += "\n  ... and " + dec(static_cast<std::uint32_t>(f.size() - 40)) + " more";
    return s;
}

// The differences a producer makes on its own: the C API has no way to set the generator or the extensions
// object of the manifest (see the report of T010), everything else is compared.
inline Ignore producer_ignore() {
    Ignore ig;
    ig.insert("manifest.generator");
    ig.insert("manifest.generator.application");
    ig.insert("manifest.generator.version");
    ig.insert("manifest.generator.platform");
    ig.insert("manifest.generator.architecture");
    ig.insert("manifest.extensions");
    return ig;
}

} // namespace fm

#endif
