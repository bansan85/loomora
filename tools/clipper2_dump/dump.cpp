// tools/clipper2_dump/dump.cpp
//
// Dumper of the Clipper2 acceptance corpus (specs/006-path-computation/contracts/
// clipper2-port-acceptance.md, sections "Corpus case file" and "Dump format").
// It reads one corpus case file, runs the operation of the case with the public Clipper2 API
// and prints the dump on stdout. The dump has no input block.
//
// This file is C++11 and uses only the public API of Clipper2 (clipper2/clipper.h): Clipper64,
// ClipperOffset, ClipType, FillRule, JoinType, EndType, Point64, Path64 and Paths64. It is built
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
// Operations (the whole text after "op " is copied to the dump, so the operation is compared
// as text by the checker):
//   BooleanOp <ClipType> <FillRule> <subjects>
//       ClipType: Intersection | Union | Difference | Xor
//       FillRule: EvenOdd | NonZero | Positive | Negative
//       subjects: how many of the input paths, counted from the first one, are subjects; the
//                 others are clips. Closed subjects go to AddSubject, open subjects to
//                 AddOpenSubject, clips to AddClip (an open clip is an error).
//       Output: the closed paths of Clipper64::Execute, then its open paths.
//   InflatePaths <JoinType> <EndType> <delta>
//       JoinType: Square | Bevel | Round | Miter
//       EndType: Polygon | Joined | Butt | Square | Round. Polygon needs closed input paths,
//                the other end types need open ones (an error otherwise).
//       delta: offset in micrometres (a decimal number). ClipperOffset with its default miter
//              limit (2.0) and arc tolerance (0.0), as InflatePaths of clipper.h.
//       Output: the closed paths of ClipperOffset::Execute, all with closed flag 1.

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

// Builds "file:line: reason" for the messages.
std::string Where(const std::string &file, std::size_t line, const std::string &reason) {
    std::ostringstream os;
    os << file << ":" << line << ": " << reason;
    return os.str();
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
    if (text == "Intersection") {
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

// BooleanOp <ClipType> <FillRule> <subjects>: Clipper64 on the input paths.
bool RunBooleanOp(const Case &c, const std::vector<std::string> &tokens, c2::Paths64 &closed,
                  c2::Paths64 &open, std::string &error) {
    c2::ClipType clip_type = c2::ClipType::Union;
    c2::FillRule fill_rule = c2::FillRule::NonZero;
    std::int64_t subjects = 0;
    const std::int64_t input_count = static_cast<std::int64_t>(c.inputs.size());
    if (tokens.size() != 4 || !ParseClipType(tokens[1], clip_type) ||
        !ParseFillRule(tokens[2], fill_rule) || !ParseInt64(tokens[3], subjects) || subjects < 0 ||
        subjects > input_count) {
        error = "case " + c.name + ": expected 'BooleanOp <ClipType> <FillRule> <subjects>'";
        return false;
    }

    c2::Paths64 closed_subjects;
    c2::Paths64 open_subjects;
    c2::Paths64 clips;
    for (std::size_t i = 0; i < c.inputs.size(); ++i) {
        const InputPath &path = c.inputs[i];
        if (static_cast<std::int64_t>(i) >= subjects) {
            if (!path.closed) {
                error = "case " + c.name + ": input path " + std::to_string(i + 1) +
                        " is open and cannot be a clip";
                return false;
            }
            clips.push_back(path.vertices);
        } else if (path.closed) {
            closed_subjects.push_back(path.vertices);
        } else {
            open_subjects.push_back(path.vertices);
        }
    }

    c2::Clipper64 clipper;
    clipper.AddSubject(closed_subjects);
    clipper.AddOpenSubject(open_subjects);
    clipper.AddClip(clips);
    if (!clipper.Execute(clip_type, fill_rule, closed, open)) {
        std::ostringstream os;
        os << "case " << c.name << ": Clipper2 failed with error code " << clipper.ErrorCode();
        error = os.str();
        return false;
    }
    return true;
}

// InflatePaths <JoinType> <EndType> <delta>: ClipperOffset on the input paths.
bool RunInflatePaths(const Case &c, const std::vector<std::string> &tokens, c2::Paths64 &closed,
                     std::string &error) {
    c2::JoinType join_type = c2::JoinType::Bevel;
    c2::EndType end_type = c2::EndType::Polygon;
    double delta = 0.0;
    if (tokens.size() != 4 || !ParseJoinType(tokens[1], join_type) ||
        !ParseEndType(tokens[2], end_type) || !ParseDouble(tokens[3], delta)) {
        error = "case " + c.name + ": expected 'InflatePaths <JoinType> <EndType> <delta>'";
        return false;
    }

    c2::Paths64 paths;
    for (std::size_t i = 0; i < c.inputs.size(); ++i) {
        const InputPath &path = c.inputs[i];
        if (path.closed != (end_type == c2::EndType::Polygon)) {
            error = "case " + c.name + ": input path " + std::to_string(i + 1) +
                    " has a closed flag that does not match the end type";
            return false;
        }
        paths.push_back(path.vertices);
    }

    c2::ClipperOffset offset;
    offset.AddPaths(paths, join_type, end_type);
    closed.clear();
    offset.Execute(delta, closed);
    if (offset.ErrorCode() != 0) {
        std::ostringstream os;
        os << "case " << c.name << ": ClipperOffset failed with error code " << offset.ErrorCode();
        error = os.str();
        return false;
    }
    return true;
}

// Runs the operation of the case; the paths of the result go to closed and open.
bool RunOperation(const Case &c, c2::Paths64 &closed, c2::Paths64 &open, std::string &error) {
    const std::vector<std::string> tokens = Tokens(c.op);
    if (!tokens.empty() && tokens[0] == "BooleanOp") {
        return RunBooleanOp(c, tokens, closed, open, error);
    }
    if (!tokens.empty() && tokens[0] == "InflatePaths") {
        open.clear();
        return RunInflatePaths(c, tokens, closed, error);
    }
    error = "case " + c.name + ": unknown operation '" + c.op + "'";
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
void WriteDump(const Case &c, const c2::Paths64 &closed, const c2::Paths64 &open) {
    std::cout << "case " << c.name << "\n";
    std::cout << "op " << c.op << "\n";
    std::cout << "out " << (closed.size() + open.size()) << "\n";
    WritePaths(closed, true);
    WritePaths(open, false);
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

    c2::Paths64 closed;
    c2::Paths64 open;
    if (!RunOperation(c, closed, open, error)) {
        std::cerr << "clipper2_dump: " << error << "\n";
        return 1;
    }

    WriteDump(c, closed, open);
    std::cout.flush();
    return std::cout.good() ? 0 : 1;
}
