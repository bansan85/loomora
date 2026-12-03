// The computation request of the path computation (spec 006, T035): the member names, the defaults and the
// refusals of the request table of data-model.md. Each refusal quotes the Rule column (or the Type or Default
// column, when the table states the rule there) verbatim, in the comment of its test. A refused request returns
// LOOMORA_ERR_INVALID_ITEM and "<field>: <message>" in the message buffer.
//
// The rules that need the project (existence of the frame, layout, image and spool; the frame kind; the layout
// nail count and membership; the target; the start nail against the layout) are checked by loomora_path_validate
// against the project, not by parse_request, so they are not in this file.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

#include "../../include/loomora.h"
#include "path/request.hpp"

namespace lp = loomora::path;

namespace {

// A request with the four required members (frame 1, layout 2, image 3, spool 4) and the members of `extra`.
std::string request(const std::string &extra) {
    return "{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":[4]," + extra + "}";
}

// A request with the three ids and the "spools" member as given (for the spools rules).
std::string request_spools(const std::string &spools) {
    return "{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":" + spools + "}";
}

// Parses `json`: returns the code, and the message of the buffer in `message`.
std::int32_t parse(const std::string &json, lp::Request &out, std::string &message) {
    char buffer[256];
    buffer[0] = '\0';
    const std::int32_t code = lp::parse_request(json.data(), json.size(), &out, buffer, sizeof buffer);
    message = buffer;
    return code;
}

// The request is refused with LOOMORA_ERR_INVALID_ITEM, and the message starts with "<field>: ". Returns the message.
std::string refused(const std::string &json, const char *field) {
    INFO(json);
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(json, out, message) == LOOMORA_ERR_INVALID_ITEM);
    const std::string prefix = std::string(field) + ": ";
    REQUIRE(message.compare(0, prefix.size(), prefix) == 0);
    return message;
}

void accepted(const std::string &json) {
    INFO(json);
    lp::Request out = {};
    std::string message;
    REQUIRE(parse(json, out, message) == 0);
}

} // namespace

TEST_CASE("path request: the members that are absent take their defaults", "[path]") {
    // data-model.md, request table, Default column: line_count 3000, max_length_m 300, error_threshold_pct 1,
    // contrast 0, resolution standard, engine auto, strategy sequential; start_nail null (the first nail of the
    // layout); transparency and string_diameter_mm take the values of the spool (the flags say so).
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request_spools("[4]"), r, message) == 0);
    REQUIRE(r.frame == 1);
    REQUIRE(r.layout == 2);
    REQUIRE(r.image == 3);
    REQUIRE(r.spool == 4);
    REQUIRE(r.has_start_nail == false);
    REQUIRE(r.line_count == 3000);
    REQUIRE(r.max_length_m == 300.0);
    REQUIRE(r.error_threshold_pct == 1.0);
    REQUIRE(r.has_transparency == false);
    REQUIRE(r.has_string_diameter == false);
    REQUIRE(r.contrast == 0.0);
    REQUIRE(r.resolution == lp::kStandard);
    REQUIRE(r.engine == lp::kEngineAuto);
    REQUIRE(r.strategy == lp::kSequential);
}

TEST_CASE("path request: the members of the table are read with their names", "[path]") {
    const std::string json = request("\"line_count\":500,\"max_length_m\":12.5,\"error_threshold_pct\":0,"
                                     "\"start_nail\":7,\"transparency\":0.25,\"string_diameter_mm\":0.2,"
                                     "\"contrast\":-30,\"resolution\":\"high_quality\",\"engine\":\"cpu\","
                                     "\"strategy\":\"sequential\",\"mode\":\"photo\",\"algorithm\":\"greedy\"");
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(json, r, message) == 0);
    REQUIRE(r.line_count == 500);
    REQUIRE(r.max_length_m == 12.5);
    REQUIRE(r.error_threshold_pct == 0.0);
    REQUIRE(r.has_start_nail == true);
    REQUIRE(r.start_nail == 7);
    REQUIRE(r.has_transparency == true);
    REQUIRE(r.transparency == 0.25);
    REQUIRE(r.has_string_diameter == true);
    REQUIRE(r.string_diameter_mm == 0.2);
    REQUIRE(r.contrast == -30.0);
    REQUIRE(r.resolution == lp::kHighQuality);
    REQUIRE(r.engine == lp::kEngineCpu);
    REQUIRE(r.strategy == lp::kSequential);
}

TEST_CASE("path request: members outside the table are not read and do not refuse", "[path]") {
    // data-model.md: "This feature reads the members of the table below and no others: fill_pattern, seed,
    // compare_strategies, hatching, polygonal_patterns, least_squares and metaheuristic are stored as the page sets
    // them and not read here", and nail_count is not stored. A line count given as "lines" is not the member
    // line_count, so the default applies.
    const std::string json = request("\"lines\":7,\"nail_count\":200,\"fill_pattern\":\"hatching\",\"seed\":42,"
                                     "\"compare_strategies\":false,"
                                     "\"least_squares\":{\"regularisation_lambda\":0.1,\"non_negative\":false}");
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(json, r, message) == 0);
    REQUIRE(r.line_count == 3000);
}

TEST_CASE("path request: the required ids are refused when absent", "[path]") {
    // data-model.md, request table, Default column: "required" for frame, layout, image and spools.
    SECTION("frame") {
        refused("{\"layout\":2,\"image\":3,\"spools\":[4]}", "frame");
    }
    SECTION("layout") {
        refused("{\"frame\":1,\"image\":3,\"spools\":[4]}", "layout");
    }
    SECTION("image") {
        refused("{\"frame\":1,\"layout\":2,\"spools\":[4]}", "image");
    }
}

TEST_CASE("path request: mode vector is refused", "[path]") {
    // data-model.md, request table, field mode: Default "photo", Rule "`vector` refused: field `mode`".
    refused(request("\"mode\":\"vector\""), "mode");
    accepted(request("\"mode\":\"photo\""));
}

TEST_CASE("path request: algorithms other than greedy are refused", "[path]") {
    // data-model.md, request table, field algorithm: Default "greedy", Rule "`least_squares`, `metaheuristic`
    // refused: field `algorithm`".
    refused(request("\"algorithm\":\"least_squares\""), "algorithm");
    refused(request("\"algorithm\":\"metaheuristic\""), "algorithm");
    accepted(request("\"algorithm\":\"greedy\""));
}

TEST_CASE("path request: line_count is an integer from 1 to 100000", "[path]") {
    // data-model.md, request table, field line_count: Type "integer", Default 3000, Rule "1 to 100,000".
    SECTION("0 is refused") {
        refused(request("\"line_count\":0"), "line_count");
    }
    SECTION("100001 is refused, and the message states the range") {
        const std::string message = refused(request("\"line_count\":100001"), "line_count");
        REQUIRE(message.find("100000") != std::string::npos);
    }
    SECTION("a fraction is refused, the type is integer") {
        refused(request("\"line_count\":2.5"), "line_count");
    }
    SECTION("a negative value is refused") {
        refused(request("\"line_count\":-1"), "line_count");
    }
    SECTION("1 and 100000 are accepted") {
        accepted(request("\"line_count\":1"));
        accepted(request("\"line_count\":100000"));
    }
}

TEST_CASE("path request: max_length_m is above 0 and at most 100000", "[path]") {
    // data-model.md, request table, field max_length_m: Default 300, Rule "greater than 0 and at most 100,000; ...".
    refused(request("\"max_length_m\":0"), "max_length_m");
    refused(request("\"max_length_m\":-5"), "max_length_m");
    refused(request("\"max_length_m\":100000.5"), "max_length_m");
    accepted(request("\"max_length_m\":0.001"));
    accepted(request("\"max_length_m\":100000"));
}

TEST_CASE("path request: error_threshold_pct is from 0 to 100", "[path]") {
    // data-model.md, request table, field error_threshold_pct: Default 1, Rule "0 to 100".
    refused(request("\"error_threshold_pct\":-0.5"), "error_threshold_pct");
    refused(request("\"error_threshold_pct\":100.5"), "error_threshold_pct");
    accepted(request("\"error_threshold_pct\":0"));
    accepted(request("\"error_threshold_pct\":100"));
}

TEST_CASE("path request: transparency is from 0.001 to 1", "[path]") {
    // ADR 0039: the transparency of a string layer is from 0.001 to 1 (the layer model needs the lower bound). The
    // default, the spool opacity, is not range-checked. The refusal states the range.
    refused(request("\"transparency\":0"), "transparency");
    refused(request("\"transparency\":0.0005"), "transparency");
    refused(request("\"transparency\":1.5"), "transparency");
    CHECK(refused(request("\"transparency\":0.0005"), "transparency").find("from 0.001 to 1") != std::string::npos);
    accepted(request("\"transparency\":0.001"));
    accepted(request("\"transparency\":1"));
    accepted(request("\"transparency\":0.25"));
}

TEST_CASE("path request: string_diameter_mm is above 0 and at most 100", "[path]") {
    // data-model.md, request table, field string_diameter_mm: Default "spool diameter_mm", Rule "greater than 0 and
    // at most 100 (`compute.schema.json`)".
    refused(request("\"string_diameter_mm\":0"), "string_diameter_mm");
    refused(request("\"string_diameter_mm\":100.5"), "string_diameter_mm");
    accepted(request("\"string_diameter_mm\":100"));
}

TEST_CASE("path request: contrast is from -100 to 100", "[path]") {
    // data-model.md, request table, field contrast: Default 0, Rule "-100 to 100 (ADR 0025); ...".
    refused(request("\"contrast\":-100.5"), "contrast");
    refused(request("\"contrast\":100.5"), "contrast");
    accepted(request("\"contrast\":-100"));
    accepted(request("\"contrast\":100"));
}

TEST_CASE("path request: resolution is standard, high_quality or low_memory", "[path]") {
    // data-model.md, request table, field resolution: Type "`standard`, `high_quality`, `low_memory`", Default
    // "standard". The three values are the only ones; any other value is refused with the field resolution (FR-011).
    refused(request("\"resolution\":\"ultra\""), "resolution");
    accepted(request("\"resolution\":\"standard\""));
    accepted(request("\"resolution\":\"high_quality\""));
    accepted(request("\"resolution\":\"low_memory\""));
}

TEST_CASE("path request: engine gpu is refused", "[path]") {
    // data-model.md, request table, field engine: Type "`auto`, `cpu`, `gpu`", Default "auto", Rule "`gpu` refused:
    // field `engine`".
    refused(request("\"engine\":\"gpu\""), "engine");
    accepted(request("\"engine\":\"auto\""));
    accepted(request("\"engine\":\"cpu\""));
}

TEST_CASE("path request: strategy interleaved is refused", "[path]") {
    // data-model.md, request table, field strategy: Default "sequential", Rule "`interleaved` refused: field
    // `strategy`".
    refused(request("\"strategy\":\"interleaved\""), "strategy");
    accepted(request("\"strategy\":\"sequential\""));
}

TEST_CASE("path request: spools is an array of exactly one id", "[path]") {
    // data-model.md, request table, field spools: Type "array of one id", Rule "exactly one id, and it exists (...
    // none or several is refused with the field `spools`, research D15)". The existence is checked by the project.
    refused(request_spools("[]"), "spools");
    refused(request_spools("[4,5]"), "spools");
    refused(request_spools("4"), "spools");
    accepted(request_spools("[4]"));
}

TEST_CASE("path request: start_nail is a nail id or null", "[path]") {
    // data-model.md, request table, field start_nail: Type "nail id or `null`", Default "`null` = first nail of the
    // layout", Rule "stored as a number in `compute.json`; checked against the chosen layout when a computation starts
    // (field `start_nail`), never pruned on save". The layout check is done by the project, not here.
    SECTION("a text is not a nail id") {
        refused(request("\"start_nail\":\"3\""), "start_nail");
    }
    SECTION("null is the first nail of the layout") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"start_nail\":null"), r, message) == 0);
        REQUIRE(r.has_start_nail == false);
    }
    SECTION("a nail id is read") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"start_nail\":7"), r, message) == 0);
        REQUIRE(r.has_start_nail == true);
        REQUIRE(r.start_nail == 7);
    }
}

// A fuzzer find (T077): a text cut in the middle of its JSON was refused by a throw made inside a catch handler, which
// crashed the clang AddressSanitizer build on Windows. The bytes are the 140-byte crash input, unterminated.
TEST_CASE("path request: a truncated JSON text is refused without a crash", "[path]") {
    SECTION("the crash input of the fuzzer: an unterminated text") {
        refused("{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":[4],\"mode\":\"photo\",\"algorithm\":\"greedyential\","
                "\"engine\":\"auto\",\"line_count\":200,\"max_length_m\":300,\"",
                "request");
    }
    SECTION("a member of the wrong type is refused without a crash") {
        refused("{\"frame\":\"1\",\"layout\":2,\"image\":3,\"spools\":[4]}", "frame");
    }
}
