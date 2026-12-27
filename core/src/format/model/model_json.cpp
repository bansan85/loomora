#include "format/model/model_json.hpp"

#include <cmath>
#include <cstdint>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace loomora {
namespace format {
namespace model {

using json::Fields;
using json::Value;

namespace {

const std::size_t kBig = 1u << 20; // the length rules are the model's check_* functions

std::string index_path(const std::string &base, rapidjson::SizeType i) {
    return base + "[" + json::dec(i) + "]";
}

const Value &array_of(const Value &v, const std::string &entry, const std::string &path) {
    if (!v.IsArray())
        json::fail(entry, "schema.type", path + " must be an array");
    return v;
}

void fail_value(const std::string &entry, const std::string &message) {
    json::fail(entry, "schema.value", message);
}

std::string str(const Fields &f, const char *name) { return f.string(name, kBig); }

std::string opt_str(const Fields &f, const char *name) { return f.has(name) ? f.string(name, kBig) : std::string(); }

void number3(const Value &v, double out[3], const std::string &entry, const std::string &path) {
    array_of(v, entry, path);
    if (v.Size() != 3)
        fail_value(entry, path + " must have 3 numbers");
    for (rapidjson::SizeType i = 0; i < 3; ++i)
        out[i] = json::as_number(v[i], entry, index_path(path, i));
}

void parse_entry_ref(const Fields &parent, const char *name, EntryRef &ref) {
    const Fields f = parent.object(name);
    ref.entry = str(f, "entry");
    ref.format = opt_str(f, "format");
    ref.size = f.has("size") ? static_cast<std::int64_t>(f.u64("size")) : -1;
}

void parse_shape(const Value &v, Shape &s, const std::string &entry, const std::string &path) {
    const Fields f(v, entry, path);
    s.type = str(f, "type");
    s.params_json = "{}";
    if (const Value *p = f.find("params")) {
        if (!p->IsObject())
            json::fail(entry, "schema.type", f.path_of("params") + " must be an object");
        s.params_json = dump_json(*p);
    }
    const std::string ppath = f.path_of("polyline");
    const Value &poly = f.array("polyline");
    s.polyline.clear();
    s.polyline.reserve(poly.Size());
    for (rapidjson::SizeType i = 0; i < poly.Size(); ++i) {
        const Value &pt = poly[i];
        const std::string at = index_path(ppath, i);
        array_of(pt, entry, at);
        if (pt.Size() != 2)
            fail_value(entry, at + " must be [x, y]");
        s.polyline.push_back(Point(json::as_number(pt[0], entry, index_path(at, 0)),
                                   json::as_number(pt[1], entry, index_path(at, 1))));
    }
}

// A signed integer member, as a whole number from -2^53 to 2^53 (the range a double holds exactly).
std::int64_t signed_integer(const Fields &f, const char *name) {
    const double kLimit = 9007199254740992.0; // 2^53
    const Value &v = f.get(name);
    const std::string path = f.path_of(name);
    if (!v.IsNumber())
        json::fail(f.entry(), "schema.type", path + " must be an integer");
    if (v.IsInt64()) {
        const std::int64_t x = v.GetInt64();
        if (x >= -(static_cast<std::int64_t>(1) << 53) && x <= (static_cast<std::int64_t>(1) << 53))
            return x;
    } else if (v.IsDouble()) {
        const double d = v.GetDouble();
        if (d >= -kLimit && d <= kLimit && d == std::floor(d))
            return static_cast<std::int64_t>(d);
    }
    json::fail(f.entry(), "schema.value", path + " must be an integer from -2^53 to 2^53");
}

} // namespace

void read_layout_motif(const Fields &layout, Layout &out) {
    out.has_motif = false;
    out.motif = ::loomora::placement::Motif();
    const Value *member = layout.find("motif");
    if (member == nullptr)
        return;
    // A layout keeps the object of its own pattern only (motif-layout.md section 1): the writer
    // writes no other, so another one is refused here.
    if (member->IsObject()) {
        static const char *const objects[] = {"hatching", "triangulation", "polygonal_patterns",
                                              "eulerian_path"};
        const Value::ConstMemberIterator pattern = member->FindMember("pattern");
        const std::string owner = pattern != member->MemberEnd() && pattern->value.IsString()
                                      ? std::string(pattern->value.GetString(), pattern->value.GetStringLength())
                                      : std::string();
        for (std::size_t i = 0; i < sizeof objects / sizeof objects[0]; ++i)
            if (owner != objects[i] && member->HasMember(objects[i]))
                json::fail(layout.entry(),
                           ::loomora::placement::refusal_token(
                               ::loomora::placement::RefusalCode::kForeignMember),
                           layout.path_of("motif") + ": " + objects[i] + " is not a member of " + owner);
    }
    // The text goes to the one parser of the motif: it checks the closed member lists, the tokens
    // and the ranges, and gives the refusal code.
    ::loomora::placement::Motif motif;
    ::loomora::placement::Refusal refusal;
    if (!::loomora::placement::parse_motif(dump_json(*member), motif, refusal))
        json::fail(layout.entry(), ::loomora::placement::refusal_token(refusal.code),
                   layout.path_of("motif") + ": " + refusal.reason);
    out.has_motif = true;
    out.motif = motif;
}

void read_result_run_members(const Fields &result, Result &out) {
    out.added_nails.clear();
    out.added_strings = 0;
    out.duplicated_strings = 0;
    out.left_out_strings = 0;
    out.has_stop_reason = result.has("stop_reason");
    out.stop_reason = out.has_stop_reason ? result.u32("stop_reason") : 0;
    if (result.has("added_nails")) {
        const std::string path = result.path_of("added_nails");
        const Value &list = array_of(result.get("added_nails"), result.entry(), path);
        out.added_nails.reserve(list.Size());
        for (rapidjson::SizeType i = 0; i < list.Size(); ++i) {
            const Fields g(list[i], result.entry(), index_path(path, i));
            AddedNail nail;
            nail.index = g.u32("index");
            nail.x_um = signed_integer(g, "x_um");
            nail.y_um = signed_integer(g, "y_um");
            out.added_nails.push_back(nail);
        }
    }
    if (result.has("added_strings"))
        out.added_strings = result.u64("added_strings");
    if (result.has("duplicated_strings"))
        out.duplicated_strings = result.u64("duplicated_strings");
    if (result.has("left_out_strings"))
        out.left_out_strings = result.u64("left_out_strings");
}

std::string dump_json(const Value &value) {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
    return std::string(buffer.GetString(), buffer.GetSize());
}

void parse_export_settings(const Fields &object, ExportSettings &out) {
    const std::string entry = object.entry();
    out = ExportSettings();
    if (object.has("safety_margin_percent")) {
        out.has_safety_margin_percent = true;
        out.safety_margin_percent = object.number("safety_margin_percent");
    }
    if (object.has("feed_rate")) {
        out.has_feed_rate = true;
        out.feed_rate = object.number("feed_rate");
    }
    if (object.has("transfer")) {
        const Fields t = object.object("transfer");
        out.has_transfer = true;
        if (!parse_profile(str(t, "profile"), out.transfer.profile))
            fail_value(entry, t.path_of("profile") + " must be full or light");
        if (!parse_export_results(str(t, "results"), out.transfer.results))
            fail_value(entry, t.path_of("results") + " must be all or selected");
        const Value &a = t.array("checked");
        const std::string path = t.path_of("checked");
        out.transfer.checked.clear();
        out.transfer.checked.reserve(a.Size());
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i)
            out.transfer.checked.push_back(json::as_u32(a[i], entry, index_path(path, i)));
    }
    if (object.has("template")) {
        const Fields t = object.object("template");
        out.has_template = true;
        if (!parse_export_paper(str(t, "paper"), out.template_settings.paper))
            fail_value(entry, t.path_of("paper") + " must be A4 or A3");
        if (!parse_export_output(str(t, "output"), out.template_settings.output))
            fail_value(entry, t.path_of("output") + " must be pdf or printer");
        out.template_settings.printer = str(t, "printer");
        out.template_settings.margin_mm = t.number("margin_mm");
        out.template_settings.overlap_mm = t.number("overlap_mm");
    }
    if (object.has("nail_file")) {
        const Fields t = object.object("nail_file");
        out.has_nail_file = true;
        if (!parse_export_nail_file(str(t, "format"), out.nail_file.format))
            fail_value(entry, t.path_of("format") + " must be csv, json, dxf, svg or gcode");
        out.nail_file.feed_rate = t.number("feed_rate");
    }
    if (object.has("nail_plan")) {
        const Fields t = object.object("nail_plan");
        out.has_nail_plan = true;
        if (!parse_export_paper(str(t, "paper"), out.nail_plan.paper))
            fail_value(entry, t.path_of("paper") + " must be A4 or A3");
    }
}

void parse_manifest(const Value &root, Manifest &m, const std::string &entry) {
    const Fields f(root, entry, "");
    {
        const Fields fmt = f.object("format");
        m.format.name = str(fmt, "name");
        m.format.major = fmt.u32("major");
        m.format.minor = fmt.u32("minor");
    }
    if (!parse_version(str(f, "min_reader"), m.min_reader))
        fail_value(entry, "min_reader must be \"M.m\"");
    m.project_id = str(f, "project_id");
    m.title = str(f, "title");
    m.created_at = str(f, "created_at");
    m.modified_at = str(f, "modified_at");
    {
        const Fields g = f.object("generator");
        m.generator.application = str(g, "application");
        m.generator.version = str(g, "version");
        m.generator.platform = str(g, "platform");
        m.generator.architecture = str(g, "architecture");
    }
    if (!parse_profile(str(f, "profile"), m.profile))
        fail_value(entry, "profile must be full or light");
    m.editable = f.boolean("editable");
    {
        const Fields c = f.object("counts");
        m.counts.frames = c.u64("frames");
        m.counts.layouts = c.u64("layouts");
        m.counts.images = c.u64("images");
        m.counts.spools = c.u64("spools");
        m.counts.results = c.u64("results");
    }
    {
        const Fields n = f.object("next_id");
        m.next_id.frame = n.u64("frame");
        m.next_id.layout = n.u64("layout");
        m.next_id.image = n.u64("image");
        m.next_id.spool = n.u64("spool");
        m.next_id.result = n.u64("result");
    }
    {
        const Fields o = f.object("order");
        struct Slot {
            const char *name;
            std::vector<std::uint32_t> *list;
        };
        const Slot slots[] = {{"frames", &m.order.frames}, {"layouts", &m.order.layouts},
                              {"images", &m.order.images}, {"spools", &m.order.spools},
                              {"results", &m.order.results}};
        for (std::size_t s = 0; s < 5; ++s) {
            const Value &a = o.array(slots[s].name);
            const std::string path = o.path_of(slots[s].name);
            slots[s].list->clear();
            slots[s].list->reserve(a.Size());
            for (rapidjson::SizeType i = 0; i < a.Size(); ++i)
                slots[s].list->push_back(json::as_u32(a[i], entry, index_path(path, i)));
        }
    }
    {
        const Value &a = f.array("required_features");
        m.required_features.clear();
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i)
            m.required_features.push_back(
                json::as_string(a[i], entry, index_path("required_features", i), kBig));
    }
    {
        const Value &e = f.get("entries");
        if (!e.IsObject())
            json::fail(entry, "schema.type", "entries must be an object");
        m.entries.clear();
        m.entries.reserve(e.MemberCount());
        for (Value::ConstMemberIterator it = e.MemberBegin(); it != e.MemberEnd(); ++it) {
            ManifestEntry me;
            me.path.assign(it->name.GetString(), it->name.GetStringLength());
            const Fields g(it->value, entry, "entries[" + me.path + "]");
            me.size = g.u64("size");
            me.sha256 = str(g, "sha256");
            m.entries.push_back(me);
        }
    }
    m.export_settings = ExportSettings();
    if (f.has("export"))
        parse_export_settings(f.object("export"), m.export_settings);
    m.extensions_json = "{}";
    if (const Value *x = f.find("extensions")) {
        if (!x->IsObject())
            json::fail(entry, "schema.type", "extensions must be an object");
        m.extensions_json = dump_json(*x);
    }
}

void parse_spools(const Value &root, std::vector<Spool> &out, std::vector<std::string> *texts,
                  const std::string &entry) {
    const Fields f(root, entry, "");
    const Value &a = f.array("spools");
    out.clear();
    if (texts != nullptr)
        texts->clear();
    for (rapidjson::SizeType i = 0; i < a.Size(); ++i) {
        const Fields s(a[i], entry, index_path("spools", i));
        Spool sp;
        sp.id = s.u32("id");
        sp.name = str(s, "name");
        sp.color = str(s, "color");
        sp.opacity = s.number("opacity");
        sp.diameter_mm = s.number("diameter_mm");
        if (s.has("available_length_mm")) {
            sp.has_available_length = true;
            sp.available_length_mm = s.number("available_length_mm");
        }
        if (s.has("material")) {
            sp.has_material = true;
            sp.material = str(s, "material");
        }
        if (s.has("domain") && !parse_domain(str(s, "domain"), sp.domain))
            fail_value(entry, s.path_of("domain") + " must be exterior, interior or both");
        out.push_back(sp);
        if (texts != nullptr)
            texts->push_back(dump_json(a[i]));
    }
}

void parse_frame(const Value &root, Frame &fr, const std::string &entry) {
    const Fields f(root, entry, "");
    fr.id = f.u32("id");
    fr.name = str(f, "name");
    if (!parse_frame_kind(str(f, "kind"), fr.kind))
        fail_value(entry, "kind must be 2d or 3d");
    {
        const Fields d = f.object("dimensions");
        fr.width_mm = d.number("width_mm");
        fr.height_mm = d.number("height_mm");
        fr.depth_mm = d.has("depth_mm") ? d.number("depth_mm") : 0;
    }
    fr.background = str(f, "background");
    parse_shape(f.get("outline"), fr.outline, entry, "outline");
    fr.exclusions.clear();
    {
        const Value &a = f.array("exclusions");
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i) {
            Shape s;
            parse_shape(a[i], s, entry, index_path("exclusions", i));
            fr.exclusions.push_back(s);
        }
    }
    if (!parse_surface(str(f, "surface"), fr.surface))
        fail_value(entry, "surface is not one of plane, mesh, primitive, extrusion, revolution, csg");
    fr.body = kBodyNone;
    if (f.has("body") && !parse_body(str(f, "body"), fr.body))
        fail_value(entry, "body must be solid, shell or guide");
    fr.has_mesh = false;
    if (f.has("mesh")) {
        const Fields m = f.object("mesh");
        fr.has_mesh = true;
        MeshInfo &mi = fr.mesh;
        mi = MeshInfo();
        mi.vertices = m.u64("vertices");
        mi.triangles = m.u64("triangles");
        mi.watertight = m.boolean("watertight");
        mi.manifold = m.boolean("manifold");
        mi.has_normals = m.boolean("has_normals");
        mi.uvs_member = m.has("has_uvs");
        mi.has_uvs = mi.uvs_member ? m.boolean("has_uvs") : false;
        if (m.has("source")) {
            const Fields s = m.object("source");
            mi.has_source = true;
            mi.source_name = str(s, "name");
            mi.source_sha256 = opt_str(s, "sha256");
        }
        if (const Value *c = m.find("construction"))
            mi.construction_json = dump_json(*c);
        mi.attached_source = opt_str(m, "attached_source");
    }
}

void refuse_foreign_members(const Value &object, const char *const *names, std::size_t count,
                            const std::string &entry) {
    for (Value::ConstMemberIterator m = object.MemberBegin(); m != object.MemberEnd(); ++m) {
        const std::string key(m->name.GetString(), m->name.GetStringLength());
        int index = 0;
        if (!lookup_name(names, count, key, index))
            json::fail(entry, "foreign_member", "member \"" + key + "\" is not allowed here");
    }
}

void parse_anchored(const Value &root, AnchoredSet &out, const std::string &entry) {
    // The members of anchored.json: the whole object is closed (ADR 0028, ADR 0048 point 2).
    static const char *const kMembers[] = {"id", "name", "image"};
    refuse_foreign_members(root, kMembers, sizeof(kMembers) / sizeof(kMembers[0]), entry);
    const Fields f(root, entry, "");
    AnchoredSet s;
    s.id = f.u32("id");
    if (s.id == 0)
        fail_value(entry, "id must be 1 or more");
    s.name = f.string("name", kMaxNameBytes); // UTF-8 is checked by the DOM parse
    s.image = f.u32("image");
    if (s.image == 0)
        fail_value(entry, "image must be 1 or more");
    out = s;
}

void parse_layout(const Value &root, Layout &out, const std::string &entry) {
    const Fields f(root, entry, "");
    out.id = f.u32("id");
    out.name = str(f, "name");
    out.frame = f.u32("frame");
    out.nail_count = f.u64("nail_count");
    if (f.has("x_mm"))
        out.x_mm = f.number("x_mm");
    if (f.has("y_mm"))
        out.y_mm = f.number("y_mm");
    read_layout_motif(f, out);
}

void parse_image(const Value &root, Image &im, const std::string &entry) {
    const Fields f(root, entry, "");
    im.id = f.u32("id");
    im.name = str(f, "name");
    if (!parse_color_mode(str(f, "color_mode"), im.color_mode))
        fail_value(entry, "color_mode must be bw, gray or color");
    if (!parse_image_shape(str(f, "shape"), im.shape))
        fail_value(entry, "shape is not one of circle, landscape, portrait, square, free");
    im.width_px = f.u64("width_px");
    im.height_px = f.u64("height_px");
    if (f.has("width_cm")) {
        im.has_width_cm = true;
        im.width_cm = f.number("width_cm");
    }
    im.has_source = f.has("source");
    if (im.has_source)
        parse_entry_ref(f, "source", im.source);
    im.has_target = f.has("target");
    if (im.has_target)
        parse_entry_ref(f, "target", im.target);
    parse_entry_ref(f, "thumbnail", im.thumbnail);
}

void parse_bookmarks(const Value &list, const std::string &entry, const std::string &path,
                     std::vector<Bookmark> &out) {
    array_of(list, entry, path);
    out.clear();
    out.reserve(list.Size());
    for (rapidjson::SizeType i = 0; i < list.Size(); ++i) {
        const Fields g(list[i], entry, index_path(path, i));
        Bookmark bookmark;
        bookmark.step = g.u64("step");
        out.push_back(bookmark);
    }
}

void parse_result(const Value &root, Result &r, const std::string &entry) {
    const Fields f(root, entry, "");
    r.id = f.u32("id");
    r.name = str(f, "name");
    r.created_at = str(f, "created_at");
    r.frame = f.u32("frame");
    r.has_layout = f.has("layout");
    r.layout = r.has_layout ? f.u32("layout") : 0;
    r.has_nails = f.has("nails");
    if (r.has_nails)
        parse_entry_ref(f, "nails", r.nails);
    r.images.clear();
    {
        const Value &a = f.array("images");
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i) {
            const Fields g(a[i], entry, index_path("images", i));
            ResultImage ri;
            ri.image = g.u32("image");
            if (g.has("view")) {
                const Fields v = g.object("view");
                ri.has_view = true;
                number3(v.get("position"), ri.view.position, entry, v.path_of("position"));
                number3(v.get("target"), ri.view.target, entry, v.path_of("target"));
                number3(v.get("up"), ri.view.up, entry, v.path_of("up"));
                if (!parse_projection(str(v, "projection"), ri.view.projection))
                    fail_value(entry, v.path_of("projection") + " must be orthographic or perspective");
                ri.view.size = v.has("size") ? v.number("size") : 0;
                ri.view.fov_deg = v.has("fov_deg") ? v.number("fov_deg") : 0;
                ri.view.weight = v.number("weight");
            }
            r.images.push_back(ri);
        }
    }
    r.spools.clear();
    {
        const Value &a = f.array("spools");
        for (rapidjson::SizeType i = 0; i < a.Size(); ++i) {
            const Fields g(a[i], entry, index_path("spools", i));
            ResultSpool rs;
            rs.spool = g.u32("spool");
            rs.length_mm = g.number("length_mm");
            r.spools.push_back(rs);
        }
    }
    r.steps = f.u64("steps");
    r.levels = f.boolean("levels");
    parse_entry_ref(f, "thumbnail", r.thumbnail);
    r.has_settings = f.has("settings");
    if (r.has_settings)
        parse_entry_ref(f, "settings", r.settings);
    r.bookmarks.clear();
    if (f.has("bookmarks"))
        parse_bookmarks(f.get("bookmarks"), entry, f.path_of("bookmarks"), r.bookmarks);
    // The String snapshot is kept as it is, compact: the model does not read its members.
    r.string_json.clear();
    if (f.has("string")) {
        if (!f.get("string").IsObject())
            fail_value(entry, f.path_of("string") + " must be an object");
        r.string_json = dump_json(f.get("string"));
    }
    read_result_run_members(f, r);
}

} // namespace model
} // namespace format
} // namespace loomora
