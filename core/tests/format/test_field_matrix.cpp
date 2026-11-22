// T010, spec 004 (FR-007 to FR-010, FR-013, FR-038 to FR-041, SC-001): the field matrix against the backend.
// The project is built from core/tests/format/field_matrix.json (written by tools/gen_field_matrix.py, not by
// Loomora code) through the public editor API, saved, reloaded with the reader and compared field by field;
// a difference names `kind.field`. See field_matrix.hpp for the identifiers of the items 0 and 4294967295.
#include "field_matrix_build.hpp"

#include <functional>
#include <initializer_list>

using namespace fm;

namespace {

void expect_clean(const Failures &f) {
    INFO(describe(f));
    CHECK(f.empty());
}

Failure fail(const std::string &key, const std::string &what) {
    Failure f;
    f.key = key;
    f.what = what;
    return f;
}

// The matrix built through the editor and saved.
struct Saved {
    fstest::ScratchDir dir;
    Builder builder;
    std::string path;
    Entries expected; // with the identifiers of the project
    explicit Saved(const std::string &variant = "matrix", const std::string &file = "a.loomora")
        : dir("fmatrix"), builder(buildable_entries(variant)), path(dir.file(file)) {
        builder.build_all();
        save_editor(builder.editor(), path, (*builder.entries().find("manifest.json")->second.doc)["modified_at"].GetString());
        expected = remap(builder.entries(), builder.ids());
    }
};

Failures compare_file(const std::string &path, const Entries &expected, const Ignore &ignore, bool complete = true) {
    Opened o(path);
    return compare(expected, read_all(o.get()), ignore, complete);
}

// ---- what a reader gives through the range functions, against the expected entries ----

void check_nail(Failures &f, const std::string &where, const loomora_nail &got, const loomora_nail &want, bool label_want,
                const std::string &label_got, const std::string &label_want_text) {
    if (got.id != want.id)
        f.push_back(fail("nail.id", where));
    if (got.kind != want.kind)
        f.push_back(fail("nail.kind", where));
    if (got.x != want.x)
        f.push_back(fail("nail.x", where));
    if (got.y != want.y)
        f.push_back(fail("nail.y", where));
    if (got.diameter != want.diameter)
        f.push_back(fail("nail.diameter", where));
    if ((got.flags & 1) != (want.flags & 1))
        f.push_back(fail("nail.z", where + ": 3D fields present or absent"));
    if (want.flags & 1) {
        if (got.z != want.z)
            f.push_back(fail("nail.z", where));
        if (got.length != want.length)
            f.push_back(fail("nail.length", where));
        if (got.side != want.side)
            f.push_back(fail("nail.side", where));
        for (int k = 0; k < 3; ++k)
            if (got.axis[k] != want.axis[k])
                f.push_back(fail("nail.axis", where));
        if (got.face_triangle != want.face_triangle)
            f.push_back(fail("nail.face.triangle", where));
        if (got.face_u != want.face_u)
            f.push_back(fail("nail.face.u", where));
        if (got.face_v != want.face_v)
            f.push_back(fail("nail.face.v", where));
    }
    if (((got.flags & 2) != 0) != label_want)
        f.push_back(fail("nail.label", where + ": label present or absent"));
    else if (label_want && label_got != label_want_text)
        f.push_back(fail("nail.label", where + ": differs"));
}

Failures check_reader(const loomora_project *p, const Entries &expected) {
    Failures f;
    const Source held = read_all(p);
    for (Entries::const_iterator it = expected.begin(); it != expected.end(); ++it) {
        const std::string kind = entry_kind(it->first);
        const std::vector<std::string> t = split(it->first, '/');
        if (kind == "nails") {
            const std::uint32_t layout = undec(t[3]);
            const NailSet ns = nails_of((*it->second.doc)["nails"]);
            if (loomora_layout_nail_count(p, layout) != static_cast<std::int64_t>(ns.nails.size())) {
                f.push_back(fail("layout.nail_count", it->first));
                continue;
            }
            std::vector<loomora_nail> got(ns.nails.size());
            if (!got.empty() && loomora_layout_read_nails(p, layout, 0, got.size(), &got[0]) != static_cast<std::int64_t>(got.size())) {
                f.push_back(fail("nail.id", it->first + ": range read"));
                continue;
            }
            for (std::size_t i = 0; i < got.size(); ++i) {
                std::string label;
                std::string want_label;
                bool has = false;
                for (std::size_t k = 0; k < ns.labels.size(); ++k)
                    if (ns.labels[k].first == ns.nails[i].id) {
                        has = true;
                        want_label = ns.labels[k].second;
                    }
                if (got[i].flags & 2) {
                    Bytes buf(2048);
                    const std::int64_t n = loomora_layout_nail_label(p, layout, got[i].id, &buf[0], buf.size());
                    if (n >= 0 && static_cast<std::size_t>(n) <= buf.size())
                        label.assign(buf.begin(), buf.begin() + n);
                }
                check_nail(f, it->first + " nail " + dec(got[i].id), got[i], ns.nails[i], has, label, want_label);
            }
        } else if (kind == "result") {
            const std::uint32_t id = (*it->second.doc)["id"].GetUint();
            const std::string base = "results/" + dec(id) + "/";
            const Sequence seq = decode_sequence(expected.find(base + "sequence.bin")->second.bytes);
            if (loomora_result_step_count(p, id) != static_cast<std::int64_t>(seq.steps.size())) {
                f.push_back(fail("result.steps", it->first));
                continue;
            }
            std::vector<loomora_step> got(seq.steps.size());
            if (!got.empty() && loomora_result_read_steps(p, id, 0, got.size(), &got[0]) != static_cast<std::int64_t>(got.size())) {
                f.push_back(fail("result.steps", it->first + ": range read"));
                continue;
            }
            for (std::size_t i = 0; i < got.size(); ++i)
                if (got[i].nail != seq.steps[i].nail || got[i].spool_index != seq.steps[i].spool_index ||
                    got[i].rotation != seq.steps[i].rotation || got[i].type != seq.steps[i].type ||
                    got[i].level != seq.steps[i].level)
                    f.push_back(fail("result.steps", it->first + ": step " + dec(static_cast<std::uint32_t>(i)) + " differs"));
        } else if (kind == "frame" && it->second.doc->HasMember("mesh") && expected.count("frames/" + dec((*it->second.doc)["id"].GetUint()) + "/mesh.bin")) {
            const std::uint32_t id = (*it->second.doc)["id"].GetUint();
            const Mesh m = decode_mesh(expected.find("frames/" + dec(id) + "/mesh.bin")->second.bytes);
            loomora_mesh_info info = loomora_mesh_info();
            if (loomora_frame_mesh_info(p, id, &info) != 0 || info.vertices != m.info.vertices || info.triangles != m.info.triangles ||
                info.flags != m.info.flags) {
                f.push_back(fail("frame.mesh", it->first + ": counts or flags"));
                continue;
            }
            std::vector<float> xyz(m.xyz.size());
            if (!xyz.empty() && (loomora_frame_read_vertices(p, id, 0, info.vertices, &xyz[0]) != static_cast<std::int64_t>(info.vertices) || xyz != m.xyz))
                f.push_back(fail("frame.mesh", it->first + ": vertices"));
            std::vector<std::uint32_t> abc(m.abc.size());
            if (!abc.empty() && (loomora_frame_read_triangles(p, id, 0, info.triangles, &abc[0]) != static_cast<std::int64_t>(info.triangles) || abc != m.abc))
                f.push_back(fail("frame.mesh", it->first + ": triangles"));
            if (m.info.flags & LOOMORA_MESH_NORMALS) {
                std::vector<float> nm(m.normals.size());
                if (loomora_frame_read_normals(p, id, 0, info.vertices, &nm[0]) != static_cast<std::int64_t>(info.vertices) || nm != m.normals)
                    f.push_back(fail("frame.mesh.has_normals", it->first + ": normals"));
            }
            if (m.info.flags & LOOMORA_MESH_UVS) {
                std::vector<float> uv(m.uvs.size());
                if (loomora_frame_read_uvs(p, id, 0, info.vertices, &uv[0]) != static_cast<std::int64_t>(info.vertices) || uv != m.uvs)
                    f.push_back(fail("frame.mesh.has_uvs", it->first + ": uvs"));
            }
        }
        // The per-item JSON of the reader is the entry (frame, layout, image, spool, result).
        static const struct {
            const char *kind;
            int code;
        } items[] = {{"frame", LOOMORA_KIND_FRAME}, {"layout", LOOMORA_KIND_LAYOUT}, {"image", LOOMORA_KIND_IMAGE},
                     {"result", LOOMORA_KIND_RESULT}};
        for (std::size_t k = 0; k < sizeof items / sizeof items[0]; ++k) {
            if (kind != items[k].kind)
                continue;
            const std::uint32_t id = (*it->second.doc)["id"].GetUint();
            const std::int64_t n = loomora_project_item_json(p, items[k].code, id, nullptr, 0);
            if (n <= 0) {
                f.push_back(fail(kind, it->first + ": item_json refused"));
                continue;
            }
            Bytes b(static_cast<std::size_t>(n));
            loomora_project_item_json(p, items[k].code, id, &b[0], b.size());
            std::shared_ptr<Document> d = parse(to_string(b));
            Ignore none;
            Context ctx = {&held, &none};
            Failures local;
            compare_json(*it->second.doc, *d, "", kind, ctx, local);
            for (std::size_t i = 0; i < local.size(); ++i)
                f.push_back(fail(local[i].key, "item_json: " + local[i].what));
        }
    }
    // The spools through item_json.
    Entries::const_iterator spools_entry = expected.find("spools.json");
    if (spools_entry == expected.end())
        return f;
    const Value &spools = (*spools_entry->second.doc)["spools"];
    for (Value::ConstValueIterator it = spools.Begin(); it != spools.End(); ++it) {
        const std::uint32_t id = (*it)["id"].GetUint();
        const std::int64_t n = loomora_project_item_json(p, LOOMORA_KIND_SPOOL, id, nullptr, 0);
        if (n <= 0) {
            f.push_back(fail("spool", "item_json refused for " + dec(id)));
            continue;
        }
        Bytes b(static_cast<std::size_t>(n));
        loomora_project_item_json(p, LOOMORA_KIND_SPOOL, id, &b[0], b.size());
        std::shared_ptr<Document> d = parse(to_string(b));
        Ignore none;
        Context ctx = {&held, &none};
        Failures local;
        compare_json(*it, *d, "", "spool", ctx, local);
        for (std::size_t i = 0; i < local.size(); ++i)
            f.push_back(fail(local[i].key, "item_json: " + local[i].what));
    }
    return f;
}

// ---- the expected content of an export of some results ----

std::set<std::uint32_t> ids_of(const Value &list, const char *member) {
    std::set<std::uint32_t> s;
    for (Value::ConstValueIterator it = list.Begin(); it != list.End(); ++it)
        s.insert((*it)[member].GetUint());
    return s;
}

// The entries a subset export of `results` must hold, worked out from the expected content and the rule of the
// data model: the results, what they use, the unknown entries; counts, order, features describe the file;
// next_id is the project's (an identifier is never reused).
Entries subset_of(const Entries &full, const std::set<std::uint32_t> &results) {
    std::set<std::uint32_t> frames, layouts, images, spools;
    for (Entries::const_iterator it = full.begin(); it != full.end(); ++it) {
        if (entry_kind(it->first) != "result" || !results.count((*it->second.doc)["id"].GetUint()))
            continue;
        const Value &d = *it->second.doc;
        frames.insert(d["frame"].GetUint());
        layouts.insert(d["layout"].GetUint());
        for (std::uint32_t id : ids_of(d["images"], "image"))
            images.insert(id);
        for (std::uint32_t id : ids_of(d["spools"], "spool"))
            spools.insert(id);
    }
    Entries out;
    std::set<std::string> features;
    for (Entries::const_iterator it = full.begin(); it != full.end(); ++it) {
        const std::string &name = it->first;
        const std::vector<std::string> t = split(name, '/');
        bool keep = true;
        if (t[0] == "frames") {
            keep = frames.count(undec(t[1])) != 0 && (t.size() < 4 || t[2] != "layouts" || layouts.count(undec(t[3])) != 0);
        } else if (t[0] == "images") {
            keep = images.count(undec(t[1])) != 0;
        } else if (t[0] == "results") {
            keep = results.count(undec(t[1])) != 0;
        }
        if (!keep)
            continue;
        Spec s = it->second;
        const std::string kind = entry_kind(name);
        if (kind == "frame" && s.doc->HasMember("mesh"))
            features.insert("surface_mesh");
        if (kind == "result") {
            if ((*s.doc)["levels"].GetBool())
                features.insert("string_levels");
            if ((*s.doc)["images"].Size() > 1)
                features.insert("multi_view_target");
        }
        if (kind == "spools") {
            s.doc = copy_of(*s.doc);
            Value kept(rapidjson::kArrayType);
            Document::AllocatorType &a = s.doc->GetAllocator();
            for (Value::ValueIterator i = (*s.doc)["spools"].Begin(); i != (*s.doc)["spools"].End(); ++i)
                if (spools.count((*i)["id"].GetUint())) {
                    Value c;
                    c.CopyFrom(*i, a);
                    kept.PushBack(c, a);
                }
            (*s.doc)["spools"] = kept;
            s.bytes = to_bytes(dump(*s.doc));
        }
        out[name] = s;
    }
    Spec &m = out["manifest.json"];
    m.doc = copy_of(*m.doc);
    Document &d = *m.doc;
    Document::AllocatorType &a = d.GetAllocator();
    static const char *orders[5] = {"frames", "layouts", "images", "spools", "results"};
    const std::set<std::uint32_t> *sets[5] = {&frames, &layouts, &images, &spools, &results};
    static const char *counts[5] = {"frames", "layouts", "images", "spools", "results"};
    for (int k = 0; k < 5; ++k) {
        Value kept(rapidjson::kArrayType);
        for (Value::ValueIterator i = d["order"][orders[k]].Begin(); i != d["order"][orders[k]].End(); ++i)
            if (sets[k]->count(i->GetUint()))
                kept.PushBack(i->GetUint(), a);
        d["order"][orders[k]] = kept;
        d["counts"][counts[k]].SetUint(static_cast<std::uint32_t>(sets[k]->size()));
    }
    Value feat(rapidjson::kArrayType);
    for (std::set<std::string>::const_iterator i = features.begin(); i != features.end(); ++i)
        feat.PushBack(Value(i->c_str(), a), a);
    d["required_features"] = feat;
    m.bytes = to_bytes(dump(d));
    return out;
}

std::set<std::uint32_t> project_results(const Entries &e) {
    std::set<std::uint32_t> s;
    for (Entries::const_iterator it = e.begin(); it != e.end(); ++it)
        if (entry_kind(it->first) == "result")
            s.insert((*it->second.doc)["id"].GetUint());
    return s;
}

void export_to(const loomora_project *p, const std::string &path, int profile, const std::set<std::uint32_t> &results) {
    std::vector<std::uint32_t> ids(results.begin(), results.end());
    loomora_report *report = nullptr;
    const std::int32_t rc = loomora_project_export_path(p, path.c_str(), profile, ids.empty() ? nullptr : &ids[0], ids.size(),
                                                        kMatrixModified, 0, nullptr, nullptr, &report);
    free_report(report);
    REQUIRE(rc == 0);
}

// A copy of `expected` with one member of one JSON entry changed (the edit that a test makes).
Entries with_member(const Entries &expected, const std::string &entry, const char *member, const std::string &value,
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

} // namespace

TEST_CASE("field_matrix.roundtrip", "[field_matrix]") {
    const std::vector<std::string> variants = {"matrix",     "text-combining", "text-emoji", "text-spaces",
                                               "text-longest", "min",         "max",        "jobs-empty", "empty"};
    for (std::size_t v = 0; v < variants.size(); ++v) {
        SECTION(variants[v]) {
            Saved s(variants[v] == "matrix" ? "matrix" : variants[v]);
            expect_clean(compare_file(s.path, s.expected, producer_ignore()));
            if (variants[v] == "matrix") {
                Opened o(s.path);
                expect_clean(check_reader(o.get(), s.expected));
            }
        }
    }
}

TEST_CASE("field_matrix.export", "[field_matrix]") {
    Saved s;
    Opened o(s.path);
    const Ignore ig = producer_ignore();
    const std::set<std::uint32_t> all = project_results(s.expected);
    REQUIRE(all.size() == 12);

    SECTION("full, every item") {
        const std::string path = s.dir.file("full.loomora");
        export_to(o.get(), path, LOOMORA_PROFILE_FULL, std::set<std::uint32_t>());
        expect_clean(compare_file(path, s.expected, ig));
        // The entries that stay unchanged are copied as their compressed bytes.
        const Zip a = read_zip_file(s.path), b = read_zip_file(path);
        for (Zip::const_iterator it = a.begin(); it != a.end(); ++it) {
            if (it->first == "manifest.json")
                continue;
            INFO(it->first);
            REQUIRE(b.count(it->first) == 1);
            CHECK(same_stored(it->second, b.find(it->first)->second));
        }
    }
    SECTION("light, every item") {
        const std::string path = s.dir.file("light.loomora");
        export_to(o.get(), path, LOOMORA_PROFILE_LIGHT, std::set<std::uint32_t>());
        expect_clean(compare_file(path, remap(buildable_entries("light"), s.builder.ids()), ig));
    }
    SECTION("all results") {
        const std::string path = s.dir.file("all.loomora");
        export_to(o.get(), path, LOOMORA_PROFILE_FULL, all);
        expect_clean(compare_file(path, subset_of(s.expected, all), ig));
    }
    SECTION("one result") {
        for (std::set<std::uint32_t>::const_iterator r = all.begin(); r != all.end(); ++r) {
            std::set<std::uint32_t> one;
            one.insert(*r);
            const std::string path = s.dir.file("one.loomora");
            export_to(o.get(), path, LOOMORA_PROFILE_FULL, one);
            INFO("result " << *r);
            expect_clean(compare_file(path, subset_of(s.expected, one), ig));
        }
    }
    SECTION("a subset") {
        std::set<std::uint32_t> some;
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 1));
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 7));
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 8));
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 0));
        const std::string path = s.dir.file("subset.loomora");
        export_to(o.get(), path, LOOMORA_PROFILE_FULL, some);
        expect_clean(compare_file(path, subset_of(s.expected, some), ig));
    }
    SECTION("a subset in the light profile") {
        std::set<std::uint32_t> some;
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 2));
        some.insert(s.builder.ids().get(LOOMORA_KIND_RESULT, 8));
        const std::string path = s.dir.file("lsubset.loomora");
        export_to(o.get(), path, LOOMORA_PROFILE_LIGHT, some);
        expect_clean(compare_file(path, subset_of(remap(buildable_entries("light"), s.builder.ids()), some), ig));
    }
}

TEST_CASE("field_matrix.edit_reload", "[field_matrix]") {
    Saved s;
    const IdMaps &ids = s.builder.ids();
    Ignore ig = producer_ignore();
    ig.insert("manifest.modified_at");
    const char *later = "2026-11-18T10:00:00Z";
    const Zip before = read_zip_file(s.path);

    // Reopens the saved file in an editor, applies `change`, saves, and checks the new content and that every
    // other entry kept its compressed bytes (and so its SHA-256).
    auto run = [&](const std::string &changed_entry, const Entries &expected, std::function<void(loomora_editor *)> change) {
        const std::string out = s.dir.file("edited.loomora");
        {
            EditorOn ed(s.path);
            change(ed.get());
            save_editor(ed.get(), out, later);
        }
        expect_clean(compare_file(out, expected, ig));
        {
            Opened o(out);
            const Bytes m = manifest_bytes(o.get());
            std::shared_ptr<Document> d = parse(to_string(m));
            CHECK(std::string((*d)["modified_at"].GetString()) == later);
        }
        const Zip after = read_zip_file(out);
        CHECK(after.size() == before.size());
        for (Zip::const_iterator it = before.begin(); it != before.end(); ++it) {
            if (it->first == "manifest.json" || it->first == changed_entry)
                continue;
            INFO("untouched entry " << it->first);
            REQUIRE(after.count(it->first) == 1);
            CHECK(same_stored(it->second, after.find(it->first)->second));
        }
        Opened o(out);
        const Source src = read_all(o.get());
        for (Zip::const_iterator it = before.begin(); it != before.end(); ++it) {
            if (it->first == "manifest.json" || it->first == changed_entry)
                continue;
            Opened o0(s.path);
            INFO("sha256 of " << it->first);
            CHECK(sha_of(read_entry_bytes(o0.get(), it->first)) == sha_of(src.data.find(it->first)->second));
        }
    };

    const std::string edited = "Edited \xC3\xA9\xCC\x81 \xF0\x9F\xA7\xB5";

    SECTION("project.title") {
        Entries want = s.expected;
        want["manifest.json"].doc = copy_of(*want["manifest.json"].doc);
        want["manifest.json"].doc->operator[]("title").SetString(edited.c_str(), static_cast<rapidjson::SizeType>(edited.size()),
                                                                  want["manifest.json"].doc->GetAllocator());
        run("manifest.json", want, [&](loomora_editor *e) { REQUIRE(loomora_editor_set_title(e, edited.c_str()) == 0); });
    }
    SECTION("spool.name") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_SPOOL, 1);
        Entries want = with_member(s.expected, "spools.json", "name", edited, "spools", id, "id");
        std::string json;
        const Value &list = (*want["spools.json"].doc)["spools"];
        for (Value::ConstValueIterator i = list.Begin(); i != list.End(); ++i)
            if ((*i)["id"].GetUint() == id)
                json = dump(*i);
        run("spools.json", want, [&](loomora_editor *e) { REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_SPOOL, id, json.c_str(), 0) == 0); });
    }
    SECTION("frame.name") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_FRAME, 1);
        const std::string entry = "frames/" + dec(id) + "/frame.json";
        Entries want = with_member(s.expected, entry, "name", edited);
        const std::string json = dump(*want[entry].doc);
        run(entry, want, [&](loomora_editor *e) { REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_FRAME, id, json.c_str(), 0) == 0); });
    }
    SECTION("layout.name") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_LAYOUT, 1);
        const std::string entry = "frames/" + dec(ids.get(LOOMORA_KIND_FRAME, 1)) + "/layouts/" + dec(id) + "/layout.json";
        Entries want = with_member(s.expected, entry, "name", edited);
        const std::string json = dump(*want[entry].doc);
        run(entry, want, [&](loomora_editor *e) { REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_LAYOUT, id, json.c_str(), 0) == 0); });
    }
    SECTION("nail.label") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_LAYOUT, 1);
        const std::string entry = "frames/" + dec(ids.get(LOOMORA_KIND_FRAME, 1)) + "/layouts/" + dec(id) + "/nails.json";
        Entries want = with_member(s.expected, entry, "label", edited, "nails", 1, "id");
        run(entry, want, [&](loomora_editor *e) { REQUIRE(loomora_editor_layout_set_label(e, id, 1, edited.c_str()) == 0); });
    }
    SECTION("image.name") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_IMAGE, 1);
        const std::string entry = "images/" + dec(id) + "/image.json";
        Entries want = with_member(s.expected, entry, "name", edited);
        const std::string json = dump(*want[entry].doc);
        run(entry, want, [&](loomora_editor *e) {
            REQUIRE(loomora_editor_replace_image(e, id, json.c_str(), nullptr, 0, nullptr, 0, nullptr, 0, 0) == 0);
        });
    }
    SECTION("result.name") {
        const std::uint32_t id = ids.get(LOOMORA_KIND_RESULT, 1);
        const std::string entry = "results/" + dec(id) + "/result.json";
        Entries want = with_member(s.expected, entry, "name", edited);
        const std::string json = dump(*want[entry].doc);
        run(entry, want, [&](loomora_editor *e) { REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_RESULT, id, json.c_str(), 0) == 0); });
    }
}

TEST_CASE("field_matrix.resave_stable", "[field_matrix]") {
    Saved s;
    const Zip first = read_zip_file(s.path);
    Bytes first_bytes;
    REQUIRE(fstest::read_file(s.path, first_bytes));
    std::string prev = s.path;
    for (int round = 1; round <= 2; ++round) {
        const std::string next = s.dir.file("again" + dec(static_cast<std::uint32_t>(round)) + ".loomora");
        {
            EditorOn ed(prev);
            save_editor(ed.get(), next);
        }
        INFO("round " << round);
        const Zip now = read_zip_file(next);
        REQUIRE(now.size() == first.size());
        for (Zip::const_iterator it = first.begin(); it != first.end(); ++it) {
            INFO(it->first);
            REQUIRE(now.count(it->first) == 1);
            CHECK(same_stored(it->second, now.find(it->first)->second));
        }
        Bytes next_bytes;
        REQUIRE(fstest::read_file(next, next_bytes));
        CHECK(next_bytes == first_bytes);
        expect_clean(compare_file(next, s.expected, producer_ignore()));
        prev = next;
    }
}

TEST_CASE("field_matrix.ids_never_reused", "[field_matrix]") {
    Saved s;
    const IdMaps &ids = s.builder.ids();
    static const struct {
        const char *name;
        int kind;
        const char *next;
    } kinds[] = {{"frame", LOOMORA_KIND_FRAME, "frame"}, {"layout", LOOMORA_KIND_LAYOUT, "layout"}, {"image", LOOMORA_KIND_IMAGE, "image"},
                 {"spool", LOOMORA_KIND_SPOOL, "spool"}, {"result", LOOMORA_KIND_RESULT, "result"}};
    for (std::size_t k = 0; k < sizeof kinds / sizeof kinds[0]; ++k) {
        SECTION(kinds[k].name) {
            std::uint32_t top = 0;
            {
                Opened o(s.path);
                std::vector<std::uint32_t> list(static_cast<std::size_t>(loomora_project_count(o.get(), kinds[k].kind)));
                REQUIRE(loomora_project_ids(o.get(), kinds[k].kind, &list[0], list.size()) == static_cast<std::int64_t>(list.size()));
                top = *std::max_element(list.begin(), list.end());
            }
            const std::string removed = s.dir.file("removed.loomora");
            {
                EditorOn ed(s.path);
                REQUIRE(loomora_editor_remove_item(ed.get(), kinds[k].kind, top, 1) == 0);
                save_editor(ed.get(), removed);
            }
            std::uint32_t next_after_remove = 0;
            {
                Opened o(removed);
                std::shared_ptr<Document> d = parse(to_string(manifest_bytes(o.get())));
                next_after_remove = (*d)["next_id"][kinds[k].next].GetUint();
                INFO("next_id after the removal of " << top);
                CHECK(next_after_remove > top);
            }
            // The matrix items a new one is made from: the typical ones (identifier 1 in the matrix).
            const std::string added = s.dir.file("added.loomora");
            std::uint32_t fresh = 0;
            {
                EditorOn ed(removed);
                Builder b(s.builder.entries(), ed.get(), ids);
                if (kinds[k].kind == LOOMORA_KIND_SPOOL) {
                    const Value &list = (*s.builder.entries().find("spools.json")->second.doc)["spools"];
                    fresh = b.add_spool(list[0], 1);
                } else if (kinds[k].kind == LOOMORA_KIND_FRAME) {
                    fresh = b.add_frame(1);
                } else if (kinds[k].kind == LOOMORA_KIND_LAYOUT) {
                    fresh = b.add_layout(1);
                } else if (kinds[k].kind == LOOMORA_KIND_IMAGE) {
                    fresh = b.add_image(1);
                } else {
                    fresh = b.add_result(1);
                }
                save_editor(ed.get(), added);
            }
            INFO("removed " << top << ", next_id " << next_after_remove << ", new item " << fresh);
            CHECK(fresh != top);
            CHECK(fresh > top);
            CHECK(fresh == next_after_remove);
            Opened o(added);
            std::shared_ptr<Document> d = parse(to_string(manifest_bytes(o.get())));
            CHECK((*d)["next_id"][kinds[k].next].GetUint() == fresh + 1);
        }
    }
}

TEST_CASE("field_matrix.unknown_kept", "[field_matrix]") {
    Saved s;
    const std::string notes = "x-acme/notes.txt", jobs = "x-loomora/jobs.json";
    const Bytes want_notes = s.expected.find(notes)->second.bytes;
    {
        Opened o(s.path);
        REQUIRE(read_entry_bytes(o.get(), notes) == want_notes);
    }
    // An edit of something else keeps both entries: same compressed bytes, same SHA-256.
    const std::string out = s.dir.file("edited.loomora");
    {
        EditorOn ed(s.path);
        const std::uint32_t id = s.builder.ids().get(LOOMORA_KIND_SPOOL, 2);
        const Entries want = with_member(s.expected, "spools.json", "name", "Other", "spools", id, "id");
        const Value &list = (*want.find("spools.json")->second.doc)["spools"];
        std::string json;
        for (Value::ConstValueIterator i = list.Begin(); i != list.End(); ++i)
            if ((*i)["id"].GetUint() == id)
                json = dump(*i);
        REQUIRE(loomora_editor_replace_item(ed.get(), LOOMORA_KIND_SPOOL, id, json.c_str(), 0) == 0);
        save_editor(ed.get(), out);
    }
    const Zip a = read_zip_file(s.path), b = read_zip_file(out);
    for (std::size_t i = 0; i < 2; ++i) {
        const std::string &n = i == 0 ? notes : jobs;
        INFO(n);
        REQUIRE(b.count(n) == 1);
        CHECK(same_stored(a.find(n)->second, b.find(n)->second));
    }
    // A full export keeps them; the light export of the matrix keeps what the matrix says.
    Opened o(out);
    const std::string full = s.dir.file("full.loomora"), light = s.dir.file("light.loomora");
    export_to(o.get(), full, LOOMORA_PROFILE_FULL, std::set<std::uint32_t>());
    export_to(o.get(), light, LOOMORA_PROFILE_LIGHT, std::set<std::uint32_t>());
    const Zip f = read_zip_file(full), l = read_zip_file(light);
    for (std::size_t i = 0; i < 2; ++i) {
        const std::string &n = i == 0 ? notes : jobs;
        INFO("full export, " << n);
        REQUIRE(f.count(n) == 1);
        CHECK(same_stored(a.find(n)->second, f.find(n)->second));
    }
    const Entries light_want = buildable_entries("light");
    for (std::size_t i = 0; i < 2; ++i) {
        const std::string &n = i == 0 ? notes : jobs;
        INFO("light export, " << n << " (the matrix says " << (light_want.count(n) ? "kept" : "dropped") << ")");
        CHECK((l.count(n) == 1) == (light_want.count(n) == 1));
    }
}

namespace {

void put(Bytes &b, const std::string &s) { b.insert(b.end(), s.begin(), s.end()); }
void put_be32(Bytes &b, std::uint32_t v) { be32(b, v); }
void put_le32(Bytes &b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i)
        b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

bool contains(const Bytes &b, const std::string &needle) {
    return std::search(b.begin(), b.end(), needle.begin(), needle.end()) != b.end();
}

// The matrix PNG with metadata chunks added after IHDR.
Bytes png_with_metadata(const Bytes &clean, const std::vector<std::pair<std::string, std::string> > &chunks) {
    Bytes out(clean.begin(), clean.begin() + 8 + 25); // signature and IHDR
    for (std::size_t i = 0; i < chunks.size(); ++i)
        png_chunk(out, chunks[i].first.c_str(), to_bytes(chunks[i].second));
    out.insert(out.end(), clean.begin() + 8 + 25, clean.end());
    return out;
}

Bytes jpeg_segment(std::uint8_t marker, const std::string &payload) {
    Bytes b;
    b.push_back(0xFF);
    b.push_back(marker);
    const std::size_t n = payload.size() + 2;
    b.push_back(static_cast<std::uint8_t>(n >> 8));
    b.push_back(static_cast<std::uint8_t>(n & 0xFF));
    put(b, payload);
    return b;
}

// The matrix JPEG with an EXIF segment (a GPS position and a serial number), an XMP segment and a comment.
Bytes jpeg_with_metadata(const Bytes &clean) {
    Bytes out(clean.begin(), clean.begin() + 2); // SOI
    const Bytes exif = jpeg_segment(0xE1, std::string("Exif\0\0", 6) + std::string("II*\0", 4) + "GPSLatitude=48.85;SerialNumber123");
    const Bytes xmp = jpeg_segment(0xE1, std::string("http://ns.adobe.com/xap/1.0/\0", 29) + "<x:xmpmeta>secret</x:xmpmeta>");
    const Bytes com = jpeg_segment(0xFE, "secret comment");
    out.insert(out.end(), exif.begin(), exif.end());
    out.insert(out.end(), xmp.begin(), xmp.end());
    out.insert(out.end(), com.begin(), com.end());
    out.insert(out.end(), clean.begin() + 2, clean.end());
    return out;
}

void riff_chunk(Bytes &b, const std::string &tag, const Bytes &data) {
    put(b, tag);
    put_le32(b, static_cast<std::uint32_t>(data.size()));
    b.insert(b.end(), data.begin(), data.end());
    if (data.size() & 1)
        b.push_back(0);
}

// The matrix WebP (a lossless image) inside an extended file with an EXIF and an XMP chunk.
Bytes webp_with_metadata(const Bytes &clean) {
    Bytes body;
    put(body, "WEBP");
    Bytes vp8x;
    vp8x.push_back(0x08 | 0x04); // EXIF and XMP present
    vp8x.insert(vp8x.end(), 3, 0);
    vp8x.insert(vp8x.end(), 6, 0); // a canvas of 1 x 1
    riff_chunk(body, "VP8X", vp8x);
    body.insert(body.end(), clean.begin() + 12, clean.end()); // the VP8L chunk
    riff_chunk(body, "EXIF", to_bytes(std::string("II*\0", 4) + "GPSLatitude=48.85;SerialNumber123"));
    riff_chunk(body, "XMP ", to_bytes("<x:xmpmeta>secret</x:xmpmeta>"));
    Bytes out;
    put(out, "RIFF");
    put_le32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

void no_metadata(const Bytes &b, const std::string &what) {
    INFO(what);
    CHECK_FALSE(contains(b, "Exif"));
    CHECK_FALSE(contains(b, "GPSLatitude"));
    CHECK_FALSE(contains(b, "SerialNumber123"));
    CHECK_FALSE(contains(b, "xmpmeta"));
    CHECK_FALSE(contains(b, "secret"));
    CHECK_FALSE(contains(b, "EXIF"));
    CHECK_FALSE(contains(b, "Author"));
}

} // namespace

TEST_CASE("field_matrix.exif_stripped", "[field_matrix]") {
    const Matrix &m = Matrix::get();
    const Entries base = m.entries("matrix");
    const Bytes jpeg = base.find("images/0/source.jpg")->second.bytes;
    const Bytes webp = base.find("images/3/source.webp")->second.bytes;
    const Bytes png = base.find("images/1/source.png")->second.bytes; // 64 x 48
    const Bytes thumb_clean = base.find("images/1/thumb.png")->second.bytes;
    REQUIRE(jpeg.size() > 2);

    const std::vector<std::pair<std::string, std::string> > meta = {{"tEXt", std::string("Author\0secret", 13)},
                                                                    {"eXIf", std::string("II*\0", 4) + "GPSLatitude=48.85;SerialNumber123"},
                                                                    {"iTXt", std::string("XML:com.adobe.xmp\0\0\0\0\0<x:xmpmeta>secret</x:xmpmeta>", 52)}};
    const Bytes png_dirty = png_with_metadata(png, meta), thumb_dirty = png_with_metadata(thumb_clean, meta);
    const Bytes jpeg_dirty = jpeg_with_metadata(jpeg), webp_dirty = webp_with_metadata(webp);
    no_metadata(png, "the clean PNG");
    REQUIRE(contains(jpeg_dirty, "GPSLatitude"));
    REQUIRE(contains(webp_dirty, "GPSLatitude"));
    REQUIRE(contains(png_dirty, "GPSLatitude"));

    fstest::ScratchDir dir("fmexif");
    loomora_editor *e = nullptr;
    std::uint8_t random[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    REQUIRE(loomora_editor_create(random, "Pictures", "2026-11-17T09:00:00Z", &e) == 0);
    struct Pic {
        const char *name;
        const Bytes *source;
        const Bytes *target;
        const char *size;
    };
    const Pic pics[] = {{"jpeg", &jpeg_dirty, nullptr, "\"width_px\":1,\"height_px\":1"},
                        {"webp", &webp_dirty, nullptr, "\"width_px\":1,\"height_px\":1"},
                        {"png", &png_dirty, &png_dirty, "\"width_px\":64,\"height_px\":48"}};
    std::uint32_t id[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        const std::string json = std::string("{\"name\":\"") + pics[i].name + "\",\"color_mode\":\"gray\",\"shape\":\"square\"," + pics[i].size + "}";
        REQUIRE(loomora_editor_add_image(e, json.c_str(), &(*pics[i].source)[0], pics[i].source->size(),
                                         pics[i].target ? &(*pics[i].target)[0] : nullptr, pics[i].target ? pics[i].target->size() : 0,
                                         &thumb_dirty[0], thumb_dirty.size(), &id[i]) == 0);
    }
    const std::string path = dir.file("pictures.loomora");
    save_editor(e, path);
    loomora_editor_close(e);

    Opened o(path);
    const Source src = read_all(o.get());
    for (std::map<std::string, Bytes>::const_iterator it = src.data.begin(); it != src.data.end(); ++it)
        if (it->first.compare(0, 7, "images/") == 0 && entry_kind(it->first) != "image")
            no_metadata(it->second, it->first);
    // What is not metadata is kept: the pictures are still pictures of the same size, the clean JPEG segments stay.
    Bytes out = read_entry_bytes(o.get(), "images/" + dec(id[0]) + "/source.jpg");
    CHECK(out == jpeg);
    out = read_entry_bytes(o.get(), "images/" + dec(id[2]) + "/source.png");
    CHECK(out == png);
    out = read_entry_bytes(o.get(), "images/" + dec(id[2]) + "/target.png");
    CHECK(out == png);
    std::uint32_t w = 0, h = 0;
    out = read_entry_bytes(o.get(), "images/" + dec(id[2]) + "/thumb.png");
    REQUIRE(png_dims(out, &w, &h));
    CHECK(w == 64);
    CHECK(h == 48);
    out = read_entry_bytes(o.get(), "images/" + dec(id[1]) + "/source.webp");
    CHECK(out.size() > 12);
    CHECK(std::string(out.begin(), out.begin() + 4) == "RIFF");
}

TEST_CASE("field_matrix.3d", "[field_matrix]") {
    Saved s;
    const IdMaps &ids = s.builder.ids();
    const std::uint32_t frame = ids.get(LOOMORA_KIND_FRAME, 11), layout = ids.get(LOOMORA_KIND_LAYOUT, 7),
                        result = ids.get(LOOMORA_KIND_RESULT, 8);
    Ignore ig = producer_ignore();
    ig.insert("manifest.modified_at");
    const std::string fbase = "frames/" + dec(frame) + "/", lbase = fbase + "layouts/" + dec(layout) + "/",
                      rbase = "results/" + dec(result) + "/";

    // The entries of the 3D case: the frame (with its mesh and attached source), the 3D layout and its nails, the
    // result that uses them.
    auto only3d = [&](const Entries &all) {
        Entries out;
        for (Entries::const_iterator it = all.begin(); it != all.end(); ++it)
            if (it->first.compare(0, fbase.size(), fbase) == 0 || it->first.compare(0, rbase.size(), rbase) == 0)
                out[it->first] = it->second;
        return out;
    };
    const Entries want = only3d(s.expected);
    REQUIRE(want.count(fbase + "mesh.bin") == 1);
    REQUIRE(want.count(fbase + "mesh-source.stl") == 1);
    REQUIRE(want.count(lbase + "nails.json") == 1);
    REQUIRE(want.count(rbase + "sequence.bin") == 1);
    {
        const Value &n = (*want.find(lbase + "nails.json")->second.doc)["nails"];
        for (Value::ConstValueIterator it = n.Begin(); it != n.End(); ++it)
            for (const char *f : {"z", "axis", "length", "side", "face"})
                REQUIRE(it->HasMember(f));
    }

    SECTION("after the reload") {
        expect_clean(compare_file(s.path, want, ig, false));
        Opened o(s.path);
        expect_clean(check_reader(o.get(), want));
    }
    SECTION("after the edit of another item") {
        const std::uint32_t spool = ids.get(LOOMORA_KIND_SPOOL, 3);
        const Entries edited = with_member(s.expected, "spools.json", "name", "Renamed", "spools", spool, "id");
        std::string json;
        const Value &list = (*edited.find("spools.json")->second.doc)["spools"];
        for (Value::ConstValueIterator i = list.Begin(); i != list.End(); ++i)
            if ((*i)["id"].GetUint() == spool)
                json = dump(*i);
        const std::string out = s.dir.file("edited.loomora");
        {
            EditorOn ed(s.path);
            REQUIRE(loomora_editor_replace_item(ed.get(), LOOMORA_KIND_SPOOL, spool, json.c_str(), 0) == 0);
            save_editor(ed.get(), out);
        }
        expect_clean(compare_file(out, want, ig, false));
        const Zip a = read_zip_file(s.path), b = read_zip_file(out);
        for (Entries::const_iterator it = want.begin(); it != want.end(); ++it) {
            INFO(it->first);
            CHECK(same_stored(a.find(it->first)->second, b.find(it->first)->second));
        }
        Opened o(out);
        expect_clean(check_reader(o.get(), want));
    }
    SECTION("every export") {
        Opened o(s.path);
        std::set<std::uint32_t> one;
        one.insert(result);
        const std::string full = s.dir.file("full.loomora"), subset = s.dir.file("subset.loomora"), light = s.dir.file("light.loomora");
        export_to(o.get(), full, LOOMORA_PROFILE_FULL, std::set<std::uint32_t>());
        export_to(o.get(), subset, LOOMORA_PROFILE_FULL, one);
        export_to(o.get(), light, LOOMORA_PROFILE_LIGHT, std::set<std::uint32_t>());
        const Zip a = read_zip_file(s.path);
        for (int k = 0; k < 2; ++k) {
            const std::string &path = k == 0 ? full : subset;
            INFO(std::string(k == 0 ? "full export" : "subset export"));
            expect_clean(compare_file(path, want, ig, false));
            const Zip b = read_zip_file(path);
            for (Entries::const_iterator it = want.begin(); it != want.end(); ++it) {
                INFO(it->first);
                REQUIRE(b.count(it->first) == 1);
                CHECK(same_stored(a.find(it->first)->second, b.find(it->first)->second));
            }
            Opened e(path);
            expect_clean(check_reader(e.get(), want));
        }
        // The light profile drops the UV section, the construction and the attached source, and nothing else.
        const Entries light_want = only3d(remap(buildable_entries("light"), ids));
        INFO("light export");
        expect_clean(compare_file(light, light_want, ig, false));
        Opened l(light);
        Failures f = check_reader(l.get(), light_want);
        expect_clean(f);
        const Mesh full_mesh = decode_mesh(want.find(fbase + "mesh.bin")->second.bytes);
        const Mesh light_mesh = decode_mesh(read_entry_bytes(l.get(), fbase + "mesh.bin"));
        CHECK(light_mesh.xyz == full_mesh.xyz);
        CHECK(light_mesh.abc == full_mesh.abc);
        CHECK(light_mesh.normals == full_mesh.normals);
        CHECK(light_mesh.uvs.empty());
        CHECK((light_mesh.info.flags & LOOMORA_MESH_UVS) == 0u);
        CHECK(read_entry_bytes(l.get(), lbase + "nails.json").size() == want.find(lbase + "nails.json")->second.bytes.size());
        CHECK(read_entry_bytes(l.get(), rbase + "sequence.bin") == want.find(rbase + "sequence.bin")->second.bytes);
    }
}

// KNOWN FAILURE (reported with T010): the schema of frame.json allows a mesh with 0 vertices and 0 triangles
// (minimum 0, and the matrix uses it for the frame "3d-min"), but loomora_editor_frame_set_mesh refuses a mesh
// with fewer than 3 vertices or no triangle (LOOMORA_ERR_INVALID_ITEM, project_editor.cpp encode_mesh). The rule
// of the editor is stricter than the schema: one of the two has to change (an owner decision, not a silent
// patch). The test states the matrix's expectation and is marked as failing until then.
TEST_CASE("field_matrix.mesh_empty", "[field_matrix][!shouldfail]") {
    const Entries all = Matrix::get().entries("matrix");
    const Value &doc = *all.find("frames/12/frame.json")->second.doc;
    REQUIRE(std::string(doc["mesh"]["source"]["name"].GetString()).empty());
    loomora_editor *e = nullptr;
    std::uint8_t random[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    REQUIRE(loomora_editor_create(random, "Empty mesh", "2026-11-17T09:00:00Z", &e) == 0);
    Document d;
    d.CopyFrom(doc, d.GetAllocator());
    d.RemoveMember("id");
    d.RemoveMember("mesh");
    std::uint32_t id = 0;
    const std::string json = dump(d);
    REQUIRE(loomora_editor_add_frame(e, json.c_str(), &id) == 0);
    loomora_mesh_info info = loomora_mesh_info();
    const std::int32_t rc = loomora_editor_frame_set_mesh(e, id, &info, nullptr, nullptr, nullptr, nullptr);
    loomora_editor_close(e);
    CHECK(rc == 0);
}

// KNOWN FAILURE (reported with T010): frame.json has no limit for mesh.source.name in the schema, the reader
// accepts any length and the matrix uses 1024 bytes for the frame "3d-text-longest", but loomora_editor_add_frame
// reads the name with the 256-byte limit of an item name (item_json.cpp) and refuses it. The harness builds the
// frame with the first 256 bytes (buildable() in field_matrix_build.hpp); this case states the matrix's value.
TEST_CASE("field_matrix.mesh_source_name_longest", "[field_matrix][!shouldfail]") {
    const Entries all = Matrix::get().entries("matrix");
    Document d;
    d.CopyFrom(*all.find("frames/20/frame.json")->second.doc, d.GetAllocator());
    REQUIRE(d["mesh"]["source"]["name"].GetStringLength() == 1024);
    d.RemoveMember("id");
    d["mesh"].RemoveMember("vertices");
    d["mesh"].RemoveMember("triangles");
    d["mesh"].RemoveMember("has_normals");
    d["mesh"].RemoveMember("has_uvs");
    loomora_editor *e = nullptr;
    std::uint8_t random[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    REQUIRE(loomora_editor_create(random, "Long mesh source", "2026-11-17T09:00:00Z", &e) == 0);
    std::uint32_t id = 0;
    const std::string json = dump(d);
    const std::int32_t rc = loomora_editor_add_frame(e, json.c_str(), &id);
    loomora_editor_close(e);
    CHECK(rc == 0);
}

// KNOWN FAILURE (reported with T010): `source` is optional in image.json and the matrix has a full-profile image
// without one (the "absent" case), but loomora_editor_add_image requires a source picture
// (LOOMORA_ERR_INVALID_ITEM for a NULL source). The harness gives that image a small PNG source (buildable() in
// field_matrix_build.hpp); this case states the matrix's value.
TEST_CASE("field_matrix.image_without_source", "[field_matrix][!shouldfail]") {
    const Entries all = Matrix::get().entries("matrix");
    const Value &doc = *all.find("images/2/image.json")->second.doc;
    REQUIRE_FALSE(doc.HasMember("source"));
    const Bytes thumb = all.find("images/2/thumb.png")->second.bytes;
    loomora_editor *e = nullptr;
    std::uint8_t random[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    REQUIRE(loomora_editor_create(random, "No source", "2026-11-17T09:00:00Z", &e) == 0);
    const std::string json = "{\"name\":\"Picture\",\"color_mode\":\"gray\",\"shape\":\"portrait\",\"width_px\":12,\"height_px\":16}";
    std::uint32_t id = 0;
    const std::int32_t rc = loomora_editor_add_image(e, json.c_str(), nullptr, 0, nullptr, 0, &thumb[0], thumb.size(), &id);
    loomora_editor_close(e);
    CHECK(rc == 0);
}
