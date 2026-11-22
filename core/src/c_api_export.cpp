// The export functions of the C API (loomora_export.h). Only the PDF template for now: the instructions (T074)
// and the machine files (T076) are added to this file. No exception crosses the boundary.
#include "../include/loomora.h"

#include <cstddef>
#include <vector>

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
        std::vector<TemplateNail> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            TemplateNail n;
            n.x = nails[i].x;
            n.y = nails[i].y;
            n.diameter = nails[i].diameter;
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

} // extern "C"
