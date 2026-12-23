// T069 (spec 004, User Story 5): the exports of a stored result, `exports.*`, through the PUBLIC C API only.
//
// Every instruction and machine file is read back by the parser of this file and compared with the stored
// sequence of the result (loomora_result_read_steps), its spools (the result item) and the labels of its layout
// (loomora_layout_nail_label), step by step: nail id, label, spool, rotation, type and level, in weaving order.
// The PDF template is checked by tools/pdf_check.py (standard library, independent of the library).
//
// The grammars below are the ones these tests fix for the writers of core/src/exports/ (T073 to T075). A file
// that does not follow them fails here.
//
//   Text list (loomora_export_instructions, kTextList): one line per step, "key=value" fields separated by
//       spaces: step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0   (label=- when the nail has none)
//   CSV list (loomora_export_instructions, kCsvList): a header line, then one row per step; the columns are
//       found by their names: step,nail,label,spool,dir,type,level   (empty label when the nail has none)
//   Weaving G-code (loomora_export_machine, kGcode): the same key=value fields in a line of each step (a line
//       holding a "step=" token); the motion words of the other lines are not checked.
//   Structured SVG (loomora_export_machine, kSvg): the same key=value fields in an XML comment of each step
//       (a line holding a "step=" token).
//   Machine JSON (loomora_export_machine, kJson): an array; element k is step k+1, with the members step,
//       from_nail, from_side, to_nail, to_side, spool_id, type, level and label (null when none). from_nail and
//       from_side are the nail and the rotation of the previous record of the same spool, null for the first
//       record of a spool. The members of requirements §8.3 are all there; type and label are added.
//   Machine CSV (loomora_export_machine, kMachineCsv): a header naming the members of the machine JSON, then
//       one row per step; an empty from_nail, from_side or label cell is null (none).
//
//   spool: the spool identifier (not its index in the selection of the result); dir and side: CW or CCW
//   (rotation 0 or 1); type: segment (0), start (1) or end (2); label: the layout label of the nail, "" when none.
//
// Format selectors: the values below are fixed by these tests for T074 and T075; they are not in the header.
//
// PDF template (loomora_export_pdf_template): the options fix a 1:1 scale, A4, a 5 mm overlap, no glue margin
// and registration marks. The drawing is the 200 nails of the layout with their 2 mm diameters: a 402 mm square.
// Each tile advances by the page side minus the overlap, so A4 needs ceil((402 - 5) / (210 - 5)) = 2 tiles
// across and ceil((402 - 5) / (297 - 5)) = 2 tiles down, in either orientation: 4 pages.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../format/fs_test_util.hpp"
#include "../multi_project.hpp"
#include "nail_plan_read.hpp"

// The PDF checker: the Python of the build and tools/pdf_check.py (core/tests/CMakeLists.txt).
#ifndef EXPORTS_PYTHON
#define EXPORTS_PYTHON "python"
#endif
#ifndef EXPORTS_PDF_CHECK
#define EXPORTS_PDF_CHECK "tools/pdf_check.py"
#endif

// The export calls are declared by loomora_export.h (included through loomora.h), which this file uses as it is.

namespace {

typedef basic_project::Bytes Bytes;

// Format selectors (see the comment at the top of the file).
const int32_t kTextList = 1;   // loomora_export_instructions: text list
const int32_t kCsvList = 2;    // loomora_export_instructions: CSV list
const int32_t kGcode = 1;      // loomora_export_machine: weaving G-code
const int32_t kSvg = 2;        // loomora_export_machine: structured SVG
const int32_t kJson = 3;       // loomora_export_machine: machine JSON
const int32_t kMachineCsv = 4; // loomora_export_machine: machine CSV

const uint32_t kSpools = 3;
const uint32_t kSpoolIds[kSpools] = {2, 3, 1}; // the spool selection of the result, in this order
const uint32_t kSteps = 90;
const uint64_t kBigSteps = 5000000;
const size_t kMaxChunk = static_cast<size_t>(1) << 20; // a sink piece above 1 MiB would mean a buffered file

// One record of a sequence, as the export states it (or as the stored sequence gives it).
struct Rec {
    unsigned long step;
    unsigned long nail;
    std::string label;
    unsigned long spool;
    std::string dir;
    std::string type;
    unsigned long level;
    bool has_from;
    unsigned long from_nail;
    std::string from_dir;

    Rec() : step(0), nail(0), spool(0), level(0), has_from(false), from_nail(0) {}
};

int32_t collect(void *user, const uint8_t *data, size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

std::string as_text(const Bytes &bytes) { return std::string(bytes.begin(), bytes.end()); }

std::string label_of(uint32_t nail) { return nail % 5 == 0 ? "L" + std::to_string(nail) : std::string(); }

std::string dir_name(uint8_t rotation) { return rotation != 0 ? "CCW" : "CW"; }

std::string type_name(uint8_t type) { return type == 0 ? "segment" : type == 1 ? "start" : "end"; }

unsigned long number(const std::string &text) {
    REQUIRE(!text.empty());
    REQUIRE(text.find_first_not_of("0123456789") == std::string::npos);
    return std::strtoul(text.c_str(), nullptr, 10);
}

// The steps of the project as the stored sequence gives them: 2 spools with ids 1 to 3, 200 nails, a result
// with levels. Steps 1 to 3 are the starts of the three spools, steps N-2 to N the ends; the others go round.
std::vector<loomora_step> make_steps(uint32_t count) {
    std::vector<loomora_step> list(count);
    for (uint32_t i = 0; i < count; ++i) {
        loomora_step s = loomora_step();
        const bool first = i < kSpools;
        const bool last = i >= count - kSpools;
        s.spool_index = first ? i : last ? i - (count - kSpools) : (i * 5u + 1u) % kSpools;
        s.nail = (i * 7u + s.spool_index * 13u) % basic_project::kNailCount;
        s.rotation = static_cast<std::uint8_t>(i & 1u);
        s.type = static_cast<std::uint8_t>(first ? 1 : last ? 2 : 0);
        s.level = static_cast<std::uint8_t>(i % 3u);
        list[i] = s;
    }
    return list;
}

struct Fixture {
    uint32_t layout;
    uint32_t result;

    Fixture() : layout(0), result(0) {}
};

int32_t add_steps_result(loomora_editor *e, uint32_t frame, uint32_t layout, uint32_t image, uint32_t count,
                         uint32_t *id) {
    std::string spools;
    for (uint32_t k = 0; k < kSpools; ++k)
        spools += std::string(k ? "," : "") + "{\"spool\":" + basic_project::num(kSpoolIds[k]) +
                  ",\"length_mm\":" + basic_project::num(1000 + 10 * k) + "}";
    const std::string json = "{\"name\":\"Path\",\"created_at\":\"" + std::string(basic_project::kResultCreatedAt) +
                             "\",\"frame\":" + basic_project::num(frame) + ",\"layout\":" +
                             basic_project::num(layout) + ",\"images\":[{\"image\":" + basic_project::num(image) +
                             "}],\"spools\":[" + spools + "],\"levels\":true}";
    const std::vector<loomora_step> list = make_steps(count);
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    return loomora_editor_add_result(e, json.c_str(), &list[0], list.size(), &thumb[0], thumb.size(),
                                     "{\"algorithm\":\"greedy\",\"seed\":1}", id);
}

// Builds the project (3 spools, one 2D frame with its layout of 200 nails and labels on the nails 0, 5, 10,
// ..., one image, one result of `steps` steps) and returns its saved bytes.
Bytes build_and_save(uint32_t steps, Fixture *fx) {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Exports") == 0);
    REQUIRE(basic_project::add_spools(e, kSpools) == 0);
    uint32_t frame = 0;
    REQUIRE(basic_project::add_frame_and_layout(e, &frame, &fx->layout) == 0);
    for (uint32_t nail = 0; nail < basic_project::kNailCount; nail += 5)
        REQUIRE(loomora_editor_layout_set_label(e, fx->layout, nail, label_of(nail).c_str()) == 0);
    uint32_t image = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_steps_result(e, frame, fx->layout, image, steps, &fx->result) == 0);
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) == 0);
    if (report != nullptr)
        loomora_report_free(report);
    loomora_editor_close(e);
    return out;
}

// A saved project opened for use. The memory variant does not copy, so the bytes live as long as the handle.
class Opened {
  public:
    explicit Opened(const Bytes &bytes) : data_(bytes), p_(nullptr) {
        loomora_report *report = nullptr;
        REQUIRE(loomora_project_open_memory(data_.data(), data_.size(), nullptr, nullptr, &p_, &report) == 0);
        REQUIRE(p_ != nullptr);
        if (report != nullptr)
            loomora_report_free(report);
    }
    ~Opened() { loomora_project_close(p_); }
    const loomora_project *get() const { return p_; }

  private:
    Opened(const Opened &);
    Opened &operator=(const Opened &);
    Bytes data_;
    loomora_project *p_;
};

std::vector<loomora_step> stored_steps(const loomora_project *p, uint32_t result) {
    const int64_t count = loomora_result_step_count(p, result);
    REQUIRE(count > 0);
    std::vector<loomora_step> steps(static_cast<size_t>(count));
    REQUIRE(loomora_result_read_steps(p, result, 0, steps.size(), &steps[0]) == count);
    return steps;
}

// The nails of the layout as the stored project gives them (the PDF template takes them as input).
std::vector<loomora_nail> stored_nails(const loomora_project *p, uint32_t layout) {
    const int64_t count = loomora_layout_nail_count(p, layout);
    REQUIRE(count > 0);
    std::vector<loomora_nail> nails(static_cast<size_t>(count));
    REQUIRE(loomora_layout_read_nails(p, layout, 0, nails.size(), &nails[0]) == count);
    return nails;
}

std::string stored_label(const loomora_project *p, uint32_t layout, uint32_t nail) {
    uint8_t buf[256];
    const int64_t n = loomora_layout_nail_label(p, layout, nail, buf, sizeof buf);
    REQUIRE(n >= 0);
    REQUIRE(n < static_cast<int64_t>(sizeof buf));
    return std::string(buf, buf + n);
}

// The spool identifiers of the stored result, in the order of its selection (the result item, "spools").
std::vector<uint32_t> stored_spool_ids(const loomora_project *p, uint32_t result) {
    std::vector<uint8_t> buf(65536);
    const int64_t n = loomora_project_item_json(p, LOOMORA_KIND_RESULT, result, &buf[0], buf.size());
    REQUIRE(n > 0);
    REQUIRE(static_cast<size_t>(n) <= buf.size());
    const std::string text(buf.begin(), buf.begin() + n);
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE(!doc.HasParseError());
    REQUIRE(doc.HasMember("spools"));
    REQUIRE(doc["spools"].IsArray());
    std::vector<uint32_t> ids;
    for (rapidjson::SizeType i = 0; i < doc["spools"].Size(); ++i) {
        REQUIRE(doc["spools"][i].HasMember("spool"));
        ids.push_back(doc["spools"][i]["spool"].GetUint());
    }
    return ids;
}

// The sequence the stored result holds, with its labels and spool identifiers, step by step. The from fields are
// the previous record of the same spool (machine formats only).
std::vector<Rec> expected_sequence(const loomora_project *p, const Fixture &fx, const std::vector<loomora_step> &steps) {
    const std::vector<uint32_t> spools = stored_spool_ids(p, fx.result);
    std::vector<Rec> out;
    std::map<uint32_t, size_t> previous; // spool index -> index of its last record
    for (size_t i = 0; i < steps.size(); ++i) {
        const loomora_step &s = steps[i];
        Rec r;
        r.step = static_cast<unsigned long>(i + 1);
        r.nail = s.nail;
        r.label = stored_label(p, fx.layout, s.nail);
        r.spool = spools.at(s.spool_index);
        r.dir = dir_name(s.rotation);
        r.type = type_name(s.type);
        r.level = s.level;
        const std::map<uint32_t, size_t>::const_iterator it = previous.find(s.spool_index);
        r.has_from = it != previous.end();
        if (r.has_from) {
            r.from_nail = steps[it->second].nail;
            r.from_dir = dir_name(steps[it->second].rotation);
        }
        previous[s.spool_index] = i;
        out.push_back(r);
    }
    return out;
}

// "key=value" tokens of a line; a token without '=' is ignored.
std::map<std::string, std::string> key_values(const std::string &line) {
    std::map<std::string, std::string> out;
    std::istringstream words(line);
    std::string word;
    while (words >> word) {
        const size_t eq = word.find('=');
        if (eq != std::string::npos)
            out[word.substr(0, eq)] = word.substr(eq + 1);
    }
    return out;
}

std::string field(const std::map<std::string, std::string> &kv, const std::string &key) {
    const std::map<std::string, std::string>::const_iterator it = kv.find(key);
    REQUIRE(it != kv.end());
    return it->second;
}

Rec rec_from_kv(const std::map<std::string, std::string> &kv) {
    Rec r;
    r.step = number(field(kv, "step"));
    r.nail = number(field(kv, "nail"));
    r.label = field(kv, "label") == "-" ? std::string() : field(kv, "label");
    r.spool = number(field(kv, "spool"));
    r.dir = field(kv, "dir");
    r.type = field(kv, "type");
    r.level = number(field(kv, "level"));
    return r;
}

// Text list, G-code and structured SVG: every line holding a "step=" token is one record, in file order.
std::vector<Rec> records_in_lines(const std::string &text) {
    std::vector<Rec> out;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const std::map<std::string, std::string> kv = key_values(line);
        if (kv.count("step") != 0)
            out.push_back(rec_from_kv(kv));
    }
    return out;
}

std::vector<std::string> split_commas(const std::string &line) {
    std::vector<std::string> cells;
    size_t start = 0;
    for (;;) {
        const size_t comma = line.find(',', start);
        if (comma == std::string::npos) {
            cells.push_back(line.substr(start));
            break;
        }
        cells.push_back(line.substr(start, comma - start));
        start = comma + 1;
    }
    return cells;
}

// A CSV text: the header names give the columns, every other line is a row.
struct Table {
    std::map<std::string, size_t> column;
    std::vector<std::vector<std::string> > rows;
};

Table read_table(const std::string &text) {
    Table t;
    std::istringstream lines(text);
    std::string line;
    bool header = true;
    while (std::getline(lines, line)) {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (line.empty())
            continue;
        const std::vector<std::string> cells = split_commas(line);
        if (header) {
            for (size_t i = 0; i < cells.size(); ++i)
                t.column[cells[i]] = i;
            header = false;
        } else {
            REQUIRE(cells.size() == t.column.size());
            t.rows.push_back(cells);
        }
    }
    REQUIRE(!header);
    return t;
}

std::string cell(const Table &t, const std::vector<std::string> &row, const std::string &name) {
    const std::map<std::string, size_t>::const_iterator it = t.column.find(name);
    REQUIRE(it != t.column.end());
    return row[it->second];
}

std::vector<Rec> records_from_csv_list(const Table &t) {
    std::vector<Rec> out;
    for (size_t i = 0; i < t.rows.size(); ++i) {
        const std::vector<std::string> &row = t.rows[i];
        Rec r;
        r.step = number(cell(t, row, "step"));
        r.nail = number(cell(t, row, "nail"));
        r.label = cell(t, row, "label");
        r.spool = number(cell(t, row, "spool"));
        r.dir = cell(t, row, "dir");
        r.type = cell(t, row, "type");
        r.level = number(cell(t, row, "level"));
        out.push_back(r);
    }
    return out;
}

std::vector<Rec> records_from_machine_csv(const Table &t) {
    std::vector<Rec> out;
    for (size_t i = 0; i < t.rows.size(); ++i) {
        const std::vector<std::string> &row = t.rows[i];
        Rec r;
        r.step = number(cell(t, row, "step"));
        r.nail = number(cell(t, row, "to_nail"));
        r.label = cell(t, row, "label");
        r.spool = number(cell(t, row, "spool_id"));
        r.dir = cell(t, row, "to_side");
        r.type = cell(t, row, "type");
        r.level = number(cell(t, row, "level"));
        const std::string from = cell(t, row, "from_nail");
        r.has_from = !from.empty();
        if (r.has_from) {
            r.from_nail = number(from);
            r.from_dir = cell(t, row, "from_side");
        }
        out.push_back(r);
    }
    return out;
}

std::string member_string(const rapidjson::Value &v, const char *name) {
    REQUIRE(v.HasMember(name));
    if (v[name].IsNull())
        return std::string();
    REQUIRE(v[name].IsString());
    return v[name].GetString();
}

unsigned long member_uint(const rapidjson::Value &v, const char *name) {
    REQUIRE(v.HasMember(name));
    REQUIRE(v[name].IsUint64());
    return static_cast<unsigned long>(v[name].GetUint64());
}

std::vector<Rec> records_from_machine_json(const std::string &text) {
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE(!doc.HasParseError());
    REQUIRE(doc.IsArray());
    std::vector<Rec> out;
    for (rapidjson::SizeType i = 0; i < doc.Size(); ++i) {
        const rapidjson::Value &v = doc[i];
        REQUIRE(v.IsObject());
        Rec r;
        r.step = member_uint(v, "step");
        r.nail = member_uint(v, "to_nail");
        r.label = member_string(v, "label");
        r.spool = member_uint(v, "spool_id");
        r.dir = member_string(v, "to_side");
        r.type = member_string(v, "type");
        r.level = member_uint(v, "level");
        REQUIRE(v.HasMember("from_nail"));
        r.has_from = !v["from_nail"].IsNull();
        if (r.has_from) {
            r.from_nail = member_uint(v, "from_nail");
            r.from_dir = member_string(v, "from_side");
        }
        out.push_back(r);
    }
    return out;
}

// machine: the from fields are compared too (they are part of the machine formats).
bool same(const Rec &want, const Rec &got, bool machine) {
    if (want.step != got.step || want.nail != got.nail || want.label != got.label || want.spool != got.spool ||
        want.dir != got.dir || want.type != got.type || want.level != got.level)
        return false;
    if (!machine)
        return true;
    if (want.has_from != got.has_from)
        return false;
    return !want.has_from || (want.from_nail == got.from_nail && want.from_dir == got.from_dir);
}

std::string describe(const Rec &r) {
    std::ostringstream out;
    out << "step " << r.step << " nail " << r.nail << " label '" << r.label << "' spool " << r.spool << " dir "
        << r.dir << " type " << r.type << " level " << r.level;
    if (r.has_from)
        out << " from " << r.from_nail << " " << r.from_dir;
    else
        out << " from none";
    return out.str();
}

// Compares the read-back records with the stored sequence, one step after the other: the first difference stops
// the test and is printed with the expected and the read record.
void check_sequence(const std::vector<Rec> &want, const std::vector<Rec> &got, bool machine) {
    REQUIRE(want.size() == kSteps);
    REQUIRE(got.size() == want.size());
    for (size_t k = 0; k < want.size(); ++k) {
        INFO("expected " << describe(want[k]) << "\n     read " << describe(got[k]));
        REQUIRE(same(want[k], got[k], machine));
    }
}

struct CountingSink {
    uint64_t bytes;
    uint64_t calls;
    uint64_t newlines;
    size_t max_chunk;

    CountingSink() : bytes(0), calls(0), newlines(0), max_chunk(0) {}
};

int32_t count_sink(void *user, const uint8_t *data, size_t len) {
    CountingSink *s = static_cast<CountingSink *>(user);
    s->bytes += len;
    s->calls += 1;
    if (len > s->max_chunk)
        s->max_chunk = len;
    for (size_t i = 0; i < len; ++i) {
        if (data[i] == '\n')
            s->newlines += 1;
    }
    return 0;
}

// Writes `pdf` to a file, runs the PDF checker on it with the expectations `expect` (its options, without the file)
// and requires it to pass. The file is removed afterwards.
void check_pdf(const Bytes &pdf, const std::string &expect) {
    REQUIRE(!pdf.empty());
    const std::string path = "exports_pdf_" + std::to_string(fstest::process_id()) + ".pdf";
    REQUIRE(fstest::write_file(path, pdf));
    std::string cmd = std::string("\"") + EXPORTS_PYTHON + "\" \"" + EXPORTS_PDF_CHECK + "\" " + expect + " \"" +
                      path + "\"";
#ifdef _WIN32
    cmd = "\"" + cmd + "\""; // cmd.exe keeps the quotes of the program path
#endif
    INFO("pdf_check command: " << cmd);
    CHECK(std::system(cmd.c_str()) == 0);
    fstest::remove_file(path);
}

} // namespace

TEST_CASE("exports.text_list_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_instructions(project.get(), fx.result, kTextList, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_in_lines(as_text(out)), false);
}

TEST_CASE("exports.csv_list_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_instructions(project.get(), fx.result, kCsvList, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_from_csv_list(read_table(as_text(out))), false);
}

TEST_CASE("exports.gcode_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_machine(project.get(), fx.result, kGcode, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_in_lines(as_text(out)), false);
}

TEST_CASE("exports.svg_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_machine(project.get(), fx.result, kSvg, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_in_lines(as_text(out)), false);
}

TEST_CASE("exports.machine_json_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_machine(project.get(), fx.result, kJson, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_from_machine_json(as_text(out)), true);
}

TEST_CASE("exports.machine_csv_matches_sequence", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<Rec> want = expected_sequence(project.get(), fx, stored_steps(project.get(), fx.result));
    Bytes out;
    REQUIRE(loomora_export_machine(project.get(), fx.result, kMachineCsv, "{}", collect, &out, nullptr) == 0);
    check_sequence(want, records_from_machine_csv(read_table(as_text(out))), true);
}

TEST_CASE("exports.pdf_template_passes_pdf_check", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<loomora_nail> nails = stored_nails(project.get(), fx.layout);
    loomora_pdf_template_options options = loomora_pdf_template_options();
    options.width_mm = 402; // the 200 nails of the layout on a circle of 200 mm, with their 2 mm diameters
    options.height_mm = 402;
    options.scale_percent = 100;
    options.page = LOOMORA_PAGE_A4;
    options.overlap_mm = 5;
    Bytes pdf;
    REQUIRE(loomora_export_pdf_template(&options, &nails[0], nails.size(), collect, &pdf, nullptr) == 0);
    check_pdf(pdf, "--pages 4 --page-size A4 --overlap-mm 5 --min-marks-per-page 1");
}

// The nail template (spec 013) of a nailing area outline with 500 nails on a circle of 200 mm: half
// of them labelled, and the nailing area name on the sheets. The same PDF checker passes on its
// four sheets (402 mm outline, A4, 5 mm overlap).
TEST_CASE("exports.nail_template_passes_pdf_check", "[exports]") {
    std::vector<loomora_nail> nails(500);
    std::vector<std::string> text(500);
    std::vector<const char *> labels(500, nullptr);
    for (size_t i = 0; i < nails.size(); ++i) {
        const double angle = 6.283185307179586 * static_cast<double>(i) / 500.0;
        nails[i] = loomora_nail(); // zeroed first
        nails[i].id = static_cast<uint32_t>(i);
        nails[i].x = 200.0 * std::cos(angle);
        nails[i].y = 200.0 * std::sin(angle);
        nails[i].diameter = 2.0;
        if (i % 2 == 0) {
            text[i] = "Z" + std::to_string(i);
            labels[i] = text[i].c_str(); // text is not resized after this point, so the pointers stay valid
        }
    }
    loomora_nail_template_input input = loomora_nail_template_input(); // zeroed first
    input.nails = &nails[0];
    input.labels = &labels[0];
    input.nail_count = nails.size();
    input.shape_json = "{\"shape\":\"circle\",\"width_mm\":402,\"height_mm\":402}";
    input.nailing_area_name = "Nailing area A";
    loomora_pdf_template_options options = loomora_pdf_template_options(); // zeroed first
    options.width_mm = 402;
    options.height_mm = 402;
    options.scale_percent = 100;
    options.page = LOOMORA_PAGE_A4;
    options.overlap_mm = 5;
    Bytes pdf;
    REQUIRE(loomora_export_nail_template(&options, &input, collect, &pdf, nullptr) == 0);
    check_pdf(pdf, "--pages 4 --page-size A4 --overlap-mm 5 --min-marks-per-page 1");
}

// SC-003 (spec 013): the number printed for each nail of a stored layout is the label of that nail in the CSV list.
// The labels come from loomora_layout_nail_label and the sheets from loomora_export_nail_template. The Positioning
// template takes no labels, so it is not the source. The sheets are A4 with a 5 mm overlap and no margin: the
// tiles advance by 205 mm along x and by 292 mm along y, and the drawing is shifted by the 201 mm half of the frame.
TEST_CASE("exports.nail_template_numbers_match_csv_labels", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(kSteps, &fx));
    const std::vector<loomora_nail> nails = stored_nails(project.get(), fx.layout);
    std::vector<std::string> label_text(nails.size());
    std::vector<const char *> labels(nails.size(), nullptr);
    for (size_t i = 0; i < nails.size(); ++i) {
        label_text[i] = stored_label(project.get(), fx.layout, nails[i].id);
        if (!label_text[i].empty())
            labels[i] = label_text[i].c_str(); // label_text is not resized after this point, so the pointers stay valid
    }

    // The label column of the CSV list, by nail. A nail the result does not use has no row.
    Bytes csv;
    REQUIRE(loomora_export_instructions(project.get(), fx.result, kCsvList, "{}", collect, &csv, nullptr) == 0);
    const Table table = read_table(as_text(csv));
    std::map<unsigned long, std::string> csv_label;
    for (size_t i = 0; i < table.rows.size(); ++i)
        csv_label[number(cell(table, table.rows[i], "nail"))] = cell(table, table.rows[i], "label");

    loomora_pdf_template_options options = loomora_pdf_template_options(); // zeroed first
    options.width_mm = 402;
    options.height_mm = 402;
    options.scale_percent = 100;
    options.page = LOOMORA_PAGE_A4;
    options.overlap_mm = 5;
    loomora_nail_template_input input = loomora_nail_template_input(); // zeroed first
    input.nails = &nails[0];
    input.labels = &labels[0];
    input.nail_count = nails.size();
    Bytes pdf;
    REQUIRE(loomora_export_nail_template(&options, &input, collect, &pdf, nullptr) == 0);
    const std::vector<std::string> pages = nail_plan_read::sheets(as_text(pdf));
    REQUIRE(pages.size() == 4); // two columns, then two rows, in the order of the writer

    // The numbers of each sheet: the texts of 6 pt, in millimetres.
    const double mm_per_pt = 25.4 / 72.0;
    std::vector<std::vector<nail_plan_read::Text> > numbers(pages.size());
    for (size_t k = 0; k < pages.size(); ++k) {
        const std::vector<nail_plan_read::Text> texts = nail_plan_read::texts(nail_plan_read::operators(pages[k]));
        for (size_t t = 0; t < texts.size(); ++t)
            if (texts[t].size == 6.0)
                numbers[k].push_back(texts[t]);
    }

    size_t checked = 0;
    for (size_t i = 0; i < nails.size(); ++i) {
        const std::map<unsigned long, std::string>::const_iterator row = csv_label.find(nails[i].id);
        if (row == csv_label.end())
            continue;
        REQUIRE(row->second == label_text[i]); // the CSV label is the stored label (empty when there is none)
        const std::string want = label_text[i].empty() ? std::to_string(nails[i].id) : label_text[i];
        for (size_t k = 0; k < pages.size(); ++k) {
            // The centre of the nail on sheet k, in millimetres of the sheet. A nail within 0.5 mm of the window edge
            // is left out, as the sheet may clip it.
            const double column = static_cast<double>(k % 2);
            const double rows = static_cast<double>(k / 2);
            const double x = nails[i].x + 201.0 - column * 205.0;
            const double y = nails[i].y + 201.0 - rows * 292.0;
            if (x < 0.5 || x > 209.5 || y < 0.5 || y > 296.5)
                continue;
            ++checked;
            bool printed = false;
            for (size_t t = 0; t < numbers[k].size(); ++t) {
                const double text_x = numbers[k][t].x * mm_per_pt;
                const double text_y = numbers[k][t].y * mm_per_pt;
                // The number starts 0.5 mm right of the circle (radius 1 mm) and is centred on it vertically.
                if (std::fabs(text_x - (x + 1.5)) < 0.05 && std::fabs(text_y - y) < 1.5) {
                    REQUIRE(numbers[k][t].text == want);
                    printed = true;
                }
            }
            REQUIRE(printed);
        }
    }
    REQUIRE(checked > 0);
}

// The 5,000,000-step result goes to the sink in pieces: its output is never held in one buffer. The content of
// every format is checked on the small results above (the same writers); here the count of lines is checked.
TEST_CASE("exports.streams_5m_steps_in_bounded_chunks", "[exports]") {
    Fixture fx;
    Opened project(build_and_save(static_cast<uint32_t>(kBigSteps), &fx));
    REQUIRE(loomora_result_step_count(project.get(), fx.result) == static_cast<int64_t>(kBigSteps));
    CountingSink sink;
    REQUIRE(loomora_export_machine(project.get(), fx.result, kMachineCsv, "{}", count_sink, &sink, nullptr) == 0);
    CHECK(sink.newlines == kBigSteps + 1); // the header, then one line per step
    CHECK(sink.max_chunk <= kMaxChunk);
    CHECK(sink.calls > 1);
}

// An anchored result stores its nails: the machine JSON names those nails (none is a nail of a
// layout), and the instructions are produced from the result (spec 014, contracts/c-api.md section
// 5).
TEST_CASE("exports.anchored_result_uses_its_stored_nails", "[exports][result-nails]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Exports") == 0);
    REQUIRE(basic_project::add_spools(e, 3) == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
    REQUIRE(basic_project::add_frame_and_layout(e, &frame, &layout) == 0); // layout nails 0 to 199
    REQUIRE(basic_project::add_image(e, &image) == 0);
    const std::vector<std::uint32_t> spools = {1, 2, 3};
    REQUIRE(multi_project::add_anchored_result(e, "Anchored", frame, image, spools, 12, 500,
                                               &result) == 0);
    Bytes saved;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &saved,
                                       nullptr) == 0);
    loomora_editor_close(e);

    const Opened project(saved);
    const std::vector<loomora_step> steps = stored_steps(project.get(), result);
    REQUIRE(loomora_result_nail_count(project.get(), result) == 12);

    Bytes machine;
    REQUIRE(loomora_export_machine(project.get(), result, kJson, "{}", collect, &machine,
                                   nullptr) == 0);
    rapidjson::Document doc;
    doc.Parse(as_text(machine).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsArray());
    REQUIRE(doc.Size() == static_cast<rapidjson::SizeType>(steps.size()));
    for (rapidjson::SizeType k = 0; k < doc.Size(); ++k) {
        INFO("machine element " << k);
        CHECK(doc[k]["to_nail"].GetUint() == steps[k].nail);
        CHECK(steps[k].nail >= 500u);
        CHECK(steps[k].nail < 512u);
    }

    Bytes instructions;
    REQUIRE(loomora_export_instructions(project.get(), result, kTextList, "{}", collect,
                                        &instructions, nullptr) == 0);
    CHECK_FALSE(instructions.empty());
}
