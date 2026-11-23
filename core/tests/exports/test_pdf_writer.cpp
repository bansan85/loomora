// The PDF template writer (spec 004, T073, research D8) through the C API: the structure of the document
// (header, end of file, the cross-reference offsets and the stream lengths), the determinism of the bytes,
// the page count of the tiling, the cancel by the sink and by the progress callback, and the refusals.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "loomora.h"

namespace {

struct Collected {
    std::string bytes;
    uint64_t sink_calls;
    bool refuse_sink; // the sink returns 1 from its second call on
    std::vector<uint64_t> progress_done;
    uint64_t progress_total;
    bool refuse_progress; // the progress callback returns 1 after its first page
    Collected() : sink_calls(0), refuse_sink(false), progress_total(0), refuse_progress(false) {}
};

int32_t collect_sink(void *user, const uint8_t *data, size_t len) {
    Collected *c = static_cast<Collected *>(user);
    if (c->refuse_sink && c->sink_calls >= 1)
        return 1;
    ++c->sink_calls;
    c->bytes.append(reinterpret_cast<const char *>(data), len);
    return 0;
}

int32_t collect_progress(void *user, uint64_t done, uint64_t total) {
    Collected *c = static_cast<Collected *>(user);
    // No REQUIRE here: a Catch2 exception would cross the C API and come back as an internal error.
    c->progress_done.push_back(done);
    c->progress_total = total;
    return c->refuse_progress && done >= 1 ? 1 : 0;
}

loomora_pdf_template_options options(double width, double height, double scale, int32_t page, double overlap) {
    loomora_pdf_template_options o = loomora_pdf_template_options(); // zeroed: margin_mm 0
    o.width_mm = width;
    o.height_mm = height;
    o.scale_percent = scale;
    o.page = page;
    o.overlap_mm = overlap;
    return o;
}

loomora_nail nail_at(double x, double y, double diameter) {
    loomora_nail n;
    std::memset(&n, 0, sizeof n);
    n.x = x;
    n.y = y;
    n.diameter = diameter;
    return n;
}

// A small grid of nails inside a 300 x 200 mm frame, for the structure checks.
std::vector<loomora_nail> grid_nails() {
    std::vector<loomora_nail> nails;
    for (int i = -4; i <= 4; ++i)
        for (int j = -2; j <= 2; ++j)
            nails.push_back(nail_at(i * 30.0, j * 40.0, 2.0));
    return nails;
}

// Runs the export and returns its result code; the bytes are in `out`.
int32_t run(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails, Collected &out) {
    const loomora_nail *first = nails.empty() ? nullptr : nails.data();
    return loomora_export_pdf_template(&opt, first, nails.size(), collect_sink, &out, nullptr);
}

std::string render(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails) {
    Collected out;
    REQUIRE(run(opt, nails, out) == 0);
    return out.bytes;
}

size_t count_of(const std::string &text, const std::string &needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size()))
        ++n;
    return n;
}

const loomora_pdf_template_options kA4 = options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0);

} // namespace

TEST_CASE("exports.pdf_header_and_end_of_file", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    REQUIRE(pdf.compare(0, 9, "%PDF-1.4\n") == 0);
    REQUIRE(pdf.size() >= 6);
    REQUIRE(pdf.compare(pdf.size() - 6, 6, "%%EOF\n") == 0);
}

TEST_CASE("exports.pdf_xref_offsets_point_at_objects", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    const size_t start = pdf.rfind("startxref\n");
    REQUIRE(start != std::string::npos);
    const size_t xref_at = static_cast<size_t>(std::strtoull(pdf.c_str() + start + 10, nullptr, 10));
    REQUIRE(pdf.compare(xref_at, 7, "xref\n0 ") == 0);
    const size_t count_at = xref_at + 7;
    const size_t objects = static_cast<size_t>(std::strtoull(pdf.c_str() + count_at, nullptr, 10));
    REQUIRE(objects >= 4);
    // Entry 0 is the free head; entries 1 to objects - 1 are 20 bytes each: ten digits of offset, then
    // " 00000 n \n". Each offset must point at "<number> 0 obj".
    size_t at = pdf.find('\n', count_at) + 1;
    REQUIRE(pdf.compare(at, 20, "0000000000 65535 f \n") == 0);
    at += 20;
    for (size_t n = 1; n < objects; ++n, at += 20) {
        const std::string entry = pdf.substr(at, 20);
        REQUIRE(entry.substr(10) == " 00000 n \n");
        const size_t offset = static_cast<size_t>(std::strtoull(entry.c_str(), nullptr, 10));
        const std::string header = std::to_string(n) + " 0 obj\n";
        REQUIRE(pdf.compare(offset, header.size(), header) == 0);
    }
    REQUIRE(pdf.compare(at, 8, "trailer\n") == 0);
    const std::string size_entry = "/Size " + std::to_string(objects) + " /Root 1 0 R";
    REQUIRE(pdf.find(size_entry, at) != std::string::npos);
}

TEST_CASE("exports.pdf_stream_lengths_match_their_data", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    size_t at = 0;
    size_t streams = 0;
    while ((at = pdf.find("/Length ", at)) != std::string::npos) {
        const size_t length = static_cast<size_t>(std::strtoull(pdf.c_str() + at + 8, nullptr, 10));
        const size_t data = pdf.find("stream\n", at) + 7;
        REQUIRE(pdf.compare(data + length, 10, "\nendstream") == 0);
        at = data + length;
        ++streams;
    }
    REQUIRE(streams == 2); // one content stream per page
    REQUIRE(count_of(pdf, "/Filter /FlateDecode") == 2);
}

TEST_CASE("exports.pdf_identical_bytes_on_two_runs", "[exports]") {
    std::vector<loomora_nail> nails;
    for (int i = 0; i < 2000; ++i)
        nails.push_back(nail_at(-500.0 + (i * 37) % 1000, -250.0 + (i * 53) % 500, 1.0 + (i % 7) * 0.5));
    const loomora_pdf_template_options big = options(1000.0, 500.0, 75.0, LOOMORA_PAGE_A3, 12.5);
    const std::string first = render(big, nails);
    const std::string second = render(big, nails);
    REQUIRE(first.size() > 1000);
    REQUIRE(first == second);
    REQUIRE(render(kA4, grid_nails()) == render(kA4, grid_nails()));
}

TEST_CASE("exports.pdf_page_count_300x200_a4_overlap_10", "[exports]") {
    // A4 is 210 x 297 mm; the window of a tile is the whole page (no glue margin). The frame at 100 % is
    // 300 x 200 mm. Along x the frame does not fit one window (300 > 210), the step between two tiles is
    // 210 - 10 = 200 mm, so the columns are ceil((300 - 10) / 200) = ceil(1.45) = 2: the second tile starts
    // at 200 mm and ends at 410 mm. Along y, 200 <= 297: one row. Two pages in all.
    const std::string pdf = render(kA4, grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 2);
    REQUIRE(count_of(pdf, "/Type /Pages /") == 1);
    REQUIRE(pdf.find("/Count 2 >>") != std::string::npos);
    // 595.276 x 841.89 points: 210 x 297 mm at 72 / 25.4 points per millimetre.
    REQUIRE(pdf.find("/MediaBox [0 0 595.276 841.89]") != std::string::npos);
}

TEST_CASE("exports.pdf_page_count_1000x200_a3_overlap_10", "[exports]") {
    // A3 is 297 x 420 mm; the window is the whole page, 297 x 420 mm. Step 297 - 10 = 287 mm. Columns:
    // ceil((1000 - 10) / 287) = ceil(3.45) = 4 (three tiles end at 574 + 297 = 871 mm, short of 1000 mm).
    // Rows: 200 <= 420, one. Four pages.
    const std::string pdf = render(options(1000.0, 200.0, 100.0, LOOMORA_PAGE_A3, 10.0), grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 4);
    REQUIRE(pdf.find("/MediaBox [0 0 841.89 1190.551]") != std::string::npos);
}

TEST_CASE("exports.pdf_progress_reports_each_page", "[exports]") {
    Collected out;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &out, collect_progress) == 0);
    REQUIRE(out.progress_done == std::vector<uint64_t>{1, 2});
    REQUIRE(out.progress_total == 2);
}

TEST_CASE("exports.pdf_cancel_by_sink_and_by_progress", "[exports]") {
    Collected sink_refused;
    sink_refused.refuse_sink = true;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &sink_refused, nullptr) ==
            LOOMORA_ERR_CANCELLED);

    Collected progress_refused;
    progress_refused.refuse_progress = true;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &progress_refused, collect_progress) ==
            LOOMORA_ERR_CANCELLED);
    REQUIRE(progress_refused.progress_done == std::vector<uint64_t>{1});
}

TEST_CASE("exports.pdf_refuses_bad_arguments", "[exports]") {
    Collected out;
    const std::vector<loomora_nail> none;
    REQUIRE(loomora_export_pdf_template(nullptr, nullptr, 0, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, nullptr, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 3, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);

    REQUIRE(run(options(300.0, 200.0, 0.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 1001.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 100.0, 3, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(0.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(std::numeric_limits<double>::infinity(), 200.0, 100.0, LOOMORA_PAGE_A4, 10.0), none, out) ==
            LOOMORA_ERR_INVALID);
    // The overlap must stay below the width of the page (210 mm on A4).
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 210.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, -1.0), none, out) == LOOMORA_ERR_INVALID);
    // A drawing far too large for the page count limit.
    REQUIRE(run(options(1.0e6, 1.0e6, 1000.0, LOOMORA_PAGE_A4, 0.0), none, out) == LOOMORA_ERR_INVALID);

    const std::vector<loomora_nail> bad = {nail_at(0.0, 0.0, 2.0), nail_at(std::nan(""), 0.0, 2.0)};
    REQUIRE(run(kA4, bad, out) == LOOMORA_ERR_INVALID_ITEM);
    const std::vector<loomora_nail> negative = {nail_at(0.0, 0.0, -2.0)};
    REQUIRE(run(kA4, negative, out) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(out.bytes.empty());
}
