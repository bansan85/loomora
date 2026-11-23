#include "step_stream.hpp"

#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "format/codec/sequence_codec.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"

namespace loomora {
namespace exports {

void fail(int code, const std::string &message) { throw format::FormatError(code, message); }

const char *type_name(format::StepType type) {
    return type == format::kStepStart ? "start" : type == format::kStepEnd ? "end" : "segment";
}

const char *dir_name(bool ccw) { return ccw ? "CCW" : "CW"; }

std::string one_line(const std::string &text) {
    std::string out = text;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(out[i]);
        if (c < 0x20 || c == 0x7F)
            out[i] = ' ';
    }
    return out;
}

void csv_field(std::string &out, const std::string &text) {
    if (text.find_first_of(",\"\r\n") == std::string::npos) {
        out += text;
        return;
    }
    out += '"';
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"')
            out += '"';
        out += text[i];
    }
    out += '"';
}

std::size_t checked_spool(const format::ResultRecord &record, const format::SequenceStep &step) {
    if (step.spool_index >= record.result.spools.size())
        fail(LOOMORA_ERR_CORRUPT, "a step refers to a spool that the result does not select");
    return step.spool_index;
}

void Output::flush() {
    if (buf_.empty())
        return;
    if (!sink_.write(buf_.data(), buf_.size()))
        fail(LOOMORA_ERR_CANCELLED, "the sink stopped the export");
    buf_.clear();
}

bool StepBlocks::next(std::vector<format::SequenceStep> &block) {
    if (done_ >= total_)
        return false;
    const std::uint64_t left = total_ - done_;
    const std::size_t want = static_cast<std::size_t>(left < kStepBlock ? left : kStepBlock);
    reader_.read_steps(result_, done_, want, block);
    if (block.empty())
        fail(LOOMORA_ERR_CORRUPT, "the sequence of the result is shorter than its step count");
    done_ += block.size();
    return true;
}

} // namespace exports
} // namespace loomora
