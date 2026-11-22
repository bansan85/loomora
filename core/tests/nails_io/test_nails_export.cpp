// Export of a nail table (spec 004, FR-020, T070): every format is written through the C API
// (loomora_nails_export). CSV, TSV, JSON, SVG and DXF are read back through loomora_nails_import and
// must give the same nails (order, ids, labels, coordinates within 0.001 mm). G-code has no importer:
// its lines are parsed here, the id being the comment of each line.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "loomora.h"

namespace {

const double kTolerance = 0.001; // mm

loomora_nail make_nail(uint32_t id, double x, double y, double d, uint32_t kind) {
    loomora_nail n;
    std::memset(&n, 0, sizeof n);
    n.id = id;
    n.kind = kind;
    n.x = x;
    n.y = y;
    n.diameter = d;
    return n;
}

// The nails written, with their labels ("" for none).
struct Sent {
    std::vector<loomora_nail> nails;
    std::vector<std::string> labels;
};

void add(Sent &s, uint32_t id, double x, double y, double d, uint32_t kind, const std::string &label) {
    s.nails.push_back(make_nail(id, x, y, d, kind));
    s.labels.push_back(label);
}

// Labels that every format holds: no tab and no line break.
Sent portable_sample() {
    Sent s;
    add(s, 0, 100, 0, 2, 1, "East");
    add(s, 7, 0, 100.5, 3, 3, "Zo\xC3\xAB");
    add(s, 42, -100.5, 0, 2, 1, "");
    add(s, 4294967295u, 0.1, -0.0004, 2.5, 2, "  padded  ");
    add(s, 3, 1234.56789012, -1999.9999, 1, 1, "a,b");
    add(s, 5, -0.0, 1e-7, 2, 3, "say \"hi\"");
    add(s, 9, 123456.789, -2.5, 2, 1, "\xE6\x97\xA5\xE6\x9C\xAC");
    add(s, 100, 10, 20, 0.5, 1, "x<&>'y");
    return s;
}

// The portable nails and two labels with a line break and a tab (CSV, JSON and SVG hold them).
Sent multiline_sample() {
    Sent s = portable_sample();
    add(s, 101, 30, 40, 2, 1, "line1\nline2");
    add(s, 102, 50, 60, 2, 1, "tab\there");
    return s;
}

// The text written by loomora_nails_export, and its return code (negative on a refusal).
struct Written {
    int64_t rc;
    std::string text;
};

// Writes the nails: the length first (NULL buffer), then the text. Labels are NULL when there are none.
Written write_nails(int32_t format, const Sent &s, double feed_mm_min = 600.0) {
    std::vector<const char *> label_ptrs;
    for (size_t i = 0; i < s.labels.size(); ++i)
        label_ptrs.push_back(s.labels[i].c_str());
    const char *const *labels = label_ptrs.empty() ? nullptr : &label_ptrs[0];
    const loomora_nail *nails = s.nails.empty() ? nullptr : &s.nails[0];
    Written w;
    w.rc = loomora_nails_export(format, nails, labels, s.nails.size(), feed_mm_min, nullptr, 0);
    if (w.rc <= 0)
        return w;
    w.text.assign(static_cast<size_t>(w.rc), '\0');
    REQUIRE(loomora_nails_export(format, nails, labels, s.nails.size(), feed_mm_min,
                                 reinterpret_cast<uint8_t *>(&w.text[0]), w.text.size()) == w.rc);
    return w;
}

// The nails read back by loomora_nails_import (labels through loomora_nail_list_label).
struct Read {
    int32_t rc;
    bool list_null;
    std::vector<loomora_nail> nails;
    std::vector<std::string> labels;
};

Read import_text(int32_t format, const std::string &text) {
    Read r;
    loomora_nail_list *list = nullptr;
    loomora_report *report = nullptr;
    r.rc = loomora_nails_import(format, reinterpret_cast<const uint8_t *>(text.data()), text.size(), nullptr,
                                &list, &report);
    loomora_report_free(report);
    r.list_null = list == nullptr;
    if (list != nullptr) {
        const int64_t n = loomora_nail_list_count(list);
        REQUIRE(n >= 0);
        r.nails.resize(static_cast<size_t>(n));
        if (n > 0)
            REQUIRE(loomora_nail_list_read(list, 0, r.nails.size(), &r.nails[0]) == n);
        for (int64_t i = 0; i < n; ++i) {
            const int64_t need = loomora_nail_list_label(list, static_cast<uint64_t>(i), nullptr, 0);
            REQUIRE(need >= 0);
            std::string s(static_cast<size_t>(need), '\0');
            if (need > 0)
                REQUIRE(loomora_nail_list_label(list, static_cast<uint64_t>(i),
                                                reinterpret_cast<uint8_t *>(&s[0]), s.size()) == need);
            r.labels.push_back(s);
        }
        loomora_nail_list_free(list);
    }
    return r;
}

// The re-imported nails are the written ones: same order, ids, labels and coordinates.
void expect_same_nails(const Sent &sent, const Read &got) {
    REQUIRE(got.rc == 0);
    REQUIRE(!got.list_null);
    REQUIRE(got.nails.size() == sent.nails.size());
    for (size_t i = 0; i < sent.nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(got.nails[i].id == sent.nails[i].id);
        CHECK(got.labels[i] == sent.labels[i]);
        CHECK(std::fabs(got.nails[i].x - sent.nails[i].x) <= kTolerance);
        CHECK(std::fabs(got.nails[i].y - sent.nails[i].y) <= kTolerance);
    }
}

size_t count_of(const std::string &text, const std::string &what) {
    size_t n = 0;
    for (size_t p = text.find(what); p != std::string::npos; p = text.find(what, p + what.size()))
        ++n;
    return n;
}

std::vector<std::string> lines_of(const std::string &text) {
    std::vector<std::string> out;
    size_t b = 0;
    for (size_t p = text.find('\n'); p != std::string::npos; p = text.find('\n', b)) {
        out.push_back(text.substr(b, p - b));
        b = p + 1;
    }
    if (b < text.size())
        out.push_back(text.substr(b));
    return out;
}

bool starts_with(const std::string &text, const char *prefix) {
    return text.compare(0, std::strlen(prefix), prefix) == 0;
}

const int32_t kAllFormats[] = {LOOMORA_NAILS_EXPORT_CSV,  LOOMORA_NAILS_EXPORT_TSV, LOOMORA_NAILS_EXPORT_JSON,
                               LOOMORA_NAILS_EXPORT_SVG,  LOOMORA_NAILS_EXPORT_DXF, LOOMORA_NAILS_EXPORT_GCODE};

// The import format that reads back what an export format writes (G-code has none).
int32_t importer_of(int32_t export_format) {
    switch (export_format) {
    case LOOMORA_NAILS_EXPORT_CSV: return LOOMORA_NAILS_CSV;
    case LOOMORA_NAILS_EXPORT_TSV: return LOOMORA_NAILS_TSV;
    case LOOMORA_NAILS_EXPORT_JSON: return LOOMORA_NAILS_JSON;
    case LOOMORA_NAILS_EXPORT_SVG: return LOOMORA_NAILS_SVG;
    case LOOMORA_NAILS_EXPORT_DXF: return LOOMORA_NAILS_DXF;
    default: return 0;
    }
}

} // namespace

// ---- each format re-imports to the same nails ----------------------------------------------

TEST_CASE("nails_io.export_csv_round_trip", "[nails_io]") {
    const Sent sent = multiline_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_CSV, sent);
    REQUIRE(w.rc > 0);
    CHECK(starts_with(w.text, "id,label,x_mm,y_mm\r\n"));
    CHECK(count_of(w.text, "\r\n") == sent.nails.size() + 1); // the header and one row per nail
    // A label with a comma, a quote or a line break is quoted; the quote is doubled.
    CHECK(w.text.find("\"a,b\"") != std::string::npos);
    CHECK(w.text.find("\"say \"\"hi\"\"\"") != std::string::npos);
    CHECK(w.text.find("\"line1\nline2\"") != std::string::npos);
    expect_same_nails(sent, import_text(LOOMORA_NAILS_CSV, w.text));
}

TEST_CASE("nails_io.export_tsv_round_trip", "[nails_io]") {
    const Sent sent = portable_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_TSV, sent);
    REQUIRE(w.rc > 0);
    CHECK(starts_with(w.text, "id\tlabel\tx_mm\ty_mm\r\n"));
    CHECK(count_of(w.text, "\t") == 3 * (sent.nails.size() + 1)); // three tabs per line
    expect_same_nails(sent, import_text(LOOMORA_NAILS_TSV, w.text));
}

TEST_CASE("nails_io.export_json_round_trip", "[nails_io]") {
    const Sent sent = multiline_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_JSON, sent);
    REQUIRE(w.rc > 0);
    CHECK(starts_with(w.text, "["));
    CHECK(w.text.find("\"label\": \"line1\\nline2\"") != std::string::npos);
    CHECK(w.text.find("\"label\": \"tab\\there\"") != std::string::npos);
    CHECK(w.text.find("\"label\": \"say \\\"hi\\\"\"") != std::string::npos);
    expect_same_nails(sent, import_text(LOOMORA_NAILS_JSON, w.text));
}

TEST_CASE("nails_io.export_svg_round_trip", "[nails_io]") {
    const Sent sent = multiline_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_SVG, sent);
    REQUIRE(w.rc > 0);
    CHECK(w.text.find("<circle id=\"nail-4294967295\" ") != std::string::npos);
    CHECK(w.text.find("data-label=\"line1&#10;line2\"") != std::string::npos);
    CHECK(w.text.find("data-label=\"x&lt;&amp;&gt;&apos;y\"") != std::string::npos);
    CHECK(w.text.find("data-kind=\"exclusion_boundary\"") != std::string::npos);
    const Read got = import_text(LOOMORA_NAILS_SVG, w.text);
    expect_same_nails(sent, got);
    // SVG is the format that keeps the diameter and the kind.
    REQUIRE(got.nails.size() == sent.nails.size());
    for (size_t i = 0; i < sent.nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(std::fabs(got.nails[i].diameter - sent.nails[i].diameter) <= kTolerance);
        CHECK(got.nails[i].kind == sent.nails[i].kind);
    }
}

TEST_CASE("nails_io.export_dxf_round_trip", "[nails_io]") {
    const Sent sent = portable_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_DXF, sent);
    REQUIRE(w.rc > 0);
    CHECK(w.text.find("$INSUNITS") != std::string::npos);
    CHECK(count_of(w.text, "\r\nPOINT\r\n") == sent.nails.size());
    CHECK(count_of(w.text, "\r\nNAILS\r\n") == sent.nails.size()); // one POINT per nail on layer NAILS
    const Read got = import_text(LOOMORA_NAILS_DXF, w.text);
    expect_same_nails(sent, got);
    // The layer NAILS is not a kind name: the import reads every nail as a boundary (kind 1, documented).
    for (size_t i = 0; i < got.nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(got.nails[i].kind == 1u);
    }
}

TEST_CASE("nails_io.export_gcode_feed_rate", "[nails_io]") {
    const Sent sent = portable_sample();
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_GCODE, sent, 1200.5);
    REQUIRE(w.rc > 0);
    // One line per nail, each a G1 move at the caller's feed (millimetres per minute); the id is the comment.
    CHECK(count_of(w.text, "\n") == sent.nails.size());
    CHECK(w.text.compare(w.text.size() - 1, 1, "\n") == 0);
    const std::vector<std::string> lines = lines_of(w.text);
    REQUIRE(lines.size() == sent.nails.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        INFO("line " << i << ": " << lines[i]);
        std::istringstream in(lines[i]);
        std::string g, xs, ys, feed, semi, word, id, extra;
        in >> g >> xs >> ys >> feed >> semi >> word >> id;
        CHECK(g == "G1");
        REQUIRE(xs.size() > 1);
        REQUIRE(ys.size() > 1);
        CHECK(xs[0] == 'X');
        CHECK(ys[0] == 'Y');
        CHECK(feed == "F1200.500");
        CHECK(semi == ";");
        CHECK(word == "nail");
        std::ostringstream want_id;
        want_id << sent.nails[i].id;
        CHECK(id == want_id.str());
        CHECK(!(in >> extra)); // nothing else on the line
        CHECK(std::fabs(std::strtod(xs.c_str() + 1, nullptr) - sent.nails[i].x) <= kTolerance);
        CHECK(std::fabs(std::strtod(ys.c_str() + 1, nullptr) - sent.nails[i].y) <= kTolerance);
    }
    // Deterministic: the same nails and feed give the same text.
    CHECK(write_nails(LOOMORA_NAILS_EXPORT_GCODE, sent, 1200.5).text == w.text);
}

// ---- numbers and labels ----------------------------------------------------------------------

TEST_CASE("nails_io.export_numbers_read_back_exactly", "[nails_io]") {
    // The shortest text that reads back as the same double: CSV and JSON give the value back bit for bit.
    const double values[] = {0.1, 1e-7, 123456.789, 0.30000000000000004, -2.5e-3, 1.0 / 3.0, 1999.9999999999998};
    Sent sent;
    for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i)
        add(sent, static_cast<uint32_t>(i), values[i], -values[i], 2, 1, "");
    const int32_t exact_formats[] = {LOOMORA_NAILS_EXPORT_CSV, LOOMORA_NAILS_EXPORT_JSON};
    for (size_t f = 0; f < sizeof exact_formats / sizeof exact_formats[0]; ++f) {
        INFO("format " << exact_formats[f]);
        const Written w = write_nails(exact_formats[f], sent);
        REQUIRE(w.rc > 0);
        const Read got = import_text(importer_of(exact_formats[f]), w.text);
        REQUIRE(got.rc == 0);
        REQUIRE(got.nails.size() == sent.nails.size());
        for (size_t i = 0; i < sent.nails.size(); ++i) {
            CHECK(got.nails[i].x == sent.nails[i].x);
            CHECK(got.nails[i].y == sent.nails[i].y);
        }
    }
}

TEST_CASE("nails_io.export_refuses_labels_a_format_cannot_hold", "[nails_io]") {
    struct Case {
        int32_t format;
        const char *label;
        bool accepted;
    };
    const Case cases[] = {
        {LOOMORA_NAILS_EXPORT_TSV, "tab\there", false},
        {LOOMORA_NAILS_EXPORT_TSV, "line\nbreak", false},
        {LOOMORA_NAILS_EXPORT_TSV, "carriage\rreturn", false},
        {LOOMORA_NAILS_EXPORT_DXF, "line\nbreak", false},
        {LOOMORA_NAILS_EXPORT_DXF, "carriage\rreturn", false},
        {LOOMORA_NAILS_EXPORT_DXF, "tab\there", true},
        {LOOMORA_NAILS_EXPORT_SVG, "bell\x07", false}, // a control character is not XML
        {LOOMORA_NAILS_EXPORT_SVG, "tab\there", true},
        {LOOMORA_NAILS_EXPORT_CSV, "bell\x07", true},
        {LOOMORA_NAILS_EXPORT_JSON, "bell\x07", true},
    };
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; ++c) {
        INFO("format " << cases[c].format << " label " << c);
        Sent s;
        add(s, 1, 1, 1, 2, 1, cases[c].label);
        const Written w = write_nails(cases[c].format, s);
        if (cases[c].accepted) {
            REQUIRE(w.rc > 0);
            expect_same_nails(s, import_text(importer_of(cases[c].format), w.text));
        } else {
            CHECK(w.rc == LOOMORA_ERR_INVALID_ITEM);
        }
    }
    // Every format: a label of more than 64 bytes or text that is not UTF-8 is refused; 64 bytes is the limit.
    for (size_t f = 0; f < sizeof kAllFormats / sizeof kAllFormats[0]; ++f) {
        INFO("format " << kAllFormats[f]);
        Sent longest, too_long, not_utf8;
        add(longest, 1, 1, 1, 2, 1, std::string(64, 'a'));
        add(too_long, 1, 1, 1, 2, 1, std::string(65, 'a'));
        add(not_utf8, 1, 1, 1, 2, 1, "\xC3");
        CHECK(write_nails(kAllFormats[f], longest).rc > 0);
        CHECK(write_nails(kAllFormats[f], too_long).rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(write_nails(kAllFormats[f], not_utf8).rc == LOOMORA_ERR_INVALID_ITEM);
    }
}

// ---- G-code feed and argument checks ----------------------------------------------------------

TEST_CASE("nails_io.export_gcode_refuses_a_bad_feed_rate", "[nails_io]") {
    const Sent sent = portable_sample();
    const double bad[] = {0.0, -1.0, 0.0005, std::numeric_limits<double>::quiet_NaN(),
                          std::numeric_limits<double>::infinity()};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("feed " << bad[i]);
        CHECK(write_nails(LOOMORA_NAILS_EXPORT_GCODE, sent, bad[i]).rc == LOOMORA_ERR_INVALID_ITEM);
    }
    CHECK(write_nails(LOOMORA_NAILS_EXPORT_GCODE, sent, 0.001).rc > 0);
    // The feed is ignored by the other formats, even 0.
    CHECK(write_nails(LOOMORA_NAILS_EXPORT_CSV, sent, 0.0).rc > 0);
}

TEST_CASE("nails_io.export_argument_and_nail_checks", "[nails_io]") {
    const Sent sent = portable_sample();
    const loomora_nail *nails = &sent.nails[0];
    const size_t n = sent.nails.size();

    CHECK(loomora_nails_export(0, nails, nullptr, n, 600.0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nails_export(7, nails, nullptr, n, 600.0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nails_export(-1, nails, nullptr, n, 600.0, nullptr, 0) == LOOMORA_ERR_INVALID);
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nullptr, nullptr, 1, 600.0, nullptr, 0) ==
          LOOMORA_ERR_INVALID);
    // An empty table is refused, as an empty file is.
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, 0, 600.0, nullptr, 0) ==
          LOOMORA_ERR_INVALID_ITEM);

    // The rules of loomora_nails_validate, one nail at a time.
    struct Bad {
        const char *what;
        double x, y, d;
        uint32_t kind;
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const Bad bad[] = {
        {"x not finite", nan, 0, 2, 1}, {"y infinite", 0, inf, 2, 1}, {"diameter 0", 0, 0, 0, 1},
        {"diameter negative", 0, 0, -1, 1}, {"kind 0", 0, 0, 2, 0}, {"kind 4", 0, 0, 2, 4},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO(bad[i].what);
        Sent s;
        add(s, 1, bad[i].x, bad[i].y, bad[i].d, bad[i].kind, "");
        CHECK(write_nails(LOOMORA_NAILS_EXPORT_CSV, s).rc == LOOMORA_ERR_INVALID_ITEM);
    }
    Sent duplicate;
    add(duplicate, 5, 0, 0, 2, 1, "");
    add(duplicate, 5, 1, 1, 2, 1, "");
    CHECK(write_nails(LOOMORA_NAILS_EXPORT_CSV, duplicate).rc == LOOMORA_ERR_INVALID_ITEM);

    // Labels: NULL, or a NULL entry, is no label.
    const char *two[2] = {"A", nullptr};
    const loomora_nail pair[2] = {make_nail(1, 1, 2, 2, 1), make_nail(2, 3, 4, 2, 1)};
    const int64_t need = loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, pair, two, 2, 600.0, nullptr, 0);
    REQUIRE(need > 0);
    std::string text(static_cast<size_t>(need), '\0');
    REQUIRE(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, pair, two, 2, 600.0, reinterpret_cast<uint8_t *>(&text[0]),
                                 text.size()) == need);
    const Read got = import_text(LOOMORA_NAILS_CSV, text);
    REQUIRE(got.nails.size() == 2);
    CHECK(got.labels[0] == "A");
    CHECK(got.labels[1] == "");
}

TEST_CASE("nails_io.export_length_convention", "[nails_io]") {
    const Sent sent = portable_sample();
    const loomora_nail *nails = &sent.nails[0];
    const size_t n = sent.nails.size();
    const int64_t need = loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, n, 600.0, nullptr, 0);
    REQUIRE(need > 0);
    const size_t len = static_cast<size_t>(need);

    // A buffer one byte short: the length comes back and nothing is written.
    std::vector<uint8_t> short_buf(len - 1, 0x5A);
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, n, 600.0, short_buf.data(),
                               short_buf.size()) == need);
    CHECK(std::count(short_buf.begin(), short_buf.end(), static_cast<uint8_t>(0x5A)) ==
          static_cast<std::ptrdiff_t>(len - 1));

    // A NULL buffer measures the text, and is refused when the text fits.
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, n, 600.0, nullptr, 1) == need);
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, n, 600.0, nullptr, len) ==
          LOOMORA_ERR_INVALID);

    // A buffer of exactly the length is filled; no NUL is written after the text.
    std::vector<uint8_t> exact(len + 1, 0x5A);
    CHECK(loomora_nails_export(LOOMORA_NAILS_EXPORT_CSV, nails, nullptr, n, 600.0, exact.data(), len) == need);
    CHECK(exact[len] == 0x5A);
    CHECK(exact[0] == 'i');
}

// ---- scale ---------------------------------------------------------------------------------------

TEST_CASE("nails_io.export_large_list_100000_csv", "[nails_io]") {
    Sent sent;
    sent.nails.reserve(100000);
    sent.labels.reserve(100000);
    for (uint32_t i = 0; i < 100000; ++i)
        add(sent, i, i * 0.5, -static_cast<double>(i) * 0.25, 2, 1, "");
    const Written w = write_nails(LOOMORA_NAILS_EXPORT_CSV, sent);
    REQUIRE(w.rc > 0);
    const Read got = import_text(LOOMORA_NAILS_CSV, w.text);
    REQUIRE(got.rc == 0);
    REQUIRE(got.nails.size() == sent.nails.size());
    size_t bad = 0;
    for (size_t i = 0; i < sent.nails.size(); ++i)
        if (got.nails[i].id != sent.nails[i].id || got.nails[i].x != sent.nails[i].x ||
            got.nails[i].y != sent.nails[i].y)
            ++bad;
    CHECK(bad == 0);
}
