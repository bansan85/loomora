// The export functions of the C API (loomora_export.h): the PDF template, the manual instructions and the
// machine files. No exception crosses the boundary.
#include "../include/loomora.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <rapidjson/document.h>

#include "c_api_project_reader_handle.hpp"
#include "exports/instructions.hpp"
#include "exports/machine.hpp"
#include "exports/pdf_template.hpp"
#include "format/model/common.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"
#include "nails_io/nails_io.hpp"
#include "shape/shape.hpp"

namespace {

using loomora::exports::ByteSink;
using loomora::exports::TemplateNail;
using loomora::exports::TemplateNailingArea;
using loomora::exports::TemplateOptions;
using loomora::exports::TemplateProgress;

// Hands the bytes of the document to the caller's sink; a non-zero return stops the write.
class CallbackSink : public ByteSink {
  public:
    CallbackSink(loomora_sink_fn fn, void *user) : fn_(fn), user_(user) {}

    bool write(const char *data, std::size_t len) override {
        return fn_(user_, reinterpret_cast<const uint8_t *>(data), len) == 0;
    }

  private:
    loomora_sink_fn fn_;
    void *user_;
};

// The decimal text of an unsigned number.
std::string decimal_text(uint64_t value) {
    std::string text;
    loomora::exports::append_integer(text, value);
    return text;
}

// The text of a label entry: UTF-8 of at most 64 bytes. The scan stops after the limit, so a longer entry is not
// read to its end.
std::string label_text(const char *label, uint32_t nail_id) {
    const std::size_t limit = loomora::format::model::kMaxLabelBytes;
    const void *end = std::memchr(label, '\0', limit + 1);
    if (end == nullptr)
        throw loomora::format::FormatError(LOOMORA_ERR_INVALID_ITEM, "the label of nail " + decimal_text(nail_id) +
                                                                         " is longer than " + decimal_text(limit) +
                                                                         " bytes");
    const std::size_t len = static_cast<std::size_t>(static_cast<const char *>(end) - label);
    if (!loomora::nails_io::valid_utf8(label, label + len))
        throw loomora::format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                           "the label of nail " + decimal_text(nail_id) + " is not valid UTF-8");
    return std::string(label, len);
}

// The options of the PDF template, as the writer takes them.
TemplateOptions template_options(const loomora_pdf_template_options &options) {
    TemplateOptions o;
    o.width_mm = options.width_mm;
    o.height_mm = options.height_mm;
    o.scale_percent = options.scale_percent;
    o.page = options.page;
    o.overlap_mm = options.overlap_mm;
    o.margin_mm = options.margin_mm;
    return o;
}

// The progress callback of an export, which may be NULL: the export goes on while it returns 0.
TemplateProgress progress_of(loomora_progress_fn cb, void *user) {
    return [cb, user](uint64_t done, uint64_t total) { return cb == nullptr || cb(user, done, total) == 0; };
}

// The nails of a template, each with its number: its label when the label entry is not NULL, else its identifier.
// `labels` is NULL or holds `count` entries.
std::vector<TemplateNail> template_nails(const loomora_nail *nails, const char *const *labels, size_t count) {
    std::vector<TemplateNail> list;
    list.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        TemplateNail n;
        n.x = nails[i].x;
        n.y = nails[i].y;
        n.diameter = nails[i].diameter;
        const bool labelled = labels != nullptr && labels[i] != nullptr;
        n.number = labelled ? label_text(labels[i], nails[i].id) : decimal_text(nails[i].id);
        list.push_back(n);
    }
    return list;
}

// The nailing area of a nail plan: its name, and the outline of shape_json resolved as
// loomora_shape_resolve resolves it, in the frame of the nails. Without a shape the outline is
// empty: the box of the options.
TemplateNailingArea nailing_area_of(const loomora_nail_template_input &input,
                                    const loomora_pdf_template_options &options) {
    TemplateNailingArea nailing_area;
    if (input.nailing_area_name != nullptr)
        nailing_area.name = input.nailing_area_name;
    if (input.shape_json == nullptr)
        return nailing_area;
    if (options.scale_percent != 100)
        throw loomora::format::FormatError(LOOMORA_ERR_INVALID,
                                           "scale_percent must be 100 with a shape: the outline keeps its size");
    rapidjson::Document doc;
    loomora::shape::parse_text(input.shape_json, std::strlen(input.shape_json), doc);
    const std::vector<loomora::shape::Point> outline =
        loomora::shape::resolve_nailing_area_frame(doc, std::string());
    for (std::size_t i = 0; i < outline.size(); ++i)
        nailing_area.outline.push_back(std::make_pair(outline[i].x, outline[i].y));
    return nailing_area;
}

} // namespace

extern "C" {

int32_t loomora_export_pdf_template(const loomora_pdf_template_options *options, const loomora_nail *nails,
                                    size_t count, loomora_sink_fn sink, void *user, loomora_progress_fn cb) {
    if (LOOMORA_UNLIKELY(options == nullptr || sink == nullptr || (nails == nullptr && count != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        CallbackSink out(sink, user);
        loomora::exports::write_pdf_template(template_options(*options), template_nails(nails, nullptr, count), out,
                                             progress_of(cb, user));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_export_nail_template(const loomora_pdf_template_options *options,
                                     const loomora_nail_template_input *input, loomora_sink_fn sink, void *user,
                                     loomora_progress_fn cb) {
    if (LOOMORA_UNLIKELY(options == nullptr || input == nullptr || sink == nullptr ||
                         (input->nails == nullptr && input->nail_count != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        const TemplateNailingArea nailing_area = nailing_area_of(*input, *options);
        const std::vector<TemplateNail> list = template_nails(input->nails, input->labels, input->nail_count);
        CallbackSink out(sink, user);
        loomora::exports::write_nail_template(template_options(*options), list, nailing_area, out,
                                              progress_of(cb, user));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_export_instructions(const loomora_project *p, uint32_t result, int32_t format,
                                    const char *options_json, loomora_sink_fn sink, void *user,
                                    loomora_progress_fn cb) {
    if (LOOMORA_UNLIKELY(p == nullptr || options_json == nullptr || sink == nullptr))
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::exports::InstructionOptions options =
            loomora::exports::parse_instruction_options(options_json, std::strlen(options_json));
        CallbackSink out(sink, user);
        const loomora::exports::InstructionProgress progress = [cb, user](uint64_t done,
                                                                          uint64_t total) {
            return cb == nullptr || cb(user, done, total) == 0;
        };
        loomora::exports::write_instructions(*p->reader, result, format, options, out, progress);
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

int32_t loomora_export_machine(const loomora_project *p, uint32_t result, int32_t format, const char *options_json,
                               loomora_sink_fn sink, void *user, loomora_progress_fn cb) {
    if (LOOMORA_UNLIKELY(p == nullptr || options_json == nullptr || sink == nullptr))
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::exports::MachineOptions options =
            loomora::exports::parse_machine_options(options_json, std::strlen(options_json));
        CallbackSink out(sink, user);
        const loomora::exports::MachineProgress progress = [cb, user](uint64_t done, uint64_t total) {
            return cb == nullptr || cb(user, done, total) == 0;
        };
        loomora::exports::write_machine(*p->reader, result, format, options, out, progress);
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
