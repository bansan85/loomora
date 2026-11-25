// Pseudo-random numbers of the placement (spec 005, T011; research R4, rule 3): the SplitMix64 seeding
// and the xoshiro256** outputs against the reference values of core/tests/vectors-005.json, section
// "prng" (written by tools/gen_placement_vectors.py), read with RapidJSON; the uniform doubles are built
// from the top 53 bits of each output. The five seeds of the vectors are all checked.
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <rapidjson/document.h>

#include "placement/prng.hpp"

using loomora::placement::Prng;
using loomora::placement::splitmix64_next;

#ifndef VECTORS_005_JSON
#error "VECTORS_005_JSON must name core/tests/vectors-005.json (core/tests/CMakeLists.txt)"
#endif

namespace {

// The vectors file, parsed with full precision: the uniform values are doubles written in decimal.
void load_vectors(rapidjson::Document &doc) {
    std::ifstream file(VECTORS_005_JSON, std::ios::binary);
    REQUIRE(file.good());
    std::stringstream text;
    text << file.rdbuf();
    doc.Parse<rapidjson::kParseFullPrecisionFlag>(text.str().c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("prng"));
}

// A 64-bit value written as 16 lowercase hex digits.
std::uint64_t hex64(const rapidjson::Value &text) {
    REQUIRE(text.IsString());
    REQUIRE(text.GetStringLength() == 16);
    return std::strtoull(text.GetString(), nullptr, 16);
}

// 2^-53: an exact power of two, so u53 * 2^-53 is exact.
const double kTwoToMinus53 = 1.0 / 9007199254740992.0;

} // namespace

TEST_CASE("SplitMix64 gives the reference outputs of seed 0", "[placement][prng]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &want = doc["prng"]["splitmix64_seed0_outputs"];
    REQUIRE(want.Size() == 4);
    std::uint64_t state = 0;
    for (rapidjson::SizeType i = 0; i < want.Size(); ++i)
        REQUIRE(splitmix64_next(state) == hex64(want[i]));
}

TEST_CASE("the xoshiro256** state of each vector seed is four SplitMix64 outputs",
          "[placement][prng]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["prng"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << c << ", seed " << one["seed"].GetString());
        Prng prng(hex64(one["seed"]));
        const rapidjson::Value &state = one["state"];
        REQUIRE(state.Size() == 4);
        for (rapidjson::SizeType i = 0; i < 4; ++i)
            REQUIRE(prng.state()[i] == hex64(state[i]));
    }
}

TEST_CASE("xoshiro256** outputs of each vector seed equal the reference values",
          "[placement][prng]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["prng"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << c << ", seed " << one["seed"].GetString());
        Prng prng(hex64(one["seed"]));
        const rapidjson::Value &outputs = one["outputs"];
        REQUIRE(outputs.Size() == 8);
        for (rapidjson::SizeType i = 0; i < outputs.Size(); ++i) {
            INFO("output " << i);
            REQUIRE(prng.next_u64() == hex64(outputs[i]));
        }
    }
}

TEST_CASE("uniform doubles are the top 53 bits times 2^-53", "[placement][prng]") {
    rapidjson::Document doc;
    load_vectors(doc);
    const rapidjson::Value &cases = doc["prng"]["cases"];
    REQUIRE(cases.Size() == 5);
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &one = cases[c];
        INFO("case " << c << ", seed " << one["seed"].GetString());
        const std::uint64_t seed = hex64(one["seed"]);
        const rapidjson::Value &outputs = one["outputs"];
        const rapidjson::Value &u53 = one["u53"];
        const rapidjson::Value &uniform = one["uniform"];
        REQUIRE(u53.Size() == 8);
        REQUIRE(uniform.Size() == 8);
        Prng integers(seed);
        Prng doubles(seed);
        for (rapidjson::SizeType i = 0; i < 8; ++i) {
            INFO("output " << i);
            // The top 53 bits of the output are the reference integer.
            REQUIRE((hex64(outputs[i]) >> 11) == u53[i].GetUint64());
            REQUIRE(integers.next_u53() == u53[i].GetUint64());
            // The double is that integer times 2^-53, exact, and equals the reference decimal.
            const double exact = static_cast<double>(u53[i].GetUint64()) * kTwoToMinus53;
            REQUIRE(exact == uniform[i].GetDouble());
            REQUIRE(doubles.next_uniform() == uniform[i].GetDouble());
        }
    }
}
