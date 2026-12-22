// T011, spec 004 (FR-043, SC-009, SC-010): the field matrix comparison must catch a lossy reader. The double lives
// here and nowhere else: it wraps the JSON the real reader returns for an entry and, one field at a time, drops,
// truncates, reorders or rewrites that field. The comparison of field_matrix.hpp is run against it and must fail
// every time and name that `kind.field`.
#include "field_matrix_build.hpp"

using namespace fm;

namespace {

// A place of the JSON of an entry where a field of the matrix lives.
struct Target {
    Value *container; // the object or the array that holds the value
    bool in_array;
    rapidjson::SizeType index; // when in_array
    std::string key;           // otherwise
    Value *node;
};

// "polyline[][]" -> name "polyline", depth 2. "*" is every member of an object.
void walk(Value *cur, const std::vector<std::string> &tokens, std::size_t ti, std::vector<Target> &out) {
    if (!cur->IsObject())
        return;
    std::string name = tokens[ti];
    std::size_t depth = 0;
    while (name.size() >= 2 && name.compare(name.size() - 2, 2, "[]") == 0) {
        name.resize(name.size() - 2);
        ++depth;
    }
    std::vector<Target> reached;
    if (name == "*") {
        for (Value::MemberIterator it = cur->MemberBegin(); it != cur->MemberEnd(); ++it) {
            Target t = {cur, false, 0, it->name.GetString(), &it->value};
            reached.push_back(t);
        }
    } else if (cur->HasMember(name.c_str())) {
        Target t = {cur, false, 0, name, &(*cur)[name.c_str()]};
        reached.push_back(t);
    }
    for (std::size_t level = 0; level < depth; ++level) {
        std::vector<Target> next;
        for (std::size_t i = 0; i < reached.size(); ++i) {
            if (!reached[i].node->IsArray())
                continue;
            for (rapidjson::SizeType k = 0; k < reached[i].node->Size(); ++k) {
                Target t = {reached[i].node, true, k, std::string(), &(*reached[i].node)[k]};
                next.push_back(t);
            }
        }
        reached.swap(next);
    }
    for (std::size_t i = 0; i < reached.size(); ++i) {
        if (ti + 1 == tokens.size())
            out.push_back(reached[i]);
        else
            walk(reached[i].node, tokens, ti + 1, out);
    }
}

std::string entry_kind_of(const std::string &field_kind) {
    if (field_kind == "nail")
        return "nails";
    if (field_kind == "spool")
        return "spools";
    return field_kind;
}

enum Mutation { kDrop, kTruncate, kReorder, kRewrite };
const char *mutation_name(Mutation m) {
    return m == kDrop ? "drop" : m == kTruncate ? "truncate" : m == kReorder ? "reorder" : "rewrite";
}

// Applies the mutation; false when it does not apply to this value or would leave it as it is.
bool mutate(const Target &t, Mutation m, Document::AllocatorType &a, const std::string &field) {
    Value &v = *t.node;
    const std::string before = dump(v);
    switch (m) {
    case kDrop:
        if (is_default(field, v))
            return false; // an optional member left out means its default: not a loss
        if (t.in_array)
            t.container->Erase(t.container->Begin() + t.index);
        else
            t.container->RemoveMember(t.key.c_str());
        return true;
    case kTruncate:
        if (v.IsString()) {
            std::string s(v.GetString(), v.GetStringLength());
            if (s.empty())
                return false;
            std::size_t cut = s.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
                --cut;
            s.resize(cut);
            v.SetString(s.c_str(), static_cast<rapidjson::SizeType>(s.size()), a);
            return true;
        }
        if (v.IsArray()) {
            if (v.Size() == 0)
                return false;
            v.PopBack();
            return true;
        }
        if (v.IsNumber() && !v.IsBool()) {
            const double x = v.GetDouble();
            if (x != std::floor(x)) {
                v.SetDouble(std::trunc(x));
                return true;
            }
            if (x >= 10) {
                v.SetDouble(std::floor(x / 10));
                return true;
            }
        }
        return false;
    case kReorder: {
        if (!v.IsArray() || v.Size() < 2)
            return false;
        std::vector<std::string> items;
        for (rapidjson::SizeType i = 0; i < v.Size(); ++i)
            items.push_back(dump(v[i]));
        std::vector<std::string> turned(items.rbegin(), items.rend());
        if (turned == items) {
            turned = items;
            std::rotate(turned.begin(), turned.begin() + 1, turned.end());
            if (turned == items)
                return false; // every item is the same: no order to lose
        }
        Value out(rapidjson::kArrayType);
        for (std::size_t i = 0; i < turned.size(); ++i) {
            Document tmp;
            tmp.Parse(turned[i].c_str());
            Value item;
            item.CopyFrom(tmp, a);
            out.PushBack(item, a);
        }
        v = out;
        return true;
    }
    case kRewrite:
        if (v.IsBool()) {
            v.SetBool(!v.GetBool());
        } else if (v.IsNumber()) {
            v.SetDouble(v.GetDouble() + (v.GetDouble() == std::floor(v.GetDouble()) ? 1 : 0.5));
        } else if (v.IsString()) {
            const std::string s = std::string(v.GetString(), v.GetStringLength()) + "x";
            v.SetString(s.c_str(), static_cast<rapidjson::SizeType>(s.size()), a);
        } else {
            v.SetString("rewritten", a);
        }
        return dump(v) != before;
    }
    return false;
}

// The failure names the field: the key is the field, the array that holds it (an element dropped or truncated is
// reported on its array), the object that holds the free key (manifest.entries.*), or, when a reorder
// moved the items of a list, an item of that list.
bool names_field(const std::string &field, const std::string &key, Mutation m) {
    std::string up = field;
    if (key == up)
        return true;
    while (up.size() >= 2 && up.compare(up.size() - 2, 2, "[]") == 0) {
        up.resize(up.size() - 2);
        if (key == up)
            return true;
    }
    if (field.size() > 2 && field.compare(field.size() - 2, 2, ".*") == 0 && key == field.substr(0, field.size() - 2))
        return true;
    if (key == field + "[]")
        return true;
    return m == kReorder && (key.compare(0, field.size() + 2, field + "[]") == 0 || key.compare(0, field.size() + 1, field + ".") == 0);
}

bool contains_key(const Failures &f, const std::string &field, Mutation m) {
    for (std::size_t i = 0; i < f.size(); ++i)
        if (names_field(field, f[i].key, m))
            return true;
    return false;
}

// Fields that the writer derives: it may leave them out, so that dropping one is not a loss. The other three
// mutations are still caught when the field is present.
bool derived(const std::string &field) {
    static const char *names[] = {"image.source.format", "image.source.size",   "image.target.format", "image.target.size",
                                  "image.thumbnail.format", "image.thumbnail.size", "result.thumbnail.format",
                                  "result.thumbnail.size", "result.settings.size"};
    for (std::size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (field == names[i])
            return true;
    return false;
}

} // namespace

namespace {

// True for the member `prefix` and the members below it.
bool within(const std::string &field, const std::string &prefix) {
    return field == prefix || field.compare(0, prefix.size() + 1, prefix + ".") == 0;
}

// The project a field is rewritten in. A value that a choice makes present is held only by the project that makes
// that choice (ADR 0025 decision 6 for the placement objects; the same for the fill pattern, the algorithm and the
// optional result name, which the typical project does not hold): the density object in "matrix-density", the mesh
// object in "matrix-mesh", the polygonal patterns in "jobs-polygon-squares", the metaheuristic in "jobs-hatching-max",
// the result name in "max". The edge and motif objects of an anchored image are in their own variants, and every other field (the outline included) is in the typical "matrix".
std::string project_of(const std::string &field) {
    if (within(field, "jobs.images.*.anchored.density"))
        return "matrix-density";
        if (within(field, "jobs.images.*.anchored.edge"))
        return "anchored-edge-typical";
    if (within(field, "jobs.images.*.anchored.motif"))
        return "anchored-motif";
    if (within(field, "jobs.images.*.anchored.mesh"))
        return "anchored-mesh-typical";
    if (within(field, "jobs.strings.*.compute.polygonal_patterns"))
        return "jobs-polygon-squares";
    if (within(field, "jobs.strings.*.compute.metaheuristic"))
        return "jobs-hatching-max";
    if (field == "jobs.strings.*.compute.result_name")
        return "max";
    return "matrix";
}

// Rewrites, in the project built from `project`, every field that project_of gives to it. A field with no value in
// that project fails: it is not skipped.
void check_project(const std::string &project, const std::vector<std::string> &fields, const Ignore &ig,
                   std::size_t &checked, std::vector<std::string> &not_applicable) {
    fstest::ScratchDir dir("flossy");
    Builder builder(buildable_entries(project));
    builder.build_all();
    const std::string path = dir.file("a.loomora");
    // The save keeps the time stamp of the entries (the manifest of the variant), as the reader compares it.
    const std::string modified = (*builder.entries().at("manifest.json").doc)["modified_at"].GetString();
    save_editor(builder.editor(), path, modified.c_str());
    const Entries expected = remap(builder.entries(), builder.ids());

    Opened o(path);
    const Source actual = read_all(o.get());
    // The reader itself passes: any difference below comes from the double.
    {
        const Failures base = compare(expected, actual, ig);
        INFO(describe(base));
        REQUIRE(base.empty());
    }

    for (std::size_t fi = 0; fi < fields.size(); ++fi) {
        const std::string &field = fields[fi];
        // spec 014 removes the top-level compute_nails member: it is an unknown member now, not a field.
        if (within(field, "jobs.compute_nails") || project_of(field) != project)
            continue;
        if (ig.count(field)) // set by the producer, not compared (see producer_ignore)
            continue;
        const std::size_t dot = field.find('.');
        const std::string kind = field.substr(0, dot);
        const std::vector<std::string> tokens = split(field.substr(dot + 1), '.');
        const std::string entry_kind_wanted = entry_kind_of(kind);
        for (int mi = 0; mi < 4; ++mi) {
            const Mutation m = static_cast<Mutation>(mi);
            if (m == kDrop && derived(field))
                continue;
            if (m == kReorder && field == "manifest.required_features")
                continue; // a set of names: the order is not part of the content
            bool done = false;
            for (std::map<std::string, Bytes>::const_iterator e = actual.data.begin(); e != actual.data.end() && !done; ++e) {
                if (entry_kind(e->first) != entry_kind_wanted)
                    continue;
                // The nails and the spools are lists of items: each item is a root of the field.
                std::shared_ptr<Document> doc = parse(to_string(e->second));
                REQUIRE_FALSE(doc->HasParseError());
                std::vector<Value *> roots;
                if (kind == "nail" || kind == "spool") {
                    Value &list = (*doc)[kind == "nail" ? "nails" : "spools"];
                    for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
                        roots.push_back(&list[i]);
                } else {
                    roots.push_back(doc.get());
                }
                for (std::size_t r = 0; r < roots.size() && !done; ++r) {
                    std::vector<Target> targets;
                    walk(roots[r], tokens, 0, targets);
                    for (std::size_t ti = 0; ti < targets.size() && !done; ++ti) {
                        // A fresh copy for every try: the value is changed in place.
                        std::shared_ptr<Document> work = copy_of(*doc);
                        std::vector<Value *> wroots;
                        if (kind == "nail" || kind == "spool") {
                            Value &list = (*work)[kind == "nail" ? "nails" : "spools"];
                            for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
                                wroots.push_back(&list[i]);
                        } else {
                            wroots.push_back(work.get());
                        }
                        std::vector<Target> wt;
                        walk(wroots[r], tokens, 0, wt);
                        REQUIRE(wt.size() == targets.size());
                        if (!mutate(wt[ti], m, work->GetAllocator(), field))
                            continue;
                        Source lossy = actual;
                        lossy.data[e->first] = to_bytes(dump(*work));
                        const Failures f = compare(expected, lossy, ig);
                        INFO(std::string(mutation_name(m)) + " of " + field + " in " + e->first);
                        INFO(describe(f));
                        CHECK(contains_key(f, field, m));
                        ++checked;
                        done = true;
                    }
                }
            }
            if (!done && m == kRewrite && derived(field)) {
                // The writer left this member out of every entry reference: the double adds it with a wrong value
                // (a size that is not the size of the entry, a format that is not the format of the image).
                const std::size_t cut = field.rfind('.');
                const std::vector<std::string> parent_tokens = split(field.substr(dot + 1, cut - dot - 1), '.');
                const std::string member = field.substr(cut + 1);
                for (std::map<std::string, Bytes>::const_iterator e = actual.data.begin(); e != actual.data.end() && !done; ++e) {
                    if (entry_kind(e->first) != entry_kind_wanted)
                        continue;
                    std::shared_ptr<Document> work = parse(to_string(e->second));
                    std::vector<Target> parents;
                    walk(work.get(), parent_tokens, 0, parents);
                    if (parents.empty() || !parents[0].node->IsObject() || parents[0].node->HasMember(member.c_str()))
                        continue;
                    Document::AllocatorType &a = work->GetAllocator();
                    if (member == "size")
                        parents[0].node->AddMember("size", 1, a);
                    else
                        parents[0].node->AddMember("format", "bmp", a);
                    Source lossy = actual;
                    lossy.data[e->first] = to_bytes(dump(*work));
                    const Failures f = compare(expected, lossy, ig);
                    INFO("add a wrong " + member + " to " + field + " in " + e->first);
                    INFO(describe(f));
                    CHECK(contains_key(f, field, m));
                    ++checked;
                    done = true;
                }
            }
            if (!done) {
                not_applicable.push_back(field + " " + mutation_name(m));
                // Dropping and rewriting apply to any field that exists: a field with no value in the project
                // (or that the matrix covers only in a variant) is a hole of this test.
                if (m == kRewrite)
                    FAIL_CHECK("no value of " << field << " in the project the matrix builds: it cannot be rewritten");
            }
        }
    }
}

} // namespace

TEST_CASE("field_matrix.lossy_double", "[field_matrix]") {
    const std::vector<std::string> fields = Matrix::get().fields();
    REQUIRE(fields.size() > 150);
    const Ignore ig = producer_ignore();
    std::size_t checked = 0;
    std::vector<std::string> not_applicable;
    for (const char *project : {"matrix", "matrix-density", "anchored-mesh-typical", "anchored-edge-typical", "anchored-motif", "jobs-polygon-squares", "jobs-hatching-max", "max"})
        check_project(project, fields, ig, checked, not_applicable);
    CAPTURE(checked, not_applicable.size());
    CHECK(checked > 3 * fields.size() / 2);
    // What does not apply is truncating or reordering a value that cannot be (a boolean, an object, one item);
    // the list is shown with a failure.
    for (std::size_t i = 0; i < not_applicable.size(); ++i)
        UNSCOPED_INFO("not applicable: " << not_applicable[i]);
}
