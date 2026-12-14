// The export functions of the C API (loomora_export.h): the PDF template, the manual instructions and the
// machine files. No exception crosses the boundary.
#include "../include/loomora.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "c_api_project_reader_handle.hpp"
#include "exports/instructions.hpp"
#include "exports/machine.hpp"
#include "exports/pdf_template.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"

namespace {

using loomora::exports::ByteSink;
using loomora::exports::TemplateNail;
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

// The number of a nail that has no label: its identifier in decimal.
std::string identifier_text(uint32_t id) {
    std::string text;
    loomora::exports::append_integer(text, id);
    return text;
}

} // namespace

extern "C" {

int32_t loomora_export_pdf_template(const loomora_pdf_template_options *options, const loomora_nail *nails,
                                    size_t count, loomora_sink_fn sink, void *user, loomora_progress_fn cb) {
    if (LOOMORA_UNLIKELY(options == nullptr || sink == nullptr || (nails == nullptr && count != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        TemplateOptions o;
        o.width_mm = options->width_mm;
        o.height_mm = options->height_mm;
        o.scale_percent = options->scale_percent;
        o.page = options->page;
        o.overlap_mm = options->overlap_mm;
        o.margin_mm = options->margin_mm;
        std::vector<TemplateNail> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            TemplateNail n;
            n.x = nails[i].x;
            n.y = nails[i].y;
            n.diameter = nails[i].diameter;
            n.number = identifier_text(nails[i].id);
            list.push_back(n);
        }
        CallbackSink out(sink, user);
        const TemplateProgress progress = [cb, user](uint64_t done, uint64_t total) {
            return cb == nullptr || cb(user, done, total) == 0;
        };
        loomora::exports::write_pdf_template(o, list, out, progress);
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
