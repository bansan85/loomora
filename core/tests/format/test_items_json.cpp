// loomora_editor_items_json (spec 004, T014): every item of a kind as one JSON array in display order,
// equal to the per-item loomora_project_item_json results of the saved project; the variable-size result
// convention (the length needed, bytes written only when the capacity is enough); an editor that was
// opened from a file (items kept as their old bytes). Everything goes through the public C API.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"
#include "fs_test_util.hpp"

using basic_project::Bytes;

namespace {

const int32_t kKinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE, LOOMORA_KIND_SPOOL,
                           LOOMORA_KIND_RESULT};

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

// The saved archive of an editor, opened with the reader.
struct Saved {
    Bytes bytes;
    loomora_project *p;
    Saved(loomora_editor *e) : p(nullptr) {
        REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &bytes, nullptr) == 0);
        REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) == 0);
    }
    ~Saved() { loomora_project_close(p); }
    std::vector<std::uint32_t> ids(int32_t kind) const {
        const int64_t n = loomora_project_ids(p, kind, nullptr, 0);
        REQUIRE(n >= 0);
        std::vector<std::uint32_t> v(static_cast<std::size_t>(n) + 1);
        REQUIRE(loomora_project_ids(p, kind, &v[0], static_cast<std::size_t>(n)) == n);
        v.resize(static_cast<std::size_t>(n));
        return v;
    }
    std::string json(int32_t kind, std::uint32_t id) const {
        const int64_t n = loomora_project_item_json(p, kind, id, nullptr, 0);
        REQUIRE(n >= 0);
        std::string s(static_cast<std::size_t>(n), '\0');
        REQUIRE(loomora_project_item_json(p, kind, id, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
        return s;
    }
    // The array the per-item results make, in the display order of the reader.
    std::string array(int32_t kind) const {
        const std::vector<std::uint32_t> v = ids(kind);
        std::string out = "[";
        for (std::size_t i = 0; i < v.size(); ++i)
            out += (i == 0 ? "" : ",") + json(kind, v[i]);
        return out + "]";
    }
};

std::string items_json(const loomora_editor *e, int32_t kind) {
    const int64_t n = loomora_editor_items_json(e, kind, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_editor_items_json(e, kind, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

// Reverses the display order of every kind that has more than one item.
void reverse_orders(loomora_editor *e) {
    Saved s(e);
    for (int k = 0; k < 5; ++k) {
        std::vector<std::uint32_t> v = s.ids(kKinds[k]);
        std::reverse(v.begin(), v.end());
        REQUIRE(loomora_editor_set_order(e, kKinds[k], v.empty() ? nullptr : &v[0], v.size()) == 0);
    }
}

} // namespace

TEST_CASE("items_json: every kind is the array of the per-item JSON, in creation order", "[format][editor][items_json]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    Saved s(e);
    for (int k = 0; k < 5; ++k) {
        INFO("kind " << kKinds[k]);
        REQUIRE(s.ids(kKinds[k]).size() > 1);
        CHECK(items_json(e, kKinds[k]) == s.array(kKinds[k]));
    }
    loomora_editor_close(e);
}

TEST_CASE("items_json: the array follows the display order set with set_order", "[format][editor][items_json]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string before = items_json(e, LOOMORA_KIND_FRAME);
    reverse_orders(e);
    CHECK(items_json(e, LOOMORA_KIND_FRAME) != before);
    Saved s(e);
    for (int k = 0; k < 5; ++k) {
        INFO("kind " << kKinds[k]);
        CHECK(items_json(e, kKinds[k]) == s.array(kKinds[k]));
    }
    loomora_editor_close(e);
}

TEST_CASE("items_json: an editor opened from a file returns its kept items", "[format][editor][items_json]") {
    fstest::ScratchDir dir("items-json");
    const std::string path = dir.file("a.loomora");
    {
        loomora_editor *e = nullptr;
        REQUIRE(multi_project::build_small(&e, nullptr) == 0);
        reverse_orders(e);
        REQUIRE(loomora_editor_save_path(e, path.c_str(), basic_project::kModifiedAt, 0, nullptr, nullptr, nullptr) == 0);
        loomora_editor_close(e);
    }
    loomora_editor *e = nullptr;
    REQUIRE(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, nullptr) == 0);
    // one spool replaced (confirmed: its results go; staged JSON that replaces the old bytes), the others kept
    {
        loomora_project *p = nullptr;
        REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, nullptr) == 0);
        const int64_t n = loomora_project_ids(p, LOOMORA_KIND_SPOOL, nullptr, 0);
        REQUIRE(n > 0);
        std::vector<std::uint32_t> v(static_cast<std::size_t>(n));
        REQUIRE(loomora_project_ids(p, LOOMORA_KIND_SPOOL, &v[0], v.size()) == n);
        loomora_project_close(p);
        const char *json = "{\"name\":\"Renamed\",\"color\":\"#123456\",\"opacity\":1,\"diameter_mm\":0.3,"
                           "\"available_length_mm\":200000,\"material\":\"cotton\",\"domain\":\"exterior\"}";
        REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_SPOOL, v[0], json, 1) == 0);
    }
    Saved s(e);
    for (int k = 0; k < 5; ++k) {
        INFO("kind " << kKinds[k]);
        CHECK(items_json(e, kKinds[k]) == s.array(kKinds[k]));
    }
    loomora_editor_close(e);
}

TEST_CASE("items_json: a kind without item is an empty array", "[format][editor][items_json]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    for (int k = 0; k < 5; ++k)
        CHECK(items_json(e, kKinds[k]) == "[]");
    loomora_editor_close(e);
}

TEST_CASE("items_json: a capacity too small returns the length needed and writes nothing",
          "[format][editor][items_json]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    for (int k = 0; k < 5; ++k) {
        INFO("kind " << kKinds[k]);
        const std::string expected = items_json(e, kKinds[k]);
        const int64_t need = static_cast<int64_t>(expected.size());
        REQUIRE(need > 2);
        std::vector<std::uint8_t> buf(expected.size() + 8, 0xAA);
        CHECK(loomora_editor_items_json(e, kKinds[k], nullptr, 0) == need);
        CHECK(loomora_editor_items_json(e, kKinds[k], &buf[0], 1) == need);
        CHECK(loomora_editor_items_json(e, kKinds[k], &buf[0], expected.size() - 1) == need);
        CHECK(std::count(buf.begin(), buf.end(), static_cast<std::uint8_t>(0xAA)) == static_cast<std::ptrdiff_t>(buf.size()));
        // exactly enough: written, with no NUL and nothing after it
        CHECK(loomora_editor_items_json(e, kKinds[k], &buf[0], expected.size()) == need);
        CHECK(std::string(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(expected.size())) == expected);
        CHECK(buf[expected.size()] == 0xAA);
    }
    loomora_editor_close(e);
}

TEST_CASE("items_json: invalid arguments", "[format][editor][items_json]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    std::uint8_t byte = 0;
    CHECK(loomora_editor_items_json(nullptr, LOOMORA_KIND_FRAME, &byte, 1) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_items_json(e, LOOMORA_KIND_FRAME, nullptr, 100000) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_items_json(e, 0, &byte, 1) == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_editor_items_json(e, 6, &byte, 1) == LOOMORA_ERR_NOT_FOUND);
    loomora_editor_close(e);
}
