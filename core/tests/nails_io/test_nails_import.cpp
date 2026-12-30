// Import of a nail table (spec 004, FR-020, T050): CSV, TSV, JSON, SVG and DXF read from a caller
// buffer through the C API (loomora_nails_import, loomora_nail_list_*, loomora_nails_validate).
// Every error carries its line number and an import that has one returns no nail at all.
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "loomora.h"

#ifndef NAILS_IO_FIXTURES_DIR
#error "NAILS_IO_FIXTURES_DIR must name core/tests/nails_io/fixtures (core/tests/CMakeLists.txt)"
#endif

namespace {

struct Issue {
    int32_t severity;
    std::string code;
    std::string message;
    uint32_t line; // item_id
};

std::string text_of(const loomora_report *r, size_t index, int32_t field) {
    const int64_t need = loomora_report_text(r, index, field, nullptr, 0);
    REQUIRE(need >= 0);
    std::string s(static_cast<size_t>(need), '\0');
    if (need > 0) {
        REQUIRE(loomora_report_text(r, index, field, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == need);
    }
    return s;
}

std::vector<Issue> issues_of(const loomora_report *r) {
    std::vector<Issue> out;
    if (r == nullptr)
        return out;
    const int64_t n = loomora_report_count(r);
    for (int64_t i = 0; i < n; ++i) {
        Issue is;
        is.severity = 0;
        int32_t kind = -1;
        is.line = 0;
        REQUIRE(loomora_report_issue(r, static_cast<size_t>(i), &is.severity, &kind, &is.line) == 0);
        is.code = text_of(r, static_cast<size_t>(i), 1);
        is.message = text_of(r, static_cast<size_t>(i), 3);
        out.push_back(is);
    }
    return out;
}

struct Imported {
    int32_t rc;
    bool list_null;
    bool report_given;
    std::vector<Issue> issues;
    std::vector<loomora_nail> nails;
    std::vector<std::string> labels;

    std::vector<Issue> errors() const {
        std::vector<Issue> e;
        for (size_t i = 0; i < issues.size(); ++i)
            if (issues[i].severity == 2)
                e.push_back(issues[i]);
        return e;
    }
};

Imported import_bytes(int32_t format, const std::string &data, const char *frame = nullptr) {
    Imported r;
    loomora_nail_list *list = nullptr;
    loomora_report *report = nullptr;
    r.rc = loomora_nails_import(format, reinterpret_cast<const uint8_t *>(data.data()), data.size(), frame,
                                &list, &report);
    r.list_null = list == nullptr;
    r.report_given = report != nullptr;
    r.issues = issues_of(report);
    loomora_report_free(report);
    if (list != nullptr) {
        const int64_t n = loomora_nail_list_count(list);
        REQUIRE(n >= 0);
        r.nails.resize(static_cast<size_t>(n));
        if (n > 0) {
            REQUIRE(loomora_nail_list_read(list, 0, r.nails.size(), &r.nails[0]) == n);
        }
        for (int64_t i = 0; i < n; ++i) {
            const int64_t need = loomora_nail_list_label(list, static_cast<uint64_t>(i), nullptr, 0);
            REQUIRE(need >= 0);
            std::string s(static_cast<size_t>(need), '\0');
            if (need > 0) {
                REQUIRE(loomora_nail_list_label(list, static_cast<uint64_t>(i),
                                                reinterpret_cast<uint8_t *>(&s[0]), s.size()) == need);
            }
            r.labels.push_back(s);
        }
        loomora_nail_list_free(list);
    }
    return r;
}

std::string fixture(const char *name) {
    const std::string path = std::string(NAILS_IO_FIXTURES_DIR) + "/" + name;
    std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
    REQUIRE(in.good());
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// A 300 x 200 mm rectangle frame centered on the origin.
const char *const kFrame =
    "{\"id\":1,\"name\":\"R\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":300,\"height_mm\":200},"
    "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"polyline\":"
    "[[-150,-100],[150,-100],[150,100],[-150,100]]},\"exclusions\":[],\"surface\":\"plane\"}";

// The four nails of the valid.* fixtures.
void expect_reference(const Imported &r) {
    REQUIRE(r.rc == 0);
    REQUIRE(!r.list_null);
    REQUIRE(r.report_given);
    CHECK(r.issues.empty());
    REQUIRE(r.nails.size() == 4);
    const uint32_t ids[4] = {0, 1, 2, 3};
    const double xs[4] = {100, 0, -100.5, 0};
    const double ys[4] = {0, 100, 0, -100};
    const double ds[4] = {2, 3, 2, 2.5};
    const uint32_t kinds[4] = {1, 3, 1, 2};
    const char *labels[4] = {"East", "Zo\xC3\xAB", "\xE6\x97\xA5\xE6\x9C\xAC", ""};
    for (size_t i = 0; i < 4; ++i) {
        INFO("nail " << i);
        CHECK(r.nails[i].id == ids[i]);
        CHECK(r.nails[i].x == xs[i]);
        CHECK(r.nails[i].y == ys[i]);
        CHECK(r.nails[i].diameter == ds[i]);
        CHECK(r.nails[i].kind == kinds[i]);
        CHECK((r.nails[i].flags & 1u) == 0u);
        CHECK(((r.nails[i].flags & 2u) != 0u) == (labels[i][0] != '\0'));
        CHECK(r.labels[i] == labels[i]);
    }
}

// The refusal expected from a file with exactly one error: no nail, the code, the line.
void expect_one_error(const Imported &r, const char *code, uint32_t line) {
    INFO("expected " << code << " at line " << line);
    CHECK(r.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(r.list_null);
    REQUIRE(r.report_given);
    const std::vector<Issue> e = r.errors();
    REQUIRE(e.size() == 1);
    CHECK(e[0].code == code);
    CHECK(e[0].line == line);
    std::ostringstream prefix;
    prefix << "line " << line << ": ";
    CHECK(e[0].message.compare(0, prefix.str().size(), prefix.str()) == 0);
    CHECK(r.nails.empty());
}

// A DXF file: the ENTITIES section around `entities` (4 lines before the first entity).
std::string dxf(const std::string &entities, const std::string &header = std::string()) {
    return header + "0\nSECTION\n2\nENTITIES\n" + entities + "0\nENDSEC\n0\nEOF\n";
}

std::string dxf_point(const std::string &x, const std::string &y, const std::string &extra = std::string()) {
    return "0\nPOINT\n10\n" + x + "\n20\n" + y + "\n" + extra;
}

} // namespace

// ---- valid files ---------------------------------------------------------------------------

TEST_CASE("nails_io.valid_csv", "[nails_io]") {
    expect_reference(import_bytes(LOOMORA_NAILS_CSV, fixture("valid.csv"), kFrame));
}

TEST_CASE("nails_io.valid_tsv", "[nails_io]") {
    expect_reference(import_bytes(LOOMORA_NAILS_TSV, fixture("valid.tsv"), kFrame));
}

TEST_CASE("nails_io.valid_json", "[nails_io]") {
    expect_reference(import_bytes(LOOMORA_NAILS_JSON, fixture("valid.json"), kFrame));
}

TEST_CASE("nails_io.valid_json_nails_object", "[nails_io]") {
    // The nails.json shape: an object with a "nails" array; other members are ignored.
    const std::string json = "{\"version\":1,\"meta\":{\"a\":[1,2,{\"b\":null}]},\"nails\":" + fixture("valid.json") +
                             ",\"tail\":[true]}";
    expect_reference(import_bytes(LOOMORA_NAILS_JSON, json, kFrame));
}

TEST_CASE("nails_io.valid_svg", "[nails_io]") {
    expect_reference(import_bytes(LOOMORA_NAILS_SVG, fixture("valid.svg"), kFrame));
}

TEST_CASE("nails_io.valid_dxf", "[nails_io]") {
    expect_reference(import_bytes(LOOMORA_NAILS_DXF, fixture("valid.dxf"), kFrame));
}

TEST_CASE("nails_io.no_frame_means_no_frame_check", "[nails_io]") {
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, "x,y\n1e6,-1e6\n");
    REQUIRE(r.rc == 0);
    REQUIRE(r.nails.size() == 1);
    CHECK(r.nails[0].id == 0u); // no id column: 0, 1, 2 in file order
    CHECK(r.nails[0].diameter == 2.0);
    CHECK(r.nails[0].kind == 1u);
}

TEST_CASE("nails_io.csv_syntax_details", "[nails_io]") {
    // BOM, CRLF, blank lines, upper-case and aliased header names, quoted fields with a comma, a
    // doubled quote and an embedded line break, an unknown column, a trailing blank line.
    const std::string csv =
        "\xEF\xBB\xBF" "Id;ignored,LABEL,X_MM,y_mm,Diameter_MM\r\n"  // wrong first column: "id;ignored"
        "\r\n";
    // "id;ignored" is not "id": the ids are then numbered 0, 1, 2 and the column is ignored.
    const std::string csv2 = csv + "x,\"a,b\",1,2,3\r\n"
                                   "y,\"say \"\"hi\"\"\",4,5,6\r\n"
                                   "z,\"two\nlines\",7,8,9\r\n"
                                   "\r\n"
                                   "w,plain,10,11,12\r\n";
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, csv2);
    REQUIRE(r.rc == 0);
    REQUIRE(r.nails.size() == 4);
    CHECK(r.labels[0] == "a,b");
    CHECK(r.labels[1] == "say \"hi\"");
    CHECK(r.labels[2] == "two\nlines");
    CHECK(r.labels[3] == "plain");
    CHECK(r.nails[0].x == 1);
    CHECK(r.nails[3].y == 11);
    CHECK(r.nails[3].diameter == 12);
    CHECK(r.nails[3].id == 3u);

    // Line numbers count the physical lines, including the one inside a quoted field.
    const std::string bad = "x,label,y\n1,\"two\nlines\",2\n3,ok,abc\n";
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, bad), "nails.number", 4);
}

// ---- errors, one kind at a time, with the line number ---------------------------------------

TEST_CASE("nails_io.error_missing_column", "[nails_io]") {
    // The header has no y column.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, fixture("missing_column.csv")), "nails.column", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "id\tx\n0\t1\n"), "nails.column", 1);
    // A row with too few fields, then one with too many.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,1,2\n1,3\n"), "nails.column", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "id\tx\ty\n0\t1\t2\n1\t3\t4\t5\n"), "nails.column", 3);
    // An empty required cell.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,1,2\n1,,4\n"), "nails.column", 3);
    // JSON: an object without y, on its own line.
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"id\":0,\"x\":1,\"y\":2},\n{\"id\":1,\"x\":3}\n]"),
                     "nails.column", 3);
    // SVG: a circle without cy.
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1\" cy=\"2\"/>\n<circle cx=\"3\"/>\n</svg>"),
                     "nails.column", 3);
    // DXF: a POINT without group 20; the line is that of its group code 0 (the 5th line).
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf("0\nPOINT\n10\n1\n")), "nails.column", 5);
}

TEST_CASE("nails_io.error_not_a_number", "[nails_io]") {
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, fixture("not_a_number.csv")), "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n1,2\n1.2.3,4\n"), "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n1,2\n1,0x10\n"), "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n1,2\n1,1,5\n"), "nails.column", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n1.5,1,2\n"), "nails.number", 2); // id not an integer
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n-1,1,2\n"), "nails.number", 2);   // id negative
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "x\ty\n1\t2\n3\t4 5\n"), "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":\"abc\",\"y\":3}\n]"),
                     "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":true,\"y\":3}\n]"),
                     "nails.number", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[{\"id\":1.5,\"x\":1,\"y\":2}]"), "nails.number", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1\" cy=\"two\"/>\n</svg>"), "nails.number", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf(dxf_point("1", "abc"))), "nails.number", 10);
}

TEST_CASE("nails_io.error_not_finite", "[nails_io]") {
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,1,2\n1,nan,3\n"), "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,1,2\n1,3,-Infinity\n"), "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,1,2\n1,1e999,3\n"), "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "x\ty\n1\tinf\n"), "nails.not_finite", 2);
    {
        // The reference file of the task: two bad cells on two lines are two errors.
        const Imported r = import_bytes(LOOMORA_NAILS_CSV, fixture("non_finite.csv"));
        CHECK(r.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(r.list_null);
        const std::vector<Issue> e = r.errors();
        REQUIRE(e.size() == 2);
        CHECK(e[0].code == "nails.not_finite");
        CHECK(e[0].line == 3u);
        CHECK(e[1].code == "nails.not_finite");
        CHECK(e[1].line == 4u);
    }
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":NaN,\"y\":3}\n]"),
                     "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":1e999,\"y\":3}\n]"),
                     "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n\n<circle cx=\"inf\" cy=\"2\"/>\n</svg>"),
                     "nails.not_finite", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf(dxf_point("1", "NaN"))), "nails.not_finite", 10);
}

TEST_CASE("nails_io.error_duplicate_id", "[nails_io]") {
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, fixture("duplicate_id.csv")), "nails.duplicate_id", 4);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "id\tx\ty\n7\t1\t2\n8\t3\t4\n7\t5\t6\n"), "nails.duplicate_id", 4);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"id\":4,\"x\":1,\"y\":2},\n{\"id\":4,\"x\":3,\"y\":4}\n]"),
                     "nails.duplicate_id", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG,
                                  "<svg>\n<circle id=\"nail-3\" cx=\"1\" cy=\"2\"/>\n<circle id=\"nail-3\" cx=\"3\" cy=\"4\"/>\n</svg>"),
                     "nails.duplicate_id", 3);
    const std::string ids = "1001\nLOOMORA\n1071\n9\n";
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf(dxf_point("1", "2", ids) + dxf_point("3", "4", ids))),
                     "nails.duplicate_id", 15);
    // The message names the first line.
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, fixture("duplicate_id.csv"));
    REQUIRE(r.errors().size() == 1);
    CHECK(r.errors()[0].message.find('2') != std::string::npos);
}

TEST_CASE("nails_io.error_outside_the_frame", "[nails_io]") {
    // 150 mm half width, 100 mm half height: (150.5, 0) and (0, -100.5) are outside, the edge is inside.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n0,150,100\n1,-150,-100\n2,150.5,0\n", kFrame),
                     "nails.outside_frame", 4);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "id\tx\ty\n0\t0\t-100.5\n", kFrame), "nails.outside_frame", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":999,\"y\":0}\n]", kFrame),
                     "nails.outside_frame", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1\" cy=\"2\"/>\n<circle cx=\"0\" cy=\"200\"/>\n</svg>",
                                  kFrame),
                     "nails.outside_frame", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf(dxf_point("500", "0")), kFrame), "nails.outside_frame", 5);
    // Without an outline polyline the width and height rectangle is used.
    const char *dims = "{\"dimensions\":{\"width_mm\":20,\"height_mm\":10}}";
    CHECK(import_bytes(LOOMORA_NAILS_CSV, "x,y\n10,5\n-10,-5\n", dims).rc == 0);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n10,5.1\n", dims), "nails.outside_frame", 2);
    // A non-convex outline: an L shape; the notch is outside.
    const char *ell = "{\"outline\":{\"type\":\"polygon\",\"polyline\":[[0,0],[20,0],[20,10],[10,10],[10,20],[0,20]]}}";
    CHECK(import_bytes(LOOMORA_NAILS_CSV, "x,y\n5,15\n15,5\n10,10\n", ell).rc == 0);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n5,15\n15,15\n", ell), "nails.outside_frame", 3);
}

TEST_CASE("nails_io.error_units_and_values", "[nails_io]") {
    // SVG: mm and unitless are fine, other units are refused.
    const Imported ok = import_bytes(LOOMORA_NAILS_SVG, "<svg><circle cx=\"1.5mm\" cy=\" 2 \" r=\"0.5\"/></svg>");
    REQUIRE(ok.rc == 0);
    CHECK(ok.nails[0].x == 1.5);
    CHECK(ok.nails[0].y == 2);
    CHECK(ok.nails[0].diameter == 1.0);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1px\" cy=\"2\"/>\n</svg>"), "nails.unit", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<g transform=\"scale(2)\">\n<circle cx=\"1\" cy=\"2\"/></g>\n</svg>"),
                     "nails.svg_transform", 2);
    // DXF: inches are refused.
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf(dxf_point("1", "2"), "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n1\n0\nENDSEC\n")),
                     "nails.unit", 8);
    // Diameter and kind.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y,diameter\n1,2,0\n"), "nails.value", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y,diameter\n1,2,-1\n"), "nails.value", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y,kind\n1,2,round\n"), "nails.value", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[{\"x\":1,\"y\":2,\"kind\":\"round\"}]"), "nails.value", 1);
    const Imported k = import_bytes(LOOMORA_NAILS_CSV, "x,y,kind,diameter\n1,2,INTERIOR,\n3,4,,1.25\n");
    REQUIRE(k.rc == 0);
    CHECK(k.nails[0].kind == 3u);
    CHECK(k.nails[0].diameter == 2.0);
    CHECK(k.nails[1].kind == 1u);
    CHECK(k.nails[1].diameter == 1.25);
}

TEST_CASE("nails_io.error_syntax", "[nails_io]") {
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n{\"x\":1,\"y\":2},\n{\"x\":1,\"y\":}\n]"), "nails.syntax", 3);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[{\"x\":1,\"y\":2}"), "nails.syntax", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "\n\n42"), "nails.syntax", 3); // neither an array nor an object
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[\n1\n]"), "nails.syntax", 2); // an element that is not an object
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n1,\"2\n"), "nails.syntax", 2); // unterminated quote
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y\n\"1\"x,2\n"), "nails.syntax", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1\" cy=\"2\n</svg>"), "nails.syntax", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<!-- never closed\n"), "nails.syntax", 2);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, "0\nSECTION\n2\nENTITIES\nabc\nPOINT\n"), "nails.syntax", 5);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, "0\nSECTION\n2\nENTITIES\n0\n"), "nails.syntax", 5); // code without value
}

TEST_CASE("nails_io.all_or_nothing", "[nails_io]") {
    // Three good rows around three bad ones: no nail, three errors in file order, nothing else.
    const std::string csv =
        "id,x,y\n"
        "0,1,2\n"
        "1,abc,2\n"  // line 3
        "2,5,6\n"
        "3,7,\n"     // line 5
        "0,9,9\n"    // line 6: duplicate id
        "4,1,1\n";
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, csv);
    CHECK(r.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(r.list_null);
    CHECK(r.nails.empty());
    REQUIRE(r.issues.size() == 3);
    CHECK(r.issues[0].line == 3u);
    CHECK(r.issues[0].code == "nails.number");
    CHECK(r.issues[1].line == 5u);
    CHECK(r.issues[1].code == "nails.column");
    CHECK(r.issues[2].line == 6u);
    CHECK(r.issues[2].code == "nails.duplicate_id");
    for (size_t i = 0; i < r.issues.size(); ++i)
        CHECK(r.issues[i].severity == 2);
}

TEST_CASE("nails_io.too_many_errors_stops_the_import", "[nails_io]") {
    std::string csv = "x,y\n";
    for (int i = 0; i < 250; ++i)
        csv += "abc,1\n";
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, csv);
    CHECK(r.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(r.list_null);
    REQUIRE(r.issues.size() == 101);
    CHECK(r.issues[0].line == 2u);
    CHECK(r.issues[99].line == 101u);
    CHECK(r.issues[100].code == "nails.too_many_errors");
}

TEST_CASE("nails_io.empty_files", "[nails_io]") {
    for (int format = LOOMORA_NAILS_CSV; format <= LOOMORA_NAILS_DXF; ++format) {
        INFO("format " << format);
        expect_one_error(import_bytes(format, ""), "nails.empty", 1);
        expect_one_error(import_bytes(format, " \r\n\n\t \n"), "nails.empty", 1);
        expect_one_error(import_bytes(format, "\xEF\xBB\xBF"), "nails.empty", 1);
    }
    // A table with a header and no row, an empty JSON array, an SVG without circle, a DXF without entity.
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "id,x,y\n"), "nails.empty", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_TSV, "id\tx\ty\n\n\n"), "nails.empty", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "[]"), "nails.empty", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_JSON, "{\"nails\":[]}"), "nails.empty", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg><rect width=\"1\" height=\"1\"/></svg>"), "nails.empty", 1);
    expect_one_error(import_bytes(LOOMORA_NAILS_DXF, dxf("0\nLINE\n10\n0\n20\n0\n11\n1\n21\n1\n")), "nails.empty", 1);
    // A NULL buffer of length 0 is an empty file too.
    loomora_nail_list *list = nullptr;
    loomora_report *report = nullptr;
    CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, nullptr, 0, nullptr, &list, &report) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(list == nullptr);
    CHECK(loomora_report_error_count(report) == 1);
    loomora_report_free(report);
}

// ---- non-ASCII labels, byte for byte --------------------------------------------------------

namespace {

const char *const kLabels[] = {
    "caf\xC3\xA9",                                // precomposed
    "e\xCC\x81",                                  // e + combining acute
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E",       // CJK
    "\xF0\x9F\x98\x80 \xF0\x9F\xA7\xB5",          // emoji outside the BMP
    "  padded  ",                                 // leading and trailing spaces
    "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", // Cyrillic
};
const size_t kLabelCount = sizeof(kLabels) / sizeof(kLabels[0]);

void expect_labels(const Imported &r) {
    REQUIRE(r.rc == 0);
    REQUIRE(r.nails.size() == kLabelCount);
    for (size_t i = 0; i < kLabelCount; ++i) {
        INFO("label " << i);
        CHECK(r.labels[i] == kLabels[i]);
        CHECK(r.nails[i].id == i + 10);
    }
}

} // namespace

TEST_CASE("nails_io.non_ascii_labels_kept_byte_for_byte", "[nails_io]") {
    std::string csv = "id,x,y,label\n", tsv = "label\tid\tx\ty\n", json = "[\n", svg = "<svg>\n", body;
    for (size_t i = 0; i < kLabelCount; ++i) {
        const std::string id = std::to_string(10 + i);
        const std::string l = kLabels[i];
        csv += id + "," + std::to_string(i) + ",0,\"" + l + "\"\n";
        tsv += l + "\t" + id + "\t" + std::to_string(i) + "\t0\n";
        json += std::string(i ? ",\n" : "") + "{\"id\":" + id + ",\"x\":" + std::to_string(i) + ",\"y\":0,\"label\":\"" + l + "\"}";
        svg += "<circle id=\"nail-" + id + "\" cx=\"" + std::to_string(i) + "\" cy=\"0\" data-label=\"" + l + "\"/>\n";
        body += dxf_point(std::to_string(i), "0", "1001\nLOOMORA\n1071\n" + id + "\n1000\n" + l + "\n");
    }
    json += "\n]";
    svg += "</svg>";
    expect_labels(import_bytes(LOOMORA_NAILS_CSV, csv));
    expect_labels(import_bytes(LOOMORA_NAILS_TSV, tsv));
    expect_labels(import_bytes(LOOMORA_NAILS_JSON, json));
    expect_labels(import_bytes(LOOMORA_NAILS_SVG, svg));
    expect_labels(import_bytes(LOOMORA_NAILS_DXF, dxf(body)));
}

TEST_CASE("nails_io.escapes_in_json_and_svg_labels", "[nails_io]") {
    const Imported j = import_bytes(LOOMORA_NAILS_JSON,
                                    "[{\"x\":1,\"y\":2,\"label\":\"\\u00e9\\ud83d\\ude00\\n\\\"q\\\"\\\\\"}]");
    REQUIRE(j.rc == 0);
    CHECK(j.labels[0] == "\xC3\xA9\xF0\x9F\x98\x80\n\"q\"\\");
    const Imported s = import_bytes(LOOMORA_NAILS_SVG,
                                    "<svg><circle cx=\"1\" cy=\"2\" data-label='a &amp; b &lt;&#233;&#x1F600;&quot;'/></svg>");
    REQUIRE(s.rc == 0);
    CHECK(s.labels[0] == "a & b <\xC3\xA9\xF0\x9F\x98\x80\"");
    expect_one_error(import_bytes(LOOMORA_NAILS_SVG, "<svg>\n<circle cx=\"1\" cy=\"2\" data-label=\"&bogus;\"/></svg>"),
                     "nails.syntax", 2);
}

TEST_CASE("nails_io.label_length_and_encoding_limits", "[nails_io]") {
    const std::string a64(64, 'a'), a65(65, 'a');
    std::string two64;
    for (int i = 0; i < 32; ++i)
        two64 += "\xC3\xA9"; // 64 bytes, 32 characters
    const Imported ok = import_bytes(LOOMORA_NAILS_CSV, "x,y,label\n1,2," + a64 + "\n3,4," + two64 + "\n");
    REQUIRE(ok.rc == 0);
    CHECK(ok.labels[0] == a64);
    CHECK(ok.labels[1] == two64);
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, "x,y,label\n1,2,ok\n3,4," + a65 + "\n"), "nails.value", 3);
    // Not UTF-8: a lone continuation byte, an overlong form, a surrogate, a truncated sequence.
    const char *bad[] = {"\x80", "\xC0\xAF", "\xED\xA0\x80", "ab\xE6\x97"};
    for (size_t i = 0; i < 4; ++i) {
        INFO("bad label " << i);
        expect_one_error(import_bytes(LOOMORA_NAILS_CSV, std::string("x,y,label\n1,2,") + bad[i] + "\n"), "nails.encoding", 2);
        expect_one_error(import_bytes(LOOMORA_NAILS_TSV, std::string("x\ty\tlabel\n1\t2\t") + bad[i] + "\n"), "nails.encoding", 2);
    }
    const Imported j = import_bytes(LOOMORA_NAILS_JSON, std::string("[{\"x\":1,\"y\":2,\"label\":\"\xC3\x28\"}]"));
    CHECK(j.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(j.errors().size() == 1);
    CHECK(j.errors()[0].code == "nails.encoding");
}

// ---- large file -----------------------------------------------------------------------------

TEST_CASE("nails_io.large_csv_100000_rows", "[nails_io]") {
    const size_t n = 100000;
    std::string csv = "id,label,x,y,diameter,kind\n";
    csv.reserve(n * 28);
    char row[96];
    for (size_t i = 0; i < n; ++i) {
        const int x = static_cast<int>(i % 300) - 150;
        const int y = static_cast<int>((i / 300) % 201) - 100;
        std::snprintf(row, sizeof row, "%u,n\xC3\xA9%u,%d,%d,2,boundary\n", static_cast<unsigned>(i),
                      static_cast<unsigned>(i), x, y);
        csv += row;
    }
    const Imported r = import_bytes(LOOMORA_NAILS_CSV, csv, kFrame);
    REQUIRE(r.rc == 0);
    REQUIRE(r.nails.size() == n);
    CHECK(r.nails[0].id == 0u);
    CHECK(r.nails[0].x == -150);
    CHECK(r.nails[0].y == -100);
    CHECK(r.nails[12345].id == 12345u);
    CHECK(r.nails[12345].x == static_cast<double>(12345 % 300 - 150));
    CHECK(r.nails[n - 1].id == n - 1);
    CHECK(r.labels[n - 1] == "n\xC3\xA9" "99999");
    // The same table with one bad cell at the end: refused, with its line.
    csv += "100000,x,abc,0,2,boundary\n";
    expect_one_error(import_bytes(LOOMORA_NAILS_CSV, csv, kFrame), "nails.number", static_cast<uint32_t>(n + 2));
}

TEST_CASE("nails_io.large_json_100000_nails", "[nails_io]") {
    const size_t n = 100000;
    std::string json = "{\"nails\":[\n";
    char row[96];
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(row, sizeof row, "%s{\"id\":%u,\"x\":%d,\"y\":%d,\"diameter\":2}", i ? ",\n" : "",
                      static_cast<unsigned>(i), static_cast<int>(i % 300) - 150,
                      static_cast<int>((i / 300) % 201) - 100);
        json += row;
    }
    json += "\n]}";
    const Imported r = import_bytes(LOOMORA_NAILS_JSON, json, kFrame);
    REQUIRE(r.rc == 0);
    REQUIRE(r.nails.size() == n);
    CHECK(r.nails[n - 1].id == n - 1);
}

// ---- argument checks and the list API -------------------------------------------------------

TEST_CASE("nails_io.import_argument_checks", "[nails_io]") {
    const uint8_t one[] = {'x'};
    loomora_nail_list *list = reinterpret_cast<loomora_nail_list *>(1);
    loomora_report *report = reinterpret_cast<loomora_report *>(1);
    CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, one, 1, nullptr, nullptr, &report) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nails_import(0, one, 1, nullptr, &list, &report) == LOOMORA_ERR_INVALID);
    CHECK(list == nullptr);
    CHECK(report == nullptr);
    list = reinterpret_cast<loomora_nail_list *>(1);
    CHECK(loomora_nails_import(LOOMORA_NAILS_DXF + 1, one, 1, nullptr, &list, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(list == nullptr);
    CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, nullptr, 1, nullptr, &list, nullptr) == LOOMORA_ERR_INVALID);
    // A frame_json that is not a frame.
    const char *bad_frames[] = {"not json", "[]", "42", "{\"outline\":{\"polyline\":[[0,0],[1,1]]}}",
                                "{\"outline\":{\"polyline\":[[0,0],[1,1],[\"a\",2]]}}",
                                "{\"dimensions\":{\"width_mm\":-1,\"height_mm\":2}}"};
    for (size_t i = 0; i < 6; ++i) {
        INFO("frame " << bad_frames[i]);
        list = reinterpret_cast<loomora_nail_list *>(1);
        report = nullptr;
        CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, reinterpret_cast<const uint8_t *>("x,y\n1,2\n"), 8,
                                   bad_frames[i], &list, &report) == LOOMORA_ERR_INVALID);
        CHECK(list == nullptr);
        loomora_report_free(report);
    }
    // An empty frame_json text means no frame, like NULL.
    CHECK(import_bytes(LOOMORA_NAILS_CSV, "x,y\n1e5,2\n", "").rc == 0);
    // A report is optional.
    list = nullptr;
    CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, reinterpret_cast<const uint8_t *>("x,y\n1,2\n"), 8, nullptr,
                               &list, nullptr) == 0);
    CHECK(loomora_nail_list_count(list) == 1);
    loomora_nail_list_free(list);
    CHECK(loomora_nails_import(LOOMORA_NAILS_CSV, reinterpret_cast<const uint8_t *>("x,y\nq,2\n"), 8, nullptr,
                               &list, nullptr) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(list == nullptr);
}

TEST_CASE("nails_io.list_api", "[nails_io]") {
    const std::string csv = fixture("valid.csv");
    loomora_nail_list *list = nullptr;
    REQUIRE(loomora_nails_import(LOOMORA_NAILS_CSV, reinterpret_cast<const uint8_t *>(csv.data()), csv.size(),
                                 nullptr, &list, nullptr) == 0);
    REQUIRE(loomora_nail_list_count(list) == 4);
    loomora_nail out[4];
    std::memset(out, 0, sizeof out);
    CHECK(loomora_nail_list_read(list, 1, 2, out) == 2);
    CHECK(out[0].id == 1u);
    CHECK(out[1].id == 2u);
    CHECK(loomora_nail_list_read(list, 3, 4, out) == 1); // fewer at the end
    CHECK(out[0].id == 3u);
    CHECK(loomora_nail_list_read(list, 4, 4, out) == 0);
    CHECK(loomora_nail_list_read(list, 99, 4, out) == 0);
    CHECK(loomora_nail_list_read(list, 0, 0, nullptr) == 0);
    CHECK(loomora_nail_list_read(list, 0, 1, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nail_list_read(nullptr, 0, 1, out) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nail_list_count(nullptr) == LOOMORA_ERR_INVALID);
    // Labels: needed length, capacity too small writes nothing, no label is 0, out of range is an error.
    uint8_t buf[16];
    std::memset(buf, 0xAA, sizeof buf);
    CHECK(loomora_nail_list_label(list, 1, nullptr, 0) == 4); // "Zoë" is 4 bytes
    CHECK(loomora_nail_list_label(list, 1, buf, 3) == 4);
    CHECK(buf[0] == 0xAA);
    CHECK(loomora_nail_list_label(list, 1, buf, 4) == 4);
    CHECK(std::memcmp(buf, "Zo\xC3\xAB", 4) == 0);
    CHECK(buf[4] == 0xAA); // no NUL written
    CHECK(loomora_nail_list_label(list, 3, buf, sizeof buf) == 0);
    CHECK(loomora_nail_list_label(list, 4, buf, sizeof buf) == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_nail_list_label(nullptr, 0, buf, sizeof buf) == LOOMORA_ERR_INVALID);
    loomora_nail_list_free(list);
    loomora_nail_list_free(nullptr);
}

// ---- loomora_nails_validate -----------------------------------------------------------------

namespace {

loomora_nail make_nail(uint32_t id, double x, double y, double d = 2.0, uint32_t kind = 1) {
    loomora_nail n;
    std::memset(&n, 0, sizeof n);
    n.id = id;
    n.kind = kind;
    n.x = x;
    n.y = y;
    n.diameter = d;
    return n;
}

struct Validated {
    int32_t rc;
    std::vector<Issue> issues;
};

Validated validate(const std::vector<loomora_nail> &nails, const char *frame, double min_distance) {
    Validated v;
    loomora_report *report = nullptr;
    v.rc = loomora_nails_validate(nails.empty() ? nullptr : &nails[0], nails.size(), frame, min_distance, &report);
    v.issues = issues_of(report);
    loomora_report_free(report);
    return v;
}

} // namespace

TEST_CASE("nails_io.validate_ok_and_each_error", "[nails_io]") {
    std::vector<loomora_nail> nails;
    nails.push_back(make_nail(1, 0, 0));
    nails.push_back(make_nail(2, 10, 10));
    Validated v = validate(nails, kFrame, 5);
    CHECK(v.rc == 0);
    CHECK(v.issues.empty());

    nails.push_back(make_nail(3, 200, 0)); // outside
    v = validate(nails, kFrame, 0);
    CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.issues.size() == 1);
    CHECK(v.issues[0].code == "nails.outside_frame");
    CHECK(v.issues[0].line == 3u); // the identifier of the nail
    CHECK(v.issues[0].severity == 2);
    CHECK(validate(nails, nullptr, 0).rc == 0); // no frame, no check

    nails.clear();
    nails.push_back(make_nail(5, 0, 0));
    nails.push_back(make_nail(5, 1, 1));
    v = validate(nails, nullptr, 0);
    CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.issues.size() == 1);
    CHECK(v.issues[0].code == "nails.duplicate_id");
    CHECK(v.issues[0].line == 5u);

    nails.clear();
    nails.push_back(make_nail(1, std::numeric_limits<double>::quiet_NaN(), 0));
    nails.push_back(make_nail(2, 1, std::numeric_limits<double>::infinity()));
    nails.push_back(make_nail(3, 1, 1, std::numeric_limits<double>::quiet_NaN()));
    nails.push_back(make_nail(4, 1, 2, 0));
    nails.push_back(make_nail(5, 1, 3, 2, 4));
    nails.push_back(make_nail(6, 1, 4, 2, 0));
    v = validate(nails, kFrame, 0);
    CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.issues.size() == 6);
    CHECK(v.issues[0].code == "nails.not_finite");
    CHECK(v.issues[1].code == "nails.not_finite");
    CHECK(v.issues[2].code == "nails.not_finite");
    CHECK(v.issues[3].code == "nails.value");
    CHECK(v.issues[4].code == "nails.value");
    CHECK(v.issues[5].code == "nails.value");
}

TEST_CASE("nails_io.validate_min_distance_is_a_warning", "[nails_io]") {
    std::vector<loomora_nail> nails;
    nails.push_back(make_nail(1, 0, 0));
    nails.push_back(make_nail(2, 3, 4));   // 5 mm from nail 1
    nails.push_back(make_nail(3, 3.5, 4)); // 0.5 mm from nail 2
    Validated v = validate(nails, nullptr, 1);
    CHECK(v.rc == 0);
    REQUIRE(v.issues.size() == 1);
    CHECK(v.issues[0].severity == 1);
    CHECK(v.issues[0].code == "nails.min_distance");
    v = validate(nails, nullptr, 5.5);
    CHECK(v.rc == 0);
    CHECK(v.issues.size() == 3);
    v = validate(nails, nullptr, 0);
    CHECK(v.issues.empty());
    // Errors come before warnings and the warnings do not make the result an error.
    nails.push_back(make_nail(3, 50, 50)); // duplicate id 3
    v = validate(nails, nullptr, 1);
    CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.issues.size() >= 2);
    CHECK(v.issues[0].severity == 2);
    CHECK(v.issues.back().severity == 1);
}

TEST_CASE("nails_io.validate_large_list_and_issue_cap", "[nails_io]") {
    std::vector<loomora_nail> nails;
    const uint32_t side = 316;
    for (uint32_t i = 0; i < side * side; ++i)
        nails.push_back(make_nail(i, static_cast<double>(i % side) - 150.0, static_cast<double>(i / side) - 150.0));
    Validated v = validate(nails, nullptr, 0.9); // grid spacing is 1 mm
    CHECK(v.rc == 0);
    CHECK(v.issues.empty());
    v = validate(nails, nullptr, 1.1);
    CHECK(v.rc == 0);
    CHECK(v.issues.size() == 101); // 100 pairs listed, then one line for the rest
    CHECK(v.issues.back().code == "nails.min_distance");
    // Everything on one point: still bounded.
    nails.clear();
    for (uint32_t i = 0; i < 5000; ++i)
        nails.push_back(make_nail(i, 1, 1));
    v = validate(nails, nullptr, 1);
    CHECK(v.issues.size() == 101);
}

TEST_CASE("nails_io.validate_argument_checks", "[nails_io]") {
    loomora_report *report = reinterpret_cast<loomora_report *>(1);
    CHECK(loomora_nails_validate(nullptr, 1, nullptr, 0, &report) == LOOMORA_ERR_INVALID);
    CHECK(report == nullptr);
    CHECK(loomora_nails_validate(nullptr, 0, nullptr, 0, &report) == 0);
    CHECK(loomora_report_count(report) == 0);
    loomora_report_free(report);
    const loomora_nail one = make_nail(1, 0, 0);
    CHECK(loomora_nails_validate(&one, 1, "not json", 0, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nails_validate(&one, 1, nullptr, 0, nullptr) == 0);
}

// ---- loomora_nails_check_limits -------------------------------------------------------------

TEST_CASE("nails_io.check_limits: the nailing area and the maximum", "[nails_io]") {
    const char *const nailing_area = "{\"shape\":\"rectangle\",\"width_mm\":100,\"height_mm\":100}";
    std::vector<loomora_nail> nails;
    nails.push_back(make_nail(1, 0, 0));
    nails.push_back(make_nail(2, 49.999, -49.999));
    nails.push_back(make_nail(3, 50.005, 0)); // within 0.01 mm of the outline

    loomora_report *report = nullptr;
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), nailing_area, 3, &report) == 0);
    CHECK(issues_of(report).empty());
    loomora_report_free(report);

    // No nailing area and no maximum: nothing to check.
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), nullptr, 0, nullptr) == 0);
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), "", 0, nullptr) == 0);

    // A nail outside the nailing area, with its id.
    nails.push_back(make_nail(4, 60, 0));
    report = nullptr;
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), nailing_area, 0, &report) ==
          LOOMORA_ERR_INVALID_ITEM);
    std::vector<Issue> issues = issues_of(report);
    loomora_report_free(report);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].code == "nails.outside_nailing_area");
    CHECK(issues[0].line == 4);

    // More nails than allowed: one error, whatever the nailing area.
    nails.pop_back();
    report = nullptr;
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), nullptr, 2, &report) == LOOMORA_ERR_INVALID_ITEM);
    issues = issues_of(report);
    loomora_report_free(report);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].code == "nails.too_many");

    // A nailing area that is not a shape is refused with its field.
    report = nullptr;
    CHECK(loomora_nails_check_limits(&nails[0], nails.size(), "{\"shape\":\"circle\"}", 0, &report) ==
          LOOMORA_ERR_INVALID_ITEM);
    issues = issues_of(report);
    loomora_report_free(report);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].message.compare(0, 9, "width_mm:") == 0);

    CHECK(loomora_nails_check_limits(nullptr, 1, nailing_area, 0, nullptr) == LOOMORA_ERR_INVALID);
}
