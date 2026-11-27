// tools/clipper2_dump/dump.cpp
//
// Dumper of the Clipper2 acceptance corpus (docs/implementation/specs/006-path-computation/contracts/
// clipper2-port-acceptance.md, sections "Corpus case file" and "Dump format").
// It reads one corpus case file, runs the operation of the case with the public Clipper2 API
// and prints the dump on stdout. The dump has no input block.
//
// The operation grammar is the one of the corpus generator (tools/gen_clipper2_corpus.py, module
// docstring): every key of an operation is written, in the order given below, and the dumper
// requires exactly those keys.
//
// This file is C++11 and uses only the public API of Clipper2 (clipper2/clipper.h). It is built
// without change against the official library (reference, C++17) and against the port (C++11
// mode), so both dumps come from the same source.
//
// Build, reference (official Clipper2 at the pinned commit, C++17, Windows clang++):
//   clang++ -std=c++17 -O2 -I<clipper2>/CPP/Clipper2Lib/include
//     <clipper2>/CPP/Clipper2Lib/src/clipper.engine.cpp
//     <clipper2>/CPP/Clipper2Lib/src/clipper.offset.cpp
//     <clipper2>/CPP/Clipper2Lib/src/clipper.rectclip.cpp
//     tools/clipper2_dump/dump.cpp -o <build>/clipper2_dump-cpp17.exe
// Build, port (the same command with -std=c++11, the port's checkout as <clipper2>):
//   clang++ -std=c++11 -O2 -I<clipper2>/CPP/Clipper2Lib/include
//     <clipper2>/CPP/Clipper2Lib/src/clipper.engine.cpp
//     <clipper2>/CPP/Clipper2Lib/src/clipper.offset.cpp
//     <clipper2>/CPP/Clipper2Lib/src/clipper.rectclip.cpp
//     tools/clipper2_dump/dump.cpp -o <build>/clipper2_dump-cpp11.exe
// Here <clipper2> is the root of the fork checkout (the folder that holds CPP/).
//
// Usage: clipper2_dump <case file>
// Exit status: 0 the case ran and its dump is on stdout; 1 the case file is unreadable or
// malformed, the operation is unknown or Clipper2 reported an error (message on stderr);
// 2 usage.
//
// Inputs: the paths of the case file, in their order, each with its closed flag.
//
// Operations (the whole text after "op " is copied to the dump, so the operation is compared as
// text by the checker). Each key=value argument is written as shown, and in this order:
//
//   Clip <ClipType> <FillRule> subjects=<n> open=<m> reverse=<0|1> preserve=<0|1> tree=<0|1>
//       ClipType: NoClip | Intersection | Union | Difference | Xor
//       FillRule: EvenOdd | NonZero | Positive | Negative
//       Inputs: the first n paths are closed subjects (closed flag 1), the next m are open subjects
//       (closed flag 0), the others are clips (closed flag 1). A flag that does not match is an
//       error. Clipper64 gets ReverseSolution(reverse) and PreserveCollinear(preserve), then
//       AddSubject, AddOpenSubject and AddClip, then Execute with the fill rule.
//       tree=0: Execute into closed and open paths.
//       tree=1: Execute into a PolyTree64 and open paths; the closed paths are the paths of the
//       tree, PolyTreeToPaths64 (depth-first order of the tree).
//       Output: the closed paths, then the open paths.
//   Inflate delta=<d> join=<Square|Bevel|Round|Miter> end=<Polygon|Joined|Butt|Square|Round>
//           miter=<m> arc=<a> reverse=<0|1> preserve=<0|1> tree=<0|1>
//       ClipperOffset(miter, arc, preserve, reverse) gets AddPaths(inputs, join, end), then
//       Execute with delta (a decimal number, as written in the case file).
//       The closed flag of each input must be 1 for end=Polygon and 0 for the other end types.
//       tree=0: Execute into paths. tree=1: Execute into a PolyTree64; the paths are
//       PolyTreeToPaths64 of the tree.
//       Output: the closed paths (closed flag 1).
//   RectClip left=<l> top=<t> right=<r> bottom=<b>
//       RectClip(Rect64(l, t, r, b), inputs). The inputs must be closed: RectClip clips polygons
//       (RectClipLines is not in the grammar).
//       Output: the closed paths (closed flag 1).
//   SimplifyPath epsilon=<e> closed=<0|1>
//       SimplifyPath(input, epsilon, closed): exactly one input path, whose closed flag is the
//       closed argument.
//       Output: the one result path, with closed flag <closed>.
//   TrimCollinear open=<0|1>
//       TrimCollinear(input, open): exactly one input path, whose closed flag is 1 - open.
//       Output: the one result path, with closed flag 1 - open.
//
// Output rule for open paths (the contract does not fix it): the dump lists the closed paths first,
// each with closed flag 1, then the open paths, each with closed flag 0. Within each group the
// paths and their vertices are in the order Clipper2 returns them: nothing is sorted, reversed or
// normalised. The out line gives the total of both groups.

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <istream>
#include <sstream>
#include <string>
#include <vector>

#include "clipper2/clipper.h"

namespace c2 = Clipper2Lib;

namespace {

// One input path of a case file.
struct InputPath {
    c2::Path64 vertices;
    bool closed;
};

// A parsed case file.
struct Case {
    std::string name; // the rest of the "case" line
    std::vector<InputPath> inputs;
    std::string op; // the rest of the "op" line, copied to the dump as it is
};

// The paths an operation produces: the closed ones are printed first, then the open ones.
struct Result {
    c2::Paths64 closed;
    c2::Paths64 open;
};

// Builds "file:line: reason" for the messages.
std::string Where(const std::string &file, std::size_t line, const std::string &reason) {
    std::ostringstream os;
    os << file << ":" << line << ": " << reason;
    return os.str();
}

// Builds "case <name>: reason" for the messages of an operation.
std::string CaseError(const Case &c, const std::string &reason) {
    return "case " + c.name + ": " + reason;
}

// Splits a line on blanks.
std::vector<std::string> Tokens(const std::string &line) {
    std::vector<std::string> out;
    std::istringstream is(line);
    std::string token;
    while (is >> token) {
        out.push_back(token);
    }
    return out;
}

// Parses a whole token as a decimal int64 (the library's coordinates are int64).
bool ParseInt64(const std::string &text, std::int64_t &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(text.c_str(), &end, 10);
    if (errno == ERANGE || end != text.c_str() + text.size()) {
        return false;
    }
    value = static_cast<std::int64_t>(parsed);
    return true;
}

// Parses a whole token as a finite decimal number.
bool ParseDouble(const std::string &text, double &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    value = std::strtod(text.c_str(), &end);
    // NaN and the infinities fail the range test.
    return end == text.c_str() + text.size() && value > -1e300 && value < 1e300;
}

// Parses a flag written 0 or 1.
bool ParseFlag(const std::string &text, bool &value) {
    if (text == "0") {
        value = false;
    } else if (text == "1") {
        value = true;
    } else {
        return false;
    }
    return true;
}

// Reads the arguments of an operation from tokens[first]: one "key=value" token per key, the keys
// in the given order, and nothing after them. The values are returned in the same order.
bool KeyValues(const std::vector<std::string> &tokens, std::size_t first,
               const std::vector<std::string> &keys, std::vector<std::string> &values) {
    values.clear();
    if (tokens.size() != first + keys.size()) {
        return false;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const std::string prefix = keys[i] + "=";
        const std::string &token = tokens[first + i];
        if (token.compare(0, prefix.size(), prefix) != 0) {
            return false;
        }
        values.push_back(token.substr(prefix.size()));
    }
    return true;
}

// Reads the lines of the case file; a carriage return at the end of a line is removed.
class LineReader {
  public:
    explicit LineReader(std::istream &in) : in_(in), number_(0) {}

    bool Next(std::string &line) {
        if (!std::getline(in_, line)) {
            return false;
        }
        ++number_;
        if (!line.empty() && line[line.size() - 1] == '\r') {
            line.erase(line.size() - 1);
        }
        return true;
    }

    std::size_t Number() const { return number_; }

  private:
    std::istream &in_;
    std::size_t number_;
};

// Reads the next line of the case file; false with a message at the end of the file.
bool NextLine(LineReader &reader, const std::string &file, std::string &line, std::string &error) {
    if (reader.Next(line)) {
        return true;
    }
    error = Where(file, reader.Number() + 1, "unexpected end of the case file");
    return false;
}

// Reads the case block: the case line, the input block, the op line.
bool ReadCase(const std::string &file, Case &c, std::string &error) {
    std::ifstream in(file.c_str());
    if (!in) {
        error = file + ": cannot open the case file";
        return false;
    }
    LineReader reader(in);
    std::string line;

    if (!NextLine(reader, file, line, error)) {
        return false;
    }
    if (line.size() <= 5 || line.compare(0, 5, "case ") != 0) {
        error = Where(file, reader.Number(), "expected a line 'case <name>'");
        return false;
    }
    c.name = line.substr(5);

    if (!NextLine(reader, file, line, error)) {
        return false;
    }
    std::vector<std::string> tokens = Tokens(line);
    std::int64_t count = 0;
    if (tokens.size() != 2 || tokens[0] != "in" || !ParseInt64(tokens[1], count) || count < 0) {
        error = Where(file, reader.Number(), "expected a line 'in <number of paths>'");
        return false;
    }

    for (std::int64_t i = 0; i < count; ++i) {
        if (!NextLine(reader, file, line, error)) {
            return false;
        }
        tokens = Tokens(line);
        std::int64_t vertex_count = 0;
        if (tokens.size() != 3 || tokens[0] != "path" || !ParseInt64(tokens[1], vertex_count) ||
            vertex_count < 0 || (tokens[2] != "0" && tokens[2] != "1")) {
            error = Where(file, reader.Number(),
                          "expected a line 'path <number of vertices> <closed 0|1>'");
            return false;
        }
        InputPath path;
        path.closed = tokens[2] == "1";
        for (std::int64_t v = 0; v < vertex_count; ++v) {
            if (!NextLine(reader, file, line, error)) {
                return false;
            }
            tokens = Tokens(line);
            std::int64_t x = 0;
            std::int64_t y = 0;
            if (tokens.size() != 2 || !ParseInt64(tokens[0], x) || !ParseInt64(tokens[1], y)) {
                error = Where(file, reader.Number(),
                              "expected a vertex line '<x> <y>' in integer micrometres");
                return false;
            }
            path.vertices.push_back(c2::Point64(x, y));
        }
        c.inputs.push_back(path);
    }

    if (!NextLine(reader, file, line, error)) {
        return false;
    }
    if (line.size() <= 3 || line.compare(0, 3, "op ") != 0) {
        error = Where(file, reader.Number(), "expected a line 'op <operation>'");
        return false;
    }
    c.op = line.substr(3);

    // Only blank lines may follow the op line.
    while (reader.Next(line)) {
        if (!Tokens(line).empty()) {
            error = Where(file, reader.Number(), "unexpected text after the op line");
            return false;
        }
    }
    return true;
}

bool ParseClipType(const std::string &text, c2::ClipType &value) {
    if (text == "NoClip") {
        value = c2::ClipType::NoClip;
    } else if (text == "Intersection") {
        value = c2::ClipType::Intersection;
    } else if (text == "Union") {
        value = c2::ClipType::Union;
    } else if (text == "Difference") {
        value = c2::ClipType::Difference;
    } else if (text == "Xor") {
        value = c2::ClipType::Xor;
    } else {
        return false;
    }
    return true;
}

bool ParseFillRule(const std::string &text, c2::FillRule &value) {
    if (text == "EvenOdd") {
        value = c2::FillRule::EvenOdd;
    } else if (text == "NonZero") {
        value = c2::FillRule::NonZero;
    } else if (text == "Positive") {
        value = c2::FillRule::Positive;
    } else if (text == "Negative") {
        value = c2::FillRule::Negative;
    } else {
        return false;
    }
    return true;
}

bool ParseJoinType(const std::string &text, c2::JoinType &value) {
    if (text == "Square") {
        value = c2::JoinType::Square;
    } else if (text == "Bevel") {
        value = c2::JoinType::Bevel;
    } else if (text == "Round") {
        value = c2::JoinType::Round;
    } else if (text == "Miter") {
        value = c2::JoinType::Miter;
    } else {
        return false;
    }
    return true;
}

bool ParseEndType(const std::string &text, c2::EndType &value) {
    if (text == "Polygon") {
        value = c2::EndType::Polygon;
    } else if (text == "Joined") {
        value = c2::EndType::Joined;
    } else if (text == "Butt") {
        value = c2::EndType::Butt;
    } else if (text == "Square") {
        value = c2::EndType::Square;
    } else if (text == "Round") {
        value = c2::EndType::Round;
    } else {
        return false;
    }
    return true;
}

// Clip <ClipType> <FillRule> subjects=<n> open=<m> reverse=<0|1> preserve=<0|1> tree=<0|1>
bool RunClip(const Case &c, const std::vector<std::string> &tokens, Result &result,
             std::string &error) {
    const std::vector<std::string> keys = {"subjects", "open", "reverse", "preserve", "tree"};
    std::vector<std::string> values;
    c2::ClipType clip_type = c2::ClipType::NoClip;
    c2::FillRule fill_rule = c2::FillRule::EvenOdd;
    std::int64_t subjects = 0;
    std::int64_t open_count = 0;
    bool reverse = false;
    bool preserve = false;
    bool tree = false;
    if (tokens.size() < 3 || !ParseClipType(tokens[1], clip_type) ||
        !ParseFillRule(tokens[2], fill_rule) || !KeyValues(tokens, 3, keys, values) ||
        !ParseInt64(values[0], subjects) || !ParseInt64(values[1], open_count) ||
        !ParseFlag(values[2], reverse) || !ParseFlag(values[3], preserve) ||
        !ParseFlag(values[4], tree) || subjects < 0 || open_count < 0) {
        error = CaseError(c, "expected 'Clip <ClipType> <FillRule> subjects=<n> open=<m> "
                             "reverse=<0|1> preserve=<0|1> tree=<0|1>'");
        return false;
    }
    if (subjects + open_count > static_cast<std::int64_t>(c.inputs.size())) {
        error = CaseError(c, "subjects and open count more paths than the case has");
        return false;
    }

    c2::Paths64 closed_subjects;
    c2::Paths64 open_subjects;
    c2::Paths64 clips;
    for (std::size_t i = 0; i < c.inputs.size(); ++i) {
        const InputPath &path = c.inputs[i];
        const std::string number = std::to_string(i + 1);
        const std::int64_t index = static_cast<std::int64_t>(i);
        if (index < subjects) {
            if (!path.closed) {
                error = CaseError(c, "input path " + number + " is open but is a closed subject");
                return false;
            }
            closed_subjects.push_back(path.vertices);
        } else if (index < subjects + open_count) {
            if (path.closed) {
                error = CaseError(c, "input path " + number + " is closed but is an open subject");
                return false;
            }
            open_subjects.push_back(path.vertices);
        } else {
            if (!path.closed) {
                error = CaseError(c, "input path " + number + " is open and cannot be a clip");
                return false;
            }
            clips.push_back(path.vertices);
        }
    }

    c2::Clipper64 clipper;
    clipper.ReverseSolution(reverse);
    clipper.PreserveCollinear(preserve);
    clipper.AddSubject(closed_subjects);
    clipper.AddOpenSubject(open_subjects);
    clipper.AddClip(clips);
    bool ok = false;
    if (tree) {
        c2::PolyTree64 polytree;
        ok = clipper.Execute(clip_type, fill_rule, polytree, result.open);
        result.closed = c2::PolyTreeToPaths64(polytree);
    } else {
        ok = clipper.Execute(clip_type, fill_rule, result.closed, result.open);
    }
    if (!ok) {
        error = CaseError(c, "Clipper2 failed with error code " +
                                 std::to_string(clipper.ErrorCode()));
        return false;
    }
    return true;
}

// Inflate delta=<d> join=<JoinType> end=<EndType> miter=<m> arc=<a> reverse=<0|1>
//       preserve=<0|1> tree=<0|1>
bool RunInflate(const Case &c, const std::vector<std::string> &tokens, Result &result,
                std::string &error) {
    const std::vector<std::string> keys = {"delta", "join",     "end",      "miter",
                                           "arc",   "reverse", "preserve", "tree"};
    std::vector<std::string> values;
    double delta = 0.0;
    c2::JoinType join_type = c2::JoinType::Bevel;
    c2::EndType end_type = c2::EndType::Polygon;
    double miter = 0.0;
    double arc = 0.0;
    bool reverse = false;
    bool preserve = false;
    bool tree = false;
    if (!KeyValues(tokens, 1, keys, values) || !ParseDouble(values[0], delta) ||
        !ParseJoinType(values[1], join_type) || !ParseEndType(values[2], end_type) ||
        !ParseDouble(values[3], miter) || !ParseDouble(values[4], arc) ||
        !ParseFlag(values[5], reverse) || !ParseFlag(values[6], preserve) ||
        !ParseFlag(values[7], tree)) {
        error = CaseError(c, "expected 'Inflate delta=<d> join=<JoinType> end=<EndType> miter=<m> "
                             "arc=<a> reverse=<0|1> preserve=<0|1> tree=<0|1>'");
        return false;
    }

    c2::Paths64 paths;
    for (std::size_t i = 0; i < c.inputs.size(); ++i) {
        const InputPath &path = c.inputs[i];
        if (path.closed != (end_type == c2::EndType::Polygon)) {
            error = CaseError(c, "input path " + std::to_string(i + 1) +
                                     " has a closed flag that does not match the end type");
            return false;
        }
        paths.push_back(path.vertices);
    }

    c2::ClipperOffset offset(miter, arc, preserve, reverse);
    offset.AddPaths(paths, join_type, end_type);
    if (tree) {
        c2::PolyTree64 polytree;
        offset.Execute(delta, polytree);
        result.closed = c2::PolyTreeToPaths64(polytree);
    } else {
        result.closed.clear();
        offset.Execute(delta, result.closed);
    }
    if (offset.ErrorCode() != 0) {
        error = CaseError(c, "ClipperOffset failed with error code " +
                                 std::to_string(offset.ErrorCode()));
        return false;
    }
    return true;
}

// RectClip left=<l> top=<t> right=<r> bottom=<b>
bool RunRectClip(const Case &c, const std::vector<std::string> &tokens, Result &result,
                 std::string &error) {
    const std::vector<std::string> keys = {"left", "top", "right", "bottom"};
    std::vector<std::string> values;
    std::int64_t left = 0;
    std::int64_t top = 0;
    std::int64_t right = 0;
    std::int64_t bottom = 0;
    if (!KeyValues(tokens, 1, keys, values) || !ParseInt64(values[0], left) ||
        !ParseInt64(values[1], top) || !ParseInt64(values[2], right) ||
        !ParseInt64(values[3], bottom)) {
        error = CaseError(c, "expected 'RectClip left=<l> top=<t> right=<r> bottom=<b>'");
        return false;
    }

    c2::Paths64 paths;
    for (std::size_t i = 0; i < c.inputs.size(); ++i) {
        if (!c.inputs[i].closed) {
            error = CaseError(c, "input path " + std::to_string(i + 1) +
                                     " is open; RectClip takes closed paths");
            return false;
        }
        paths.push_back(c.inputs[i].vertices);
    }

    const c2::Rect64 rect(left, top, right, bottom);
    result.closed = c2::RectClip(rect, paths);
    return true;
}

// SimplifyPath epsilon=<e> closed=<0|1>: one input path, which has the closed flag of the argument.
bool RunSimplifyPath(const Case &c, const std::vector<std::string> &tokens, Result &result,
                     std::string &error) {
    const std::vector<std::string> keys = {"epsilon", "closed"};
    std::vector<std::string> values;
    double epsilon = 0.0;
    bool closed = false;
    if (!KeyValues(tokens, 1, keys, values) || !ParseDouble(values[0], epsilon) ||
        !ParseFlag(values[1], closed)) {
        error = CaseError(c, "expected 'SimplifyPath epsilon=<e> closed=<0|1>'");
        return false;
    }
    if (c.inputs.size() != 1 || c.inputs[0].closed != closed) {
        error = CaseError(c, "SimplifyPath takes one input path whose closed flag is the argument");
        return false;
    }

    const c2::Path64 simplified = c2::SimplifyPath(c.inputs[0].vertices, epsilon, closed);
    if (closed) {
        result.closed.push_back(simplified);
    } else {
        result.open.push_back(simplified);
    }
    return true;
}

// TrimCollinear open=<0|1>: one input path, which has the closed flag 1 - open.
bool RunTrimCollinear(const Case &c, const std::vector<std::string> &tokens, Result &result,
                      std::string &error) {
    const std::vector<std::string> keys = {"open"};
    std::vector<std::string> values;
    bool open = false;
    if (!KeyValues(tokens, 1, keys, values) || !ParseFlag(values[0], open)) {
        error = CaseError(c, "expected 'TrimCollinear open=<0|1>'");
        return false;
    }
    if (c.inputs.size() != 1 || c.inputs[0].closed == open) {
        error = CaseError(c, "TrimCollinear takes one input path, closed unless open=1");
        return false;
    }

    const c2::Path64 trimmed = c2::TrimCollinear(c.inputs[0].vertices, open);
    if (open) {
        result.open.push_back(trimmed);
    } else {
        result.closed.push_back(trimmed);
    }
    return true;
}

// Runs the operation of the case.
bool RunOperation(const Case &c, Result &result, std::string &error) {
    const std::vector<std::string> tokens = Tokens(c.op);
    if (!tokens.empty()) {
        const std::string &name = tokens[0];
        if (name == "Clip") {
            return RunClip(c, tokens, result, error);
        }
        if (name == "Inflate") {
            return RunInflate(c, tokens, result, error);
        }
        if (name == "RectClip") {
            return RunRectClip(c, tokens, result, error);
        }
        if (name == "SimplifyPath") {
            return RunSimplifyPath(c, tokens, result, error);
        }
        if (name == "TrimCollinear") {
            return RunTrimCollinear(c, tokens, result, error);
        }
    }
    error = CaseError(c, "unknown operation '" + c.op + "'");
    return false;
}

void WritePaths(const c2::Paths64 &paths, bool closed) {
    for (std::size_t i = 0; i < paths.size(); ++i) {
        std::cout << "path " << paths[i].size() << " " << (closed ? 1 : 0) << "\n";
        for (std::size_t j = 0; j < paths[i].size(); ++j) {
            std::cout << paths[i][j].x << " " << paths[i][j].y << "\n";
        }
    }
}

// Prints the dump of the contract: the case and op lines, the out line, then the paths.
void WriteDump(const Case &c, const Result &result) {
    std::cout << "case " << c.name << "\n";
    std::cout << "op " << c.op << "\n";
    std::cout << "out " << (result.closed.size() + result.open.size()) << "\n";
    WritePaths(result.closed, true);
    WritePaths(result.open, false);
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: clipper2_dump <case file>\n";
        return 2;
    }

    Case c;
    std::string error;
    if (!ReadCase(argv[1], c, error)) {
        std::cerr << "clipper2_dump: " << error << "\n";
        return 1;
    }

    Result result;
    if (!RunOperation(c, result, error)) {
        std::cerr << "clipper2_dump: " << error << "\n";
        return 1;
    }

    WriteDump(c, result);
    std::cout.flush();
    return std::cout.good() ? 0 : 1;
}
