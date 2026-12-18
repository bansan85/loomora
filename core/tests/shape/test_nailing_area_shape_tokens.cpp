// The eleven nailing area shape tokens (spec 012, FR-009, research R1): each token of the "shape"
// member is kept in the outline parameters of a frame through a save and a reopen of the project,
// and each one resolves to an outline through loomora_shape_resolve. The shape params are written
// by loomora_shape_frame_json and read back from the item JSON of the saved file. Through the
// public C API only. Tagged [shape][nailing-area].
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

namespace {

const char *const kTokens[11] = {"circle",   "ellipse",    "rectangle", "square", "regular_polygon", "heart",
                                 "drop",     "star",       "clover",    "crescent", "free"};

// The parameters of a token of the default 200 mm size. A free silhouette takes its own polyline.
std::string params_of(const std::string &token) {
    if (token == "free")
        return "{\"shape\":\"free\",\"polyline\":[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]}";
    return "{\"shape\":\"" + token + "\",\"width_mm\":200,\"height_mm\":200}";
}

// The frame JSON of the parameters (loomora_shape_frame_json, variable size).
std::string frame_json_of(const std::string &params) {
    const int64_t n = loomora_shape_frame_json(params.c_str(), NULL, 0);
    REQUIRE(n > 0);
    std::string json(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_shape_frame_json(params.c_str(), reinterpret_cast<uint8_t *>(&json[0]), json.size()) == n);
    return json;
}

// The resolved outline of the parameters: the x, y pairs in mm.
std::vector<double> resolve(const std::string &params) {
    size_t count = 0;
    int32_t rc = loomora_shape_resolve(params.c_str(), NULL, 0, &count);
    REQUIRE(rc == LOOMORA_ERR_CAPACITY);
    std::vector<double> xy(2 * count, 0.0);
    REQUIRE(loomora_shape_resolve(params.c_str(), &xy[0], count, &count) == 0);
    xy.resize(2 * count);
    return xy;
}

int32_t collect(void *user, const uint8_t *data, std::size_t len) {
    std::vector<uint8_t> *bytes = static_cast<std::vector<uint8_t> *>(user);
    bytes->insert(bytes->end(), data, data + len);
    return 0;
}

// The per-item JSON of a frame of a project (variable size).
std::string frame_text(const loomora_project *p, uint32_t id) {
    const int64_t n = loomora_project_item_json(p, LOOMORA_KIND_FRAME, id, NULL, 0);
    REQUIRE(n > 0);
    std::string text(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_project_item_json(p, LOOMORA_KIND_FRAME, id, reinterpret_cast<uint8_t *>(&text[0]), text.size()) ==
            n);
    return text;
}

// The JSON text of one member of a parsed object.
std::string text_of(const rapidjson::Value &value) {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
    return std::string(buffer.GetString(), buffer.GetSize());
}

} // namespace

TEST_CASE("test_nailing_area_shape_tokens_survive_a_save_and_a_reopen", "[shape][nailing-area]") {
    loomora_editor *e = NULL;
    REQUIRE(basic_project::create(&e) == 0);
    std::vector<uint32_t> ids;
    for (std::size_t k = 0; k < 11; ++k) {
        INFO("token " << kTokens[k]);
        uint32_t id = 0;
        REQUIRE(loomora_editor_add_frame(e, frame_json_of(params_of(kTokens[k])).c_str(), &id) == 0);
        ids.push_back(id);
    }
    std::vector<uint8_t> bytes;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &bytes, NULL) == 0);
    loomora_editor_close(e);

    loomora_project *p = NULL;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), NULL, NULL, &p, NULL) == 0);
    for (std::size_t k = 0; k < 11; ++k) {
        INFO("token " << kTokens[k]);
        rapidjson::Document d;
        d.Parse<rapidjson::kParseFullPrecisionFlag>(frame_text(p, ids[k]).c_str());
        REQUIRE(!d.HasParseError());
        REQUIRE(d.HasMember("outline"));
        const rapidjson::Value &params = d["outline"]["params"];
        REQUIRE(params.HasMember("shape"));
        CHECK(std::string(params["shape"].GetString()) == kTokens[k]);

        // The stored parameters resolve to the same outline as the ones that were written.
        const std::vector<double> written = resolve(params_of(kTokens[k]));
        const std::vector<double> read = resolve(text_of(params));
        REQUIRE(read.size() == written.size());
        for (std::size_t i = 0; i < read.size(); ++i)
            CHECK(read[i] == Approx(written[i]).margin(1e-6));
    }
    loomora_project_close(p);
}

TEST_CASE("test_nailing_area_shape_tokens_each_resolve_to_an_outline", "[shape][nailing-area]") {
    for (std::size_t k = 0; k < 11; ++k) {
        INFO("token " << kTokens[k]);
        const std::vector<double> xy = resolve(params_of(kTokens[k]));
        CHECK(xy.size() >= 6); // at least three points
        for (std::size_t i = 0; i < xy.size(); ++i)
            CHECK(std::isfinite(xy[i]));
    }
}
