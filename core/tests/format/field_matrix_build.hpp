// Builds a project from the entries of the field matrix through the PUBLIC editor API (T010). Header only,
// C++11. See field_matrix.hpp for the identifiers.
#ifndef LOOMORA_TESTS_FORMAT_FIELD_MATRIX_BUILD_HPP
#define LOOMORA_TESTS_FORMAT_FIELD_MATRIX_BUILD_HPP

#include "field_matrix.hpp"
#include "fs_test_util.hpp"

namespace fm {

// ---- decoders of the binary entries of the matrix (written here, not with the library's codecs) ----

struct Sequence {
    std::vector<loomora_step> steps;
    bool levels;
    Sequence() : levels(false) {}
};

inline std::uint32_t get_varint(const Bytes &b, std::size_t &pos) {
    std::uint32_t v = 0;
    int shift = 0;
    for (;;) {
        REQUIRE(pos < b.size());
        const std::uint8_t c = b[pos++];
        v |= static_cast<std::uint32_t>(c & 0x7F) << shift;
        if ((c & 0x80) == 0)
            return v;
        shift += 7;
    }
}

inline Sequence decode_sequence(const Bytes &b) {
    Sequence s;
    REQUIRE(b.size() >= 11);
    REQUIRE(std::memcmp(&b[0], "LMSQ", 4) == 0);
    s.levels = (b[5] & 1) != 0;
    std::size_t pos = 6;
    const std::uint32_t count = get_varint(b, pos);
    for (std::uint32_t i = 0; i < count; ++i) {
        loomora_step st = loomora_step();
        st.nail = get_varint(b, pos);
        REQUIRE(pos < b.size());
        const std::uint8_t f = b[pos++];
        st.rotation = f & 1;
        st.type = (f >> 1) & 3;
        st.spool_index = f >> 3;
        if (st.spool_index == 31)
            st.spool_index = get_varint(b, pos);
        if (s.levels) {
            REQUIRE(pos < b.size());
            st.level = b[pos++];
        }
        s.steps.push_back(st);
    }
    return s;
}

struct Mesh {
    std::vector<float> xyz, normals, uvs;
    std::vector<std::uint32_t> abc;
    loomora_mesh_info info;
    Mesh() : info(loomora_mesh_info()) {}
};

inline std::uint64_t le(const Bytes &b, std::size_t pos, int n) {
    std::uint64_t v = 0;
    for (int i = n - 1; i >= 0; --i)
        v = (v << 8) | b[pos + static_cast<std::size_t>(i)];
    return v;
}
inline float le_float(const Bytes &b, std::size_t pos) {
    const std::uint32_t u = static_cast<std::uint32_t>(le(b, pos, 4));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

inline Mesh decode_mesh(const Bytes &b) {
    Mesh m;
    REQUIRE(b.size() >= 24);
    REQUIRE(std::memcmp(&b[0], "LMMS", 4) == 0);
    const unsigned flags = b[5];
    const std::uint64_t nv = le(b, 8, 8), nt = le(b, 16, 8);
    m.info.vertices = nv;
    m.info.triangles = nt;
    m.info.flags = flags;
    std::size_t pos = 24;
    for (std::uint64_t i = 0; i < nv * 3; ++i, pos += 4)
        m.xyz.push_back(le_float(b, pos));
    for (std::uint64_t i = 0; i < nt * 3; ++i, pos += 4)
        m.abc.push_back(static_cast<std::uint32_t>(le(b, pos, 4)));
    if (flags & 1)
        for (std::uint64_t i = 0; i < nv * 3; ++i, pos += 4)
            m.normals.push_back(le_float(b, pos));
    if (flags & 2)
        for (std::uint64_t i = 0; i < nv * 2; ++i, pos += 4)
            m.uvs.push_back(le_float(b, pos));
    return m;
}

// The nails of a nails.json: the structs, and the labels to set afterwards (a nail without label has none).
struct NailSet {
    std::vector<loomora_nail> nails;
    std::vector<std::pair<std::uint32_t, std::string> > labels;
};

inline NailSet nails_of(const Value &list) {
    NailSet s;
    for (Value::ConstValueIterator it = list.Begin(); it != list.End(); ++it) {
        const Value &n = *it;
        loomora_nail out = loomora_nail();
        out.id = n["id"].GetUint();
        const std::string kind = n["kind"].GetString();
        out.kind = kind == "boundary" ? 1 : kind == "exclusion_boundary" ? 2 : 3;
        out.x = n["x"].GetDouble();
        out.y = n["y"].GetDouble();
        out.diameter = n["diameter"].GetDouble();
        if (n.HasMember("z")) {
            out.flags = 1;
            out.z = n["z"].GetDouble();
            out.length = n["length"].GetDouble();
            out.side = std::string(n["side"].GetString()) == "exterior" ? 0 : 1;
            for (int k = 0; k < 3; ++k)
                out.axis[k] = static_cast<float>(n["axis"][static_cast<rapidjson::SizeType>(k)].GetDouble());
            out.face_triangle = n["face"]["triangle"].GetUint();
            out.face_u = static_cast<float>(n["face"]["u"].GetDouble());
            out.face_v = static_cast<float>(n["face"]["v"].GetDouble());
        }
        s.nails.push_back(out);
        if (n.HasMember("label"))
            s.labels.push_back(std::make_pair(out.id, std::string(n["label"].GetString())));
    }
    return s;
}

inline void uuid_random16(const std::string &uuid, std::uint8_t out[16]) {
    std::string hex;
    for (std::size_t i = 0; i < uuid.size(); ++i)
        if (uuid[i] != '-')
            hex += uuid[i];
    REQUIRE(hex.size() == 32);
    for (int i = 0; i < 16; ++i)
        out[i] = static_cast<std::uint8_t>(std::strtoul(hex.substr(static_cast<std::size_t>(i) * 2, 2).c_str(), nullptr, 16));
}

// The matrix frame "3d-min" has a mesh of 0 vertices and 0 triangles (the smallest value of the schema), which
// loomora_editor_frame_set_mesh refuses ("a mesh needs at least 3 vertices and 1 triangle"). It cannot be built
// through the editor, so the harness leaves it out of the project and of the expected content; the case
// field_matrix.mesh_empty keeps the gap visible (known failure, see the report of T010).
inline Entries buildable(const Entries &in) {
    Entries out = in;
    std::set<std::uint32_t> dropped;
    for (Entries::const_iterator it = in.begin(); it != in.end(); ++it) {
        const std::vector<std::string> t = split(it->first, '/');
        if (t.size() == 3 && t[0] == "frames" && t[2] == "mesh.bin") {
            const Mesh m = decode_mesh(it->second.bytes);
            if (m.info.vertices < 3 || m.info.triangles < 1)
                dropped.insert(undec(t[1]));
        }
    }
    for (Entries::const_iterator it = in.begin(); it != in.end(); ++it) {
        const std::vector<std::string> t = split(it->first, '/');
        if (t[0] == "frames" && t.size() > 1 && dropped.count(undec(t[1])))
            out.erase(it->first);
    }
    // The editor reads mesh.source.name with the limit of an item name (256 bytes) while the schema has no limit and
    // the reader accepts any length: the longest value the editor takes is the 256 first bytes. Known failure of
    // field_matrix.mesh_source_name_longest.
    for (Entries::iterator it = out.begin(); it != out.end(); ++it) {
        if (entry_kind(it->first) != "frame" || !it->second.doc->HasMember("mesh") || !(*it->second.doc)["mesh"].HasMember("source"))
            continue;
        const Value &name = (*it->second.doc)["mesh"]["source"]["name"];
        if (name.GetStringLength() <= 256)
            continue;
        it->second.doc = copy_of(*it->second.doc);
        Document &d = *it->second.doc;
        const std::string cut = std::string(d["mesh"]["source"]["name"].GetString(), 256);
        d["mesh"]["source"]["name"].SetString(cut.c_str(), 256, d.GetAllocator());
        it->second.bytes = to_bytes(dump(d));
    }
    // The editor requires a source picture for an image (loomora_editor_add_image), while source is optional in
    // image.json (the matrix "absent" case has none): in a full project the harness gives such an image a small
    // PNG source, and the expected content gets it too. Known failure of field_matrix.image_without_source.
    const bool full = in.count("manifest.json") && std::string((*in.find("manifest.json")->second.doc)["profile"].GetString()) == "full";
    for (Entries::const_iterator it = in.begin(); full && it != in.end(); ++it) {
        if (entry_kind(it->first) != "image" || it->second.doc->HasMember("source"))
            continue;
        const Value &d0 = *it->second.doc;
        const std::string entry = "images/" + dec(d0["id"].GetUint()) + "/source.png";
        Spec src;
        src.compare = "bytes";
        src.bytes = generated_png(d0["width_px"].GetUint(), d0["height_px"].GetUint(), 1);
        src.sha256 = sha_of(src.bytes);
        out[entry] = src;
        Spec &img = out[it->first];
        img.doc = copy_of(d0);
        Document &d = *img.doc;
        Document::AllocatorType &a = d.GetAllocator();
        Value ref(rapidjson::kObjectType);
        ref.AddMember("entry", Value(entry.c_str(), a), a);
        ref.AddMember("format", "png", a);
        ref.AddMember("size", static_cast<std::uint32_t>(src.bytes.size()), a);
        d.AddMember("source", ref, a);
        img.bytes = to_bytes(dump(d));
    }
    if (!dropped.empty() && out.count("manifest.json")) {
        Spec &m = out["manifest.json"];
        m.doc = copy_of(*m.doc);
        Document &d = *m.doc;
        Document::AllocatorType &a = d.GetAllocator();
        Value kept(rapidjson::kArrayType);
        for (Value::ValueIterator i = d["order"]["frames"].Begin(); i != d["order"]["frames"].End(); ++i)
            if (!dropped.count(i->GetUint()))
                kept.PushBack(i->GetUint(), a);
        d["order"]["frames"] = kept;
        d["counts"]["frames"].SetUint(kept.Size());
        m.bytes = to_bytes(dump(d));
    }
    return out;
}

inline Entries buildable_entries(const std::string &variant) { return buildable(Matrix::get().entries(variant)); }

// ---- the builder ----

class Builder {
  public:
    // `entries` are the entries of the matrix (or of a variant), with the identifiers of the matrix.
    explicit Builder(const Entries &entries) : entries_(entries), e_(nullptr), owned_(true) {}
    // Adds items to an editor that is not ours (reopened from a file the first Builder saved); `ids` is the
    // map of that first Builder, so that the references of a result resolve.
    Builder(const Entries &entries, loomora_editor *editor, const IdMaps &ids)
        : entries_(entries), e_(editor), owned_(false), ids_(ids) {}
    ~Builder() {
        if (e_ != nullptr && owned_)
            loomora_editor_close(e_);
    }
    loomora_editor *editor() const { return e_; }
    const IdMaps &ids() const { return ids_; }
    const Entries &entries() const { return entries_; }

    // Adds everything: the project, the items in the order of the manifest, the extension entries.
    void build_all() {
        manifest_ = copy_of(*spec("manifest.json").doc);
        const Value &man = *manifest_;
        std::uint8_t random[16];
        uuid_random16(man["project_id"].GetString(), random);
        REQUIRE(loomora_editor_create(random, man["title"].GetString(), man["created_at"].GetString(), &e_) == 0);
        static const char *names[5] = {"frames", "layouts", "images", "spools", "results"};
        static const int kinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE,
                                     LOOMORA_KIND_SPOOL, LOOMORA_KIND_RESULT};
        std::map<int, std::vector<std::uint32_t> > added;
        for (int k = 0; k < 5; ++k)
            added[kinds[k]] = add_order(man["order"][names[k]]);
        std::map<std::uint32_t, const Value *> spool_docs;
        const Value &spools = (*spec("spools.json").doc)["spools"];
        for (Value::ConstValueIterator it = spools.Begin(); it != spools.End(); ++it)
            spool_docs[(*it)["id"].GetUint()] = &*it;
        for (std::size_t i = 0; i < added[LOOMORA_KIND_SPOOL].size(); ++i)
            add_spool(*spool_docs[added[LOOMORA_KIND_SPOOL][i]], added[LOOMORA_KIND_SPOOL][i]);
        for (std::size_t i = 0; i < added[LOOMORA_KIND_FRAME].size(); ++i)
            add_frame(added[LOOMORA_KIND_FRAME][i]);
        for (std::size_t i = 0; i < added[LOOMORA_KIND_LAYOUT].size(); ++i)
            add_layout(added[LOOMORA_KIND_LAYOUT][i]);
        for (std::size_t i = 0; i < added[LOOMORA_KIND_IMAGE].size(); ++i)
            add_image(added[LOOMORA_KIND_IMAGE][i]);
        for (std::size_t i = 0; i < added[LOOMORA_KIND_RESULT].size(); ++i)
            add_result(added[LOOMORA_KIND_RESULT][i]);
        for (int k = 0; k < 5; ++k) {
            std::vector<std::uint32_t> order;
            const Value &o = man["order"][names[k]];
            for (Value::ConstValueIterator it = o.Begin(); it != o.End(); ++it)
                order.push_back(ids_.get(kinds[k], it->GetUint()));
            REQUIRE(loomora_editor_set_order(e_, kinds[k], order.empty() ? nullptr : &order[0], order.size()) == 0);
        }
        for (Entries::const_iterator it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->first == "compute.json")
                REQUIRE(loomora_editor_set_compute(e_, it->second.bytes.empty() ? nullptr : &it->second.bytes[0],
                                                   it->second.bytes.size()) == 0);
            else if (it->first.compare(0, 2, "x-") == 0)
                REQUIRE(loomora_editor_set_extension(e_, it->first.c_str(), it->second.bytes.empty() ? nullptr : &it->second.bytes[0],
                                                     it->second.bytes.size()) == 0);
        }
    }

    // ---- one item at a time (the matrix identifier says which entry holds it) ----
    std::uint32_t add_spool(const Value &doc, std::uint32_t matrix_id) {
        std::uint32_t id = 0;
        const std::string json = without(doc, "id");
        REQUIRE(loomora_editor_add_spool(e_, json.c_str(), &id) == 0);
        ids_.kind[LOOMORA_KIND_SPOOL][matrix_id] = id;
        return id;
    }
    std::uint32_t add_frame(std::uint32_t matrix_id) {
        const std::string base = "frames/" + dec(matrix_id) + "/";
        const Value &doc = *spec(base + "frame.json").doc;
        // The mesh object of the JSON only carries what the counts and flags of frame_set_mesh do not.
        Document d;
        d.CopyFrom(doc, d.GetAllocator());
        d.RemoveMember("id");
        if (d.HasMember("mesh")) {
            Value mesh(rapidjson::kObjectType);
            static const char *keep[4] = {"watertight", "manifold", "source", "construction"};
            for (int k = 0; k < 4; ++k)
                if (d["mesh"].HasMember(keep[k])) {
                    Value v;
                    v.CopyFrom(d["mesh"][keep[k]], d.GetAllocator());
                    mesh.AddMember(Value(keep[k], d.GetAllocator()), v, d.GetAllocator());
                }
            d["mesh"] = mesh;
        }
        std::uint32_t id = 0;
        const std::string json = dump(d);
        INFO("add_frame of the matrix frame " << matrix_id << ": " << json.substr(0, 300));
        REQUIRE(loomora_editor_add_frame(e_, json.c_str(), &id) == 0);
        ids_.kind[LOOMORA_KIND_FRAME][matrix_id] = id;
        if (entries_.count(base + "mesh.bin")) {
            const Mesh m = decode_mesh(spec(base + "mesh.bin").bytes);
            INFO("frame_set_mesh of the matrix frame " << matrix_id << " (" << m.info.vertices << " vertices, " << m.info.triangles
                                                       << " triangles, flags " << m.info.flags << ")");
            REQUIRE(loomora_editor_frame_set_mesh(e_, id, &m.info, m.xyz.empty() ? nullptr : &m.xyz[0],
                                                  m.abc.empty() ? nullptr : &m.abc[0],
                                                  m.normals.empty() ? nullptr : &m.normals[0],
                                                  m.uvs.empty() ? nullptr : &m.uvs[0]) == 0);
        }
        if (doc.HasMember("mesh") && doc["mesh"].HasMember("attached_source")) {
            const Bytes &src = spec(doc["mesh"]["attached_source"].GetString()).bytes;
            REQUIRE(loomora_editor_frame_set_attached_source(e_, id, doc["mesh"]["source"]["name"].GetString(), &src[0], src.size()) == 0);
        }
        return id;
    }
    std::uint32_t add_layout(std::uint32_t matrix_id) {
        // The entry of a layout lives under its frame: find it by the layout identifier.
        const std::string suffix = "/layouts/" + dec(matrix_id) + "/layout.json";
        std::string name;
        for (Entries::const_iterator it = entries_.begin(); it != entries_.end(); ++it)
            if (it->first.size() > suffix.size() && it->first.compare(it->first.size() - suffix.size(), suffix.size(), suffix) == 0 &&
                it->first.compare(0, 7, "frames/") == 0)
                name = it->first;
        REQUIRE_FALSE(name.empty());
        const Value &doc = *spec(name).doc;
        const std::string nails_name = name.substr(0, name.size() - 11) + "nails.json";
        const NailSet ns = nails_of((*spec(nails_name).doc)["nails"]);
        std::uint32_t id = 0;
        const std::string json = std::string("{\"name\":") + dump(doc["name"]) + "}";
        REQUIRE(loomora_editor_add_layout(e_, ids_.get(LOOMORA_KIND_FRAME, doc["frame"].GetUint()), json.c_str(),
                                          ns.nails.empty() ? nullptr : &ns.nails[0], ns.nails.size(), &id) == 0);
        ids_.kind[LOOMORA_KIND_LAYOUT][matrix_id] = id;
        for (std::size_t i = 0; i < ns.labels.size(); ++i)
            REQUIRE(loomora_editor_layout_set_label(e_, id, ns.labels[i].first, ns.labels[i].second.c_str()) == 0);
        return id;
    }
    std::uint32_t add_image(std::uint32_t matrix_id) {
        const Value &doc = *spec("images/" + dec(matrix_id) + "/image.json").doc;
        Bytes source, target;
        if (doc.HasMember("source"))
            source = spec(doc["source"]["entry"].GetString()).bytes;
        if (doc.HasMember("target"))
            target = spec(doc["target"]["entry"].GetString()).bytes;
        const Bytes thumb = spec(doc["thumbnail"]["entry"].GetString()).bytes;
        const std::string json = std::string("{\"name\":") + dump(doc["name"]) + ",\"color_mode\":" + dump(doc["color_mode"]) +
                                 ",\"shape\":" + dump(doc["shape"]) + ",\"width_px\":" + dump(doc["width_px"]) +
                                 ",\"height_px\":" + dump(doc["height_px"]) + "}";
        std::uint32_t id = 0;
        INFO("add_image of the matrix image " << matrix_id << ": " << json << ", source " << source.size() << " bytes, target " << target.size()
                                              << " bytes, thumbnail " << thumb.size() << " bytes");
        REQUIRE(loomora_editor_add_image(e_, json.c_str(), source.empty() ? nullptr : &source[0], source.size(), target.empty() ? nullptr : &target[0],
                                         target.size(), &thumb[0], thumb.size(), &id) == 0);
        ids_.kind[LOOMORA_KIND_IMAGE][matrix_id] = id;
        return id;
    }
    std::uint32_t add_result(std::uint32_t matrix_id) {
        const std::string base = "results/" + dec(matrix_id) + "/";
        const Value &doc = *spec(base + "result.json").doc;
        Document d;
        d.CopyFrom(doc, d.GetAllocator());
        d["frame"].SetUint(ids_.get(LOOMORA_KIND_FRAME, doc["frame"].GetUint()));
        d["layout"].SetUint(ids_.get(LOOMORA_KIND_LAYOUT, doc["layout"].GetUint()));
        for (Value::ValueIterator i = d["images"].Begin(); i != d["images"].End(); ++i)
            (*i)["image"].SetUint(ids_.get(LOOMORA_KIND_IMAGE, (*i)["image"].GetUint()));
        for (Value::ValueIterator i = d["spools"].Begin(); i != d["spools"].End(); ++i)
            (*i)["spool"].SetUint(ids_.get(LOOMORA_KIND_SPOOL, (*i)["spool"].GetUint()));
        d.RemoveMember("id");
        d.RemoveMember("steps");
        d.RemoveMember("thumbnail");
        d.RemoveMember("settings");
        const Sequence seq = decode_sequence(spec(base + "sequence.bin").bytes);
        const Bytes thumb = spec(base + "thumb.png").bytes;
        std::string settings;
        if (doc.HasMember("settings"))
            settings = to_string(spec(base + "settings.json").bytes);
        std::uint32_t id = 0;
        const std::string json = dump(d);
        REQUIRE(loomora_editor_add_result(e_, json.c_str(), seq.steps.empty() ? nullptr : &seq.steps[0], seq.steps.size(), &thumb[0],
                                          thumb.size(), settings.empty() ? nullptr : settings.c_str(), &id) == 0);
        ids_.kind[LOOMORA_KIND_RESULT][matrix_id] = id;
        return id;
    }

  private:
    const Spec &spec(const std::string &name) const {
        Entries::const_iterator it = entries_.find(name);
        REQUIRE(it != entries_.end());
        return it->second;
    }
    // Identifiers 0 and 4294967295 cannot come from the editor: add them last.
    static std::vector<std::uint32_t> add_order(const Value &order) {
        std::vector<std::uint32_t> ids;
        bool zero = false, top = false;
        for (Value::ConstValueIterator it = order.Begin(); it != order.End(); ++it) {
            const std::uint32_t v = it->GetUint();
            if (v == 0)
                zero = true;
            else if (v == 0xFFFFFFFFu)
                top = true;
            else
                ids.push_back(v);
        }
        std::sort(ids.begin(), ids.end());
        if (zero)
            ids.push_back(0);
        if (top)
            ids.push_back(0xFFFFFFFFu);
        return ids;
    }
    static std::string without(const Value &doc, const char *member) {
        Document d;
        d.CopyFrom(doc, d.GetAllocator());
        d.RemoveMember(member);
        return dump(d);
    }

    Entries entries_;
    loomora_editor *e_;
    bool owned_;
    IdMaps ids_;
    std::shared_ptr<Document> manifest_;
};

// A copy of `expected` with one member of one JSON entry changed (the edit that a test makes).
inline Entries with_member(const Entries &expected, const std::string &entry, const char *member, const std::string &value,
                    const char *array = nullptr, std::uint32_t array_id = 0, const char *id_member = nullptr) {
    Entries out = expected;
    Spec &s = out[entry];
    s.doc = copy_of(*s.doc);
    Value *target = s.doc.get();
    if (array != nullptr)
        for (Value::ValueIterator i = (*s.doc)[array].Begin(); i != (*s.doc)[array].End(); ++i)
            if ((*i)[id_member].GetUint() == array_id)
                target = &*i;
    (*target)[member].SetString(value.c_str(), static_cast<rapidjson::SizeType>(value.size()), s.doc->GetAllocator());
    s.bytes = to_bytes(dump(*s.doc));
    return out;
}

// ---- files ----

static const char kMatrixModified[] = "2026-11-17T09:30:00.5Z";

inline void free_report(loomora_report *r) {
    if (r != nullptr)
        loomora_report_free(r);
}

// Saves the editor to `path`; the warnings are not an error here.
inline void save_editor(loomora_editor *e, const std::string &path, const char *modified = kMatrixModified) {
    loomora_report *report = nullptr;
    const std::int32_t rc = loomora_editor_save_path(e, path.c_str(), modified, 0, nullptr, nullptr, &report);
    if (rc != 0 && report != nullptr) {
        for (std::int64_t i = 0; i < loomora_report_count(report); ++i) {
            Bytes text(512);
            const std::int64_t n = loomora_report_text(report, static_cast<std::size_t>(i), 3, &text[0], text.size());
            if (n > 0 && static_cast<std::size_t>(n) <= text.size())
                UNSCOPED_INFO("save: " << std::string(text.begin(), text.begin() + n));
        }
    }
    free_report(report);
    REQUIRE(rc == 0);
}

// The issues of a report, one per line: severity, code, entry, message.
inline std::string report_lines(const loomora_report *r) {
    std::string out;
    if (r == nullptr)
        return out;
    for (std::int64_t i = 0; i < loomora_report_count(r) && i < 20; ++i) {
        std::int32_t sev = 0, kind = 0;
        std::uint32_t id = 0;
        loomora_report_issue(r, static_cast<std::size_t>(i), &sev, &kind, &id);
        out += std::string("\n  ") + (sev == 2 ? "error" : "warning");
        for (int field = 1; field <= 3; ++field) {
            Bytes text(300);
            const std::int64_t n = loomora_report_text(r, static_cast<std::size_t>(i), field, &text[0], text.size());
            out += " | " + std::string(text.begin(), text.begin() + (n > 0 && n <= 300 ? n : 0));
        }
    }
    return out;
}

// A project open for reading.
class Opened {
  public:
    explicit Opened(const std::string &path) : p_(nullptr) {
        loomora_report *report = nullptr;
        const std::int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, &p_, &report);
        INFO("open " << path << ": " << rc << report_lines(report));
        free_report(report);
        REQUIRE(rc == 0);
        REQUIRE(p_ != nullptr);
    }
    ~Opened() { loomora_project_close(p_); }
    const loomora_project *get() const { return p_; }

  private:
    Opened(const Opened &);
    Opened &operator=(const Opened &);
    loomora_project *p_;
};

// An editor on a saved file.
class EditorOn {
  public:
    explicit EditorOn(const std::string &path) : e_(nullptr) {
        loomora_report *report = nullptr;
        const std::int32_t rc = loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e_, &report);
        free_report(report);
        REQUIRE(rc == 0);
    }
    ~EditorOn() { loomora_editor_close(e_); }
    loomora_editor *get() const { return e_; }

  private:
    EditorOn(const EditorOn &);
    EditorOn &operator=(const EditorOn &);
    loomora_editor *e_;
};

// The compressed side of a ZIP file: what a copy-through must keep (name -> method, CRC, compressed bytes).
struct ZipItem {
    std::uint16_t method;
    std::uint32_t crc;
    std::uint32_t usize;
    Bytes compressed;
    ZipItem() : method(0), crc(0), usize(0) {}
};
typedef std::map<std::string, ZipItem> Zip;

inline Zip read_zip(const Bytes &z) {
    Zip out;
    REQUIRE(z.size() > 22);
    std::size_t eocd = z.size() - 22;
    while (le(z, eocd, 4) != 0x06054b50u) {
        REQUIRE(eocd > 0);
        --eocd;
    }
    const std::size_t count = static_cast<std::size_t>(le(z, eocd + 10, 2));
    std::size_t pos = static_cast<std::size_t>(le(z, eocd + 16, 4));
    for (std::size_t i = 0; i < count; ++i) {
        REQUIRE(le(z, pos, 4) == 0x02014b50u);
        ZipItem item;
        item.method = static_cast<std::uint16_t>(le(z, pos + 10, 2));
        item.crc = static_cast<std::uint32_t>(le(z, pos + 16, 4));
        const std::size_t csize = static_cast<std::size_t>(le(z, pos + 20, 4));
        item.usize = static_cast<std::uint32_t>(le(z, pos + 24, 4));
        const std::size_t nlen = static_cast<std::size_t>(le(z, pos + 28, 2)), elen = static_cast<std::size_t>(le(z, pos + 30, 2)),
                          clen = static_cast<std::size_t>(le(z, pos + 32, 2));
        const std::size_t lho = static_cast<std::size_t>(le(z, pos + 42, 4));
        const std::string name(z.begin() + static_cast<std::ptrdiff_t>(pos + 46), z.begin() + static_cast<std::ptrdiff_t>(pos + 46 + nlen));
        REQUIRE(le(z, lho, 4) == 0x04034b50u);
        const std::size_t data = lho + 30 + static_cast<std::size_t>(le(z, lho + 26, 2)) + static_cast<std::size_t>(le(z, lho + 28, 2));
        REQUIRE(data + csize <= z.size());
        item.compressed.assign(z.begin() + static_cast<std::ptrdiff_t>(data), z.begin() + static_cast<std::ptrdiff_t>(data + csize));
        out[name] = item;
        pos += 46 + nlen + elen + clen;
    }
    return out;
}

inline Zip read_zip_file(const std::string &path) {
    Bytes b;
    REQUIRE(fstest::read_file(path, b));
    return read_zip(b);
}

inline bool same_stored(const ZipItem &a, const ZipItem &b) {
    return a.method == b.method && a.crc == b.crc && a.usize == b.usize && a.compressed == b.compressed;
}

} // namespace fm

#endif
