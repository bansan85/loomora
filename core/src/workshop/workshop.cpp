// The workshop logic (workshop.hpp): the lines of the four winding conventions, the unweaving search and the
// progress store. The store reuses the atomic file sink of the project format (format/io): a temporary file in the
// same folder, flushed to stable storage, then renamed over the record.
#include "workshop/workshop.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "format/io/file.hpp"
#include "format/io/sink.hpp"
#include "format/io/source.hpp"
#include "format/report.hpp"
#include "internal/decimal.hpp"
#include "loomora.h"

namespace loomora {
namespace workshop {
namespace {

// A progress record is a few hundred bytes; a larger file is not one of ours.
const std::size_t kMaxRecordBytes = 64 * 1024;

#if defined(_WIN32)
const char kSeparator = '\\';
#else
const char kSeparator = '/';
#endif

[[noreturn]] void refuse(int code, const std::string &message) { throw format::FormatError(code, message); }

// The position of a nail of the sequence; a step that names a nail of no layout is a damaged sequence.
Point position(const Sequence &seq, std::uint32_t nail) {
    std::map<std::uint32_t, Point>::const_iterator it = seq.nails.find(nail);
    if (it == seq.nails.end())
        refuse(LOOMORA_ERR_CORRUPT, "a step names a nail that is not in the layout");
    return it->second;
}

// The hour where the thread arrives at `to` coming from `from`: the side where `from` lies, seen from `to`. The
// horizontal side wins when it is the larger difference; otherwise the vertical one (12 when `from` is above).
int arrival_hour(const Point &from, const Point &to) {
    const double dx = from.x - to.x;
    const double dy = from.y - to.y;
    if (std::fabs(dx) > std::fabs(dy))
        return dx < 0 ? 9 : 3;
    return dy < 0 ? 6 : 12;
}

// The pass: the arrival hour turned 3 hours clockwise for CW, 3 hours counter-clockwise (9 hours clockwise) for CCW.
int passing_hour(int hour, bool ccw) {
    const int shift = ccw ? 9 : 3;
    return (hour - 1 + shift) % 12 + 1;
}

// The name of a pass on the dial; the hours are 12, 3, 6 and 9 only, 9 is the default.
const char *dial_name(int hour) {
    switch (hour) {
    case 12:
        return "over the top";
    case 3:
        return "on the right";
    case 6:
        return "at the bottom";
    default:
        return "on the left";
    }
}

bool is_lower_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

// The canonical lowercase UUID text (8-4-4-4-12): the identifier is a file name part, so nothing else passes.
void check_project_id(const std::string &id) {
    if (id.size() != 36)
        refuse(LOOMORA_ERR_INVALID, "the project identifier is not a UUID");
    for (std::size_t i = 0; i < id.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? id[i] != '-' : !is_lower_hex(id[i]))
            refuse(LOOMORA_ERR_INVALID, "the project identifier is not a lowercase UUID");
    }
}

// The time stamp of a progress record: 1 to kMaxUpdatedAt printable ASCII characters, no quote and no backslash
// (it is written as a JSON string without escapes).
bool valid_updated_at(const std::string &text) {
    if (text.empty() || text.size() > kMaxUpdatedAt)
        return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x20 || c > 0x7E || c == '"' || c == '\\')
            return false;
    }
    return true;
}

// The file of one record, in the folder `dir`.
std::string record_path(const std::string &dir, const std::string &project_id, std::uint32_t result_id) {
    if (dir.empty())
        refuse(LOOMORA_ERR_INVALID, "the progress folder is empty");
    check_project_id(project_id);
    std::string path = dir;
    if (path[path.size() - 1] != '/' && path[path.size() - 1] != '\\')
        path += kSeparator;
    path += "progress-" + project_id + "-" + loomora::internal::decimal(result_id) + ".json";
    return path;
}

std::string to_json(const std::string &project_id, std::uint32_t result_id, const Progress &state) {
    std::string out = "{\"version\":1,\"project_id\":\"" + project_id + "\",\"result_id\":" +
                      loomora::internal::decimal(result_id) + ",\"step\":" +
                      loomora::internal::decimal(state.step) + ",\"bookmarks\":[";
    for (std::size_t i = 0; i < state.bookmarks.size(); ++i) {
        if (i != 0)
            out += ',';
        out += loomora::internal::decimal(state.bookmarks[i]);
    }
    out += "],\"updated_at\":\"" + state.updated_at + "\"}\n";
    return out;
}

// Refuses a damaged progress record (a file that is not one of ours, or one of another project or result).
[[noreturn]] void corrupt(const char *what) { refuse(LOOMORA_ERR_CORRUPT, std::string("progress record: ") + what); }

} // namespace

Description describe(const Sequence &seq, std::uint64_t step, int convention) {
    if (convention < kRelative || convention > kTechnicalCcw)
        refuse(LOOMORA_ERR_INVALID, "unknown winding convention");
    if (step < 1 || step > seq.steps.size())
        refuse(LOOMORA_ERR_INVALID, "step outside 1 to the number of steps");
    const Step &cur = seq.steps[static_cast<std::size_t>(step - 1)];
    const Point at = position(seq, cur.nail);
    const bool first = step == 1;

    Description d;
    d.step = step;
    d.steps = seq.steps.size();
    d.nail = cur.nail;
    d.next_nail = step < d.steps ? seq.steps[static_cast<std::size_t>(step)].nail : 0;
    d.spool_index = cur.spool_index;
    d.ccw = cur.ccw;
    switch (convention) {
    case kRelative:
        if (first)
            d.line = "start";
        else
            d.line = cur.ccw ? "go around on the right" : "go around on the left";
        break;
    case kDial:
        if (first) {
            d.line = "start";
        } else {
            const Point from = position(seq, seq.steps[static_cast<std::size_t>(step - 2)].nail);
            const int hour = passing_hour(arrival_hour(from, at), cur.ccw);
            d.line = std::string("pass ") + dial_name(hour) + " (" + loomora::internal::decimal(hour) + " o'clock)";
        }
        break;
    case kTechnicalCw:
        d.line = cur.ccw ? "CCW" : "CW";
        break;
    default: // kTechnicalCcw: the same rotation read from the back of the nail
        d.line = cur.ccw ? "CW" : "CCW";
        break;
    }
    return d;
}

std::uint64_t unweave(const Sequence &seq, std::uint64_t current, const std::vector<std::uint32_t> &nails) {
    if (nails.empty())
        refuse(LOOMORA_ERR_INVALID, "no nail is given");
    if (current < 1 || current > seq.steps.size())
        refuse(LOOMORA_ERR_INVALID, "current step outside 1 to the number of steps");
    const std::uint64_t first = current > kUnweaveWindow ? current - kUnweaveWindow + 1 : 1;
    std::uint64_t found = 0;
    std::size_t hits = 0;
    for (std::uint64_t t = first; t <= current; ++t) {
        bool match = true;
        // nails[j] is the nail of the step j steps before t: that step must exist (j < t) and carry the nail.
        for (std::size_t j = 0; match && j < nails.size(); ++j)
            match = j < t && seq.steps[static_cast<std::size_t>(t - j - 1)].nail == nails[j];
        if (match) {
            ++hits;
            found = t;
        }
    }
    if (hits == 0)
        refuse(LOOMORA_ERR_NOT_FOUND, "no step of the last 20 has these nails");
    if (hits > 1)
        refuse(LOOMORA_ERR_AMBIGUOUS, "several steps of the last 20 have these nails");
    return found;
}

void save_progress(const std::string &dir, const std::string &project_id, std::uint32_t result_id,
                   const Progress &state) {
    if (state.bookmarks.size() > kMaxBookmarks)
        refuse(LOOMORA_ERR_INVALID, "more bookmarks than a progress record keeps");
    if (!valid_updated_at(state.updated_at))
        refuse(LOOMORA_ERR_INVALID, "the time of the progress is not a short printable text");
    const std::string path = record_path(dir, project_id, result_id);
    const std::string text = to_json(project_id, result_id, state);
    // Destroyed without commit() (a write failure), the sink removes its temporary file.
    std::unique_ptr<format::Sink> sink = format::create_file_sink(path);
    sink->write(text.data(), text.size());
    sink->commit();
}

Progress load_progress(const std::string &dir, const std::string &project_id, std::uint32_t result_id) {
    const std::string path = record_path(dir, project_id, result_id);
    if (!format::path_exists(path))
        refuse(LOOMORA_ERR_NOT_FOUND, "no progress is saved for this result");
    std::unique_ptr<format::Source> source = format::open_file_source(path);
    const std::uint64_t size = source->size();
    if (size > kMaxRecordBytes)
        corrupt("the file is too large");
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size != 0 && !format::read_exact(*source, 0, &text[0], text.size()))
        corrupt("the file is shorter than its size");
    if (text.find('\0') != std::string::npos)
        corrupt("a NUL byte in the text");

    rapidjson::Document doc;
    doc.Parse(text.c_str());
    if (doc.HasParseError() || !doc.IsObject())
        corrupt("not a JSON object");
    // The six members, and only them.
    static const char *const kMembers[] = {"version", "project_id", "result_id", "step", "bookmarks", "updated_at"};
    for (std::size_t i = 0; i < sizeof kMembers / sizeof kMembers[0]; ++i) {
        if (!doc.HasMember(kMembers[i]))
            corrupt("a member is missing");
    }
    if (doc.MemberCount() != sizeof kMembers / sizeof kMembers[0])
        corrupt("an unknown member");

    const rapidjson::Value &version = doc["version"];
    if (!version.IsUint() || version.GetUint() != 1)
        corrupt("unsupported version");
    const rapidjson::Value &id = doc["project_id"];
    if (!id.IsString() || std::string(id.GetString(), id.GetStringLength()) != project_id)
        corrupt("the record belongs to another project");
    const rapidjson::Value &result = doc["result_id"];
    if (!result.IsUint() || result.GetUint() != result_id)
        corrupt("the record belongs to another result");
    const rapidjson::Value &step = doc["step"];
    if (!step.IsUint64())
        corrupt("the step is not a whole number");
    const rapidjson::Value &marks = doc["bookmarks"];
    if (!marks.IsArray() || marks.Size() > kMaxBookmarks)
        corrupt("the bookmarks are not a short list");
    const rapidjson::Value &time = doc["updated_at"];
    if (!time.IsString() || !valid_updated_at(std::string(time.GetString(), time.GetStringLength())))
        corrupt("the time is not a short printable text");

    Progress state;
    state.step = step.GetUint64();
    state.updated_at.assign(time.GetString(), time.GetStringLength());
    for (rapidjson::SizeType i = 0; i < marks.Size(); ++i) {
        if (!marks[i].IsUint64())
            corrupt("a bookmark is not a whole number");
        state.bookmarks.push_back(marks[i].GetUint64());
    }
    return state;
}

} // namespace workshop
} // namespace loomora
