// The helpers that the writers of a stored sequence share (instructions.cpp, machine.cpp): the sink
// buffer, the blocks of steps read from a result, the check of a step against its result and the text
// of the fields. A writer reads the sequence once in weaving order, in blocks, and holds one block of
// steps at a time.
#ifndef LOOMORA_EXPORTS_STEP_STREAM_HPP
#define LOOMORA_EXPORTS_STEP_STREAM_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "format/codec/sequence_codec.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "pdf_writer.hpp"

namespace loomora {
namespace exports {

const std::uint64_t kStepBlock = 4096;     // steps read from the sequence at a time
const std::size_t kFlushBytes = 64 * 1024; // text handed to the sink at a time

// Throws FormatError(code, message).
[[noreturn]] void fail(int code, const std::string &message);

// The text of a step field: "start", "end" or "segment"; "CCW" or "CW".
const char *type_name(format::StepType type);
const char *dir_name(bool ccw);

// A text kept on one line: control characters become spaces.
std::string one_line(const std::string &text);

// A CSV field (RFC 4180): quoted when it holds a comma, a quote or a line break, the quotes doubled.
void csv_field(std::string &out, const std::string &text);

// The position in the spool selection of the result of a step, checked: LOOMORA_ERR_CORRUPT when the
// step refers to a spool that the result does not select (the validator checks it too).
std::size_t checked_spool(const format::ResultRecord &record, const format::SequenceStep &step);

// The text of a sink. The bytes are handed over in pieces of about kFlushBytes; a refusal by the sink
// cancels the export with LOOMORA_ERR_CANCELLED.
class Output {
  public:
    explicit Output(ByteSink &sink) : sink_(sink) {}

    void add(const std::string &text) {
        buf_ += text;
        if (buf_.size() >= kFlushBytes)
            flush();
    }

    void flush();

  private:
    ByteSink &sink_;
    std::string buf_;
};

// The steps of a result, read in blocks in weaving order.
class StepBlocks {
  public:
    StepBlocks(const format::ProjectReader &reader, std::uint32_t result, std::uint64_t total)
        : reader_(reader), result_(result), total_(total), done_(0) {}

    // Replaces `block` with the next steps; false at the end of the sequence.
    bool next(std::vector<format::SequenceStep> &block);

    // The steps read so far.
    std::uint64_t done() const { return done_; }

  private:
    const format::ProjectReader &reader_;
    std::uint32_t result_;
    std::uint64_t total_;
    std::uint64_t done_;
};

} // namespace exports
} // namespace loomora

#endif
