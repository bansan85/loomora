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
    // layout); string_diameter_mm takes the value of the spool (the flag says so).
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
    REQUIRE(r.has_string_diameter == false);
    REQUIRE(r.contrast == 0.0);
    REQUIRE(r.resolution == lp::kStandard);
    REQUIRE(r.engine == lp::kEngineAuto);
    REQUIRE(r.strategy == lp::kSequential);
}

TEST_CASE("path request: the members of the table are read with their names", "[path]") {
    const std::string json = request("\"line_count\":500,\"max_length_m\":12.5,\"error_threshold_pct\":0,"
                                     "\"start_nail\":7,\"string_diameter_mm\":0.2,"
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

TEST_CASE("path request: the string member names a String, null or absent means none", "[path]") {
    // spec 014, contracts/c-api.md section 1: the member string replaces composition (research R4).
    SECTION("a String id is read") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse("{\"string\":2,\"spools\":[4]}", r, message) == 0);
        REQUIRE(r.has_string == true);
        REQUIRE(r.string_id == 2);
    }
    SECTION("null is no String") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"string\":null"), r, message) == 0);
        REQUIRE(r.has_string == false);
    }
    SECTION("absent is no String") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request_spools("[4]"), r, message) == 0);
        REQUIRE(r.has_string == false);
    }
    SECTION("a text is not a String id") {
        refused("{\"string\":\"two\",\"spools\":[4]}", "string");
    }
}

TEST_CASE("path request: with a String, the frame, layout, image and spools are optional",
          "[path]") {
    // The String gives them (contracts/c-api.md section 1): the parser keeps them absent, the
    // validation checks the members that are given.
    lp::Request r = {};
    std::string message;
    REQUIRE(parse("{\"string\":2}", r, message) == 0);
    CHECK(r.has_string == true);
    CHECK(r.has_frame == false);
    CHECK(r.has_layout == false);
    CHECK(r.has_image == false);
}

TEST_CASE("path request: the composition member is not read, so a request that names only it lacks "
          "its ids",
          "[path]") {
    // research R4: composition is no longer a member of the request. A request that only names it
    // has no frame, layout or image, which are refused as required (no compatibility code reads the
    // member).
    refused("{\"composition\":1,\"spools\":[4]}", "frame");
}

TEST_CASE("path request: mode vector is accepted and the engine gpu is refused", "[path]") {
    // spec 010, T036 (replaces "mode vector is refused" of spec 006): mode is "photo" (default) or "vector".
    // contracts/vector-run.md section 1 and data-model.md section 3: a vector request needs a vector fill_pattern, and
    // the engine gpu is refused with the code gpu_engine and the reason "vector runs on the CPU only"; the refusal is
    // the text {"status":"refused","code":...,"reason":...} of the message buffer.
    accepted(request("\"mode\":\"photo\""));
    SECTION("mode vector with a vector pattern is accepted and runs on the CPU") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"mode\":\"vector\",\"fill_pattern\":\"hatching\""), r, message) == 0);
        REQUIRE(r.engine == lp::kEngineCpu);
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"hatching\",\"engine\":\"cpu\""));
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"hatching\",\"engine\":\"auto\""));
    }
    SECTION("mode vector with the engine gpu is refused with the code gpu_engine") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"mode\":\"vector\",\"fill_pattern\":\"hatching\",\"engine\":\"gpu\""), r, message) ==
                LOOMORA_ERR_INVALID_ITEM);
        CHECK(message.find("\"status\":\"refused\"") != std::string::npos);
        CHECK(message.find("\"code\":\"gpu_engine\"") != std::string::npos);
        CHECK(message.find("\"reason\":\"vector runs on the CPU only\"") != std::string::npos);
    }
    SECTION("a mode that is neither photo nor vector is refused") {
        refused(request("\"mode\":\"sketch\""), "mode");
    }
}

namespace {

// The refusal of a vector request: LOOMORA_ERR_INVALID_ITEM and the text {"status":"refused","code":...,"reason":...}.
// Returns the message.
std::string vector_refusal(const std::string &extra, const char *code) {
    INFO(extra);
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request("\"mode\":\"vector\"," + extra), r, message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message.find("\"status\":\"refused\"") != std::string::npos);
    CHECK(message.find(std::string("\"code\":\"") + code + "\"") != std::string::npos);
    return message;
}

} // namespace

TEST_CASE("path request: the refusals of a vector request carry their code", "[path]") {
    // spec 010 T098 (coverage): data-model.md section 3, the checks of the request alone, before the project is read.
    // A request that cannot be run as a vector run is refused with the text of contracts/motif-layout.md section 3.
    SECTION("pattern_not_vector: fill_pattern none, or absent") {
        CHECK(vector_refusal("\"fill_pattern\":\"none\"", "pattern_not_vector").find("choose hatching, triangulation") !=
              std::string::npos);
        vector_refusal("\"engine\":\"cpu\"", "pattern_not_vector");
    }
    SECTION("unknown_token: a fill_pattern, a pairing and a cell shape outside their lists") {
        vector_refusal("\"fill_pattern\":\"spiral\"", "unknown_token");
        vector_refusal("\"fill_pattern\":\"triangulation\",\"pairing\":\"two_opt\"", "unknown_token");
        vector_refusal("\"fill_pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":\"hexagons\"}",
                       "unknown_token");
    }
    SECTION("parameter_out_of_range and too_many_decimals") {
        const std::string range =
            vector_refusal("\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":181,\"step_mm\":5}",
                           "parameter_out_of_range");
        CHECK(range.find("hatching.angle_deg (181 degree) is outside the range 0 to 180 degree") != std::string::npos);
        vector_refusal("\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":0.5}",
                       "parameter_out_of_range");
        vector_refusal("\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5.0005}",
                       "too_many_decimals");
    }
    SECTION("foreign_member: the object of another pattern, an unknown member, a pairing outside the graph patterns") {
        vector_refusal("\"fill_pattern\":\"hatching\",\"triangulation\":{\"spacing_mm\":10}", "foreign_member");
        vector_refusal("\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"colour\":1}", "foreign_member");
        vector_refusal("\"fill_pattern\":\"hatching\",\"pairing\":\"exact\"", "foreign_member");
        vector_refusal("\"fill_pattern\":\"eulerian_path\",\"eulerian_path\":{\"step_mm\":5}", "foreign_member");
    }
    SECTION("the four patterns and both pairings are accepted") {
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}"));
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10},"
                         "\"pairing\":\"exact\""));
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"polygonal_patterns\",\"pairing\":\"greedy_local\""));
        accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"eulerian_path\""));
    }
}

TEST_CASE("path request: a pattern object of another pattern is a foreign member",
          "[path][vector]") {
    // A request holds only the object of the pattern it uses (the UI sends that one). An object of
    // another pattern is refused, whatever its values, and the object of the chosen pattern is
    // accepted.
    vector_refusal("\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"
                   "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10}",
                   "foreign_member");
    vector_refusal("\"fill_pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10},"
                   "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10}",
                   "foreign_member");
    vector_refusal("\"fill_pattern\":\"polygonal_patterns\","
                   "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10},"
                   "\"hatching\":{\"angle_deg\":45,\"step_mm\":5}",
                   "foreign_member");
    accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"polygonal_patterns\","
                     "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10}"));
}

TEST_CASE("test_eulerian_path_member_is_refused", "[path][vector]") {
    // compute.json declares no object for eulerian_path, so the member is refused whatever it
    // holds.
    const std::string member =
        vector_refusal("\"fill_pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":5}",
                       "foreign_member");
    CHECK(member.find("eulerian_path is not a member of the request") != std::string::npos);
    vector_refusal("\"fill_pattern\":\"eulerian_path\",\"eulerian_path\":{}", "foreign_member");
    vector_refusal("\"fill_pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":0.5}",
                   "foreign_member");
    accepted(request("\"mode\":\"vector\",\"fill_pattern\":\"eulerian_path\""));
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

TEST_CASE("path request: a transparency member is not read and does not refuse", "[path]") {
    // The opacity of a job is the spool's, so the request has no transparency member. Like the other members outside
    // the table, it is not read: no value of it is refused, and the other members keep their values.
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request("\"transparency\":0,\"line_count\":500"), r, message) == 0);
    REQUIRE(r.line_count == 500);
    accepted(request("\"transparency\":1.5"));
    accepted(request("\"transparency\":\"opaque\""));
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

TEST_CASE("path request: engine gpu is accepted", "[path]") {
    // contracts/c-api-path-gpu.md, Request table: `engine` is `auto`, `cpu` or `gpu`. The parser reads "gpu" as the
    // GPU engine. The capability check is done by loomora_path_validate and loomora_path_job_create, not here.
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request("\"engine\":\"gpu\""), r, message) == 0);
    REQUIRE(r.engine == lp::kEngineGpu);
    accepted(request("\"engine\":\"auto\""));
    accepted(request("\"engine\":\"cpu\""));
}

TEST_CASE("path request: an engine other than auto, cpu or gpu is refused", "[path]") {
    // contracts/c-api-path-gpu.md, Request table: `engine` with another value is refused with the message
    // `engine: must be auto, cpu or gpu`.
    const std::string message = refused(request("\"engine\":\"other\""), "engine");
    REQUIRE(message == "engine: must be auto, cpu or gpu");
}

TEST_CASE("path request: gpu_adapter is hardware when absent", "[path]") {
    // contracts/c-api-path-gpu.md, Request table: `gpu_adapter` is optional, `hardware` (default) or
    // `software` (WARP, for tests).
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request_spools("[4]"), r, message) == 0);
    REQUIRE(r.gpu_adapter == lp::kGpuAdapterHardware);
}

TEST_CASE("path request: gpu_adapter is hardware or software", "[path]") {
    // contracts/c-api-path-gpu.md, Request table: `gpu_adapter` with another value is refused with the message
    // `gpu_adapter: must be hardware or software`.
    SECTION("hardware is accepted") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"gpu_adapter\":\"hardware\""), r, message) == 0);
        REQUIRE(r.gpu_adapter == lp::kGpuAdapterHardware);
    }
    SECTION("software is accepted") {
        lp::Request r = {};
        std::string message;
        REQUIRE(parse(request("\"gpu_adapter\":\"software\""), r, message) == 0);
        REQUIRE(r.gpu_adapter == lp::kGpuAdapterSoftware);
    }
    SECTION("another word is refused") {
        const std::string message = refused(request("\"gpu_adapter\":\"warp\""), "gpu_adapter");
        REQUIRE(message == "gpu_adapter: must be hardware or software");
    }
    SECTION("an empty text is refused") {
        refused(request("\"gpu_adapter\":\"\""), "gpu_adapter");
    }
    SECTION("a number is refused") {
        refused(request("\"gpu_adapter\":1"), "gpu_adapter");
    }
}

TEST_CASE("path request: strategy is sequential or interleaved, sequential when absent", "[path][spools]") {
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request("\"strategy\":\"interleaved\""), r, message) == 0);
    CHECK(r.strategy == lp::kInterleaved);
    REQUIRE(parse(request("\"strategy\":\"sequential\""), r, message) == 0);
    CHECK(r.strategy == lp::kSequential);
    REQUIRE(parse(request_spools("[4]"), r, message) == 0);
    CHECK(r.strategy == lp::kSequential);
    refused(request("\"strategy\":\"random\""), "strategy");
}

TEST_CASE("path request: spools takes one or more distinct ids, in the order given", "[path][spools]") {
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request_spools("[4]"), r, message) == 0);
    REQUIRE(r.spools.size() == 1);
    CHECK(r.spools[0] == 4);
    CHECK(r.spool == 4);

    REQUIRE(parse(request_spools("[4,5]"), r, message) == 0);
    REQUIRE(r.spools.size() == 2);
    CHECK(r.spools[0] == 4);
    CHECK(r.spools[1] == 5);
    CHECK(r.spool == 4);

    REQUIRE(parse(request_spools("[7,4,5]"), r, message) == 0);
    REQUIRE(r.spools.size() == 3);
    CHECK(r.spools[0] == 7);
    CHECK(r.spools[1] == 4);
    CHECK(r.spools[2] == 5);
    CHECK(r.spool == 7);
}

TEST_CASE("path request: zero spools is refused with the reason Select at least one spool", "[path][spools]") {
    const std::string message = refused(request_spools("[]"), "spools");
    CHECK(message == "spools: Select at least one spool.");
    refused(request_spools("4"), "spools");
}

TEST_CASE("path request: a spool listed twice is refused", "[path][spools]") {
    refused(request_spools("[4,4]"), "spools");
    refused(request_spools("[4,5,4]"), "spools");
}

TEST_CASE("path request: several spools run on the CPU: auto takes it, gpu is refused", "[path][spools]") {
    lp::Request r = {};
    std::string message;
    REQUIRE(parse(request_spools("[4,5]"), r, message) == 0);
    CHECK(r.engine == lp::kEngineCpu);
    refused("{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":[4,5],\"engine\":\"gpu\"}", "engine");
}

TEST_CASE("path request: a vector run takes one spool", "[path][spools][vector]") {
    refused("{\"frame\":1,\"layout\":2,\"image\":3,\"spools\":[4,5],\"mode\":\"vector\",\"fill_pattern\":\"hatching\"}",
            "spools");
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
