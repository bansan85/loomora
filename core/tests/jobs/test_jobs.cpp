// loomora_editor_set_extension (spec 004, T013): the extension entry x-loomora/jobs.json that stores the
// compute parameters. Set, replace and remove; names that are not x-<namespace>/<path> refused with
// LOOMORA_ERR_INVALID; the entry survives a save, a reopen for edit and a save again; dropped from a light
// export and kept by a full one; setting it removes no result. Everything goes through the public C API.
// The loomora_jobs_validate cases (dangling ids, out-of-range numbers) belong to T016, not to this file.
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"
#include "../format/fs_test_util.hpp"

using basic_project::Bytes;

namespace {

const char kName[] = "x-loomora/jobs.json";
const char kJobs1[] = "{\"version\":1,\"jobs\":[]}";
const char kJobs2[] = "{\"version\":1,\"jobs\":[{\"name\":\"a\"}],\"extra\":true}";

const int32_t kKinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE, LOOMORA_KIND_SPOOL,
                           LOOMORA_KIND_RESULT};

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

const std::uint8_t *u8(const char *s) { return reinterpret_cast<const std::uint8_t *>(s); }

int32_t set(loomora_editor *e, const char *name, const char *text) {
    return loomora_editor_set_extension(e, name, text == nullptr ? nullptr : u8(text),
                                        text == nullptr ? 0 : std::strlen(text));
}

// An archive opened with the reader.
struct Opened {
    Bytes bytes;
    loomora_project *p;
    explicit Opened(const Bytes &b) : bytes(b), p(nullptr) {
        REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) == 0);
    }
    ~Opened() { loomora_project_close(p); }
    bool has(const char *entry) const { return loomora_project_entry_size(p, entry) >= 0; }
    std::string text(const char *entry) const {
        const int64_t n = loomora_project_entry_size(p, entry);
        REQUIRE(n >= 0);
        std::string s(static_cast<std::size_t>(n), '\0');
        if (n > 0)
            REQUIRE(loomora_project_read_entry(p, entry, 0, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
        return s;
    }
    std::vector<std::uint32_t> ids(int32_t kind) const {
        const int64_t n = loomora_project_ids(p, kind, nullptr, 0);
        REQUIRE(n >= 0);
        std::vector<std::uint32_t> v(static_cast<std::size_t>(n) + 1);
        REQUIRE(loomora_project_ids(p, kind, &v[0], static_cast<std::size_t>(n)) == n);
        v.resize(static_cast<std::size_t>(n));
        return v;
    }
};

Bytes save_memory(loomora_editor *e) {
    Bytes out;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, nullptr) == 0);
    return out;
}

Bytes export_memory(const loomora_project *p, int32_t profile) {
    Bytes out;
    REQUIRE(loomora_project_export_stream(p, profile, nullptr, 0, basic_project::kModifiedAt, 0, collect, &out,
                                          nullptr) == 0);
    return out;
}

// Every (kind, id) of the editor's saved state, then what removing each item would remove.
std::string state_of(loomora_editor *e) {
    const Opened s(save_memory(e));
    std::string out;
    for (int k = 0; k < 5; ++k) {
        const std::vector<std::uint32_t> ids = s.ids(kKinds[k]);
        out += "k" + std::to_string(kKinds[k]) + ":" + std::to_string(ids.size()) + ";";
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const int64_t n = loomora_editor_dependents(e, kKinds[k], ids[i], LOOMORA_OP_REMOVE, nullptr, 0);
            REQUIRE(n >= 0);
            std::vector<std::uint32_t> flat(static_cast<std::size_t>(2 * n) + 2);
            REQUIRE(loomora_editor_dependents(e, kKinds[k], ids[i], LOOMORA_OP_REMOVE, &flat[0],
                                              static_cast<std::size_t>(n)) == n);
            out += std::to_string(ids[i]) + "->";
            for (int64_t j = 0; j < 2 * n; ++j)
                out += std::to_string(flat[static_cast<std::size_t>(j)]) + ",";
            out += ";";
        }
    }
    return out;
}

} // namespace

TEST_CASE("jobs: set, replace and remove the x-loomora/jobs.json entry", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kName));
    }
    REQUIRE(set(e, kName, kJobs1) == 0);
    {
        const Opened s(save_memory(e));
        REQUIRE(s.has(kName));
        CHECK(s.text(kName) == kJobs1);
    }
    REQUIRE(set(e, kName, kJobs2) == 0); // replace
    {
        const Opened s(save_memory(e));
        CHECK(s.text(kName) == kJobs2);
    }
    REQUIRE(set(e, kName, nullptr) == 0); // remove
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kName));
    }
    CHECK(set(e, kName, nullptr) == 0); // removing an absent entry is not an error
    loomora_editor_close(e);
}

TEST_CASE("jobs: a name that is not x-<namespace>/<path> is refused", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const char *const bad[] = {"jobs.json",      "loomora/jobs.json",    "y-loomora/jobs.json",  "x-",
                               "x-loomora",      "x-loomora/",           "x-/jobs.json",         "/x-loomora/jobs.json",
                               "x-loomora/../a", "x-loomora\\a.json",    "manifest.json",        "frames/1/frame.json"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("name " << bad[i]);
        CHECK(set(e, bad[i], kJobs1) == LOOMORA_ERR_INVALID);
        CHECK(set(e, bad[i], nullptr) == LOOMORA_ERR_INVALID);
    }
    CHECK(loomora_editor_set_extension(e, nullptr, u8(kJobs1), std::strlen(kJobs1)) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_set_extension(nullptr, kName, u8(kJobs1), std::strlen(kJobs1)) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_set_extension(e, kName, nullptr, 3) == LOOMORA_ERR_INVALID);
    {
        const Opened s(save_memory(e)); // nothing was staged by the refused calls
        CHECK_FALSE(s.has(kName));
    }
    loomora_editor_close(e);
}

TEST_CASE("jobs: the entry survives a save, a reopen for edit and a second save", "[jobs]") {
    fstest::ScratchDir dir("jobs");
    const std::string path = dir.file("a.loomora");
    const std::string path2 = dir.file("b.loomora");
    {
        loomora_editor *e = nullptr;
        REQUIRE(multi_project::build_small(&e, nullptr) == 0);
        REQUIRE(set(e, kName, kJobs1) == 0);
        REQUIRE(loomora_editor_save_path(e, path.c_str(), basic_project::kModifiedAt, 0, nullptr, nullptr, nullptr) == 0);
        loomora_editor_close(e);
    }
    {
        loomora_project *p = nullptr;
        REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, nullptr) == 0);
        const int64_t n = loomora_project_entry_size(p, kName);
        REQUIRE(n == static_cast<int64_t>(std::strlen(kJobs1)));
        std::string s(static_cast<std::size_t>(n), '\0');
        REQUIRE(loomora_project_read_entry(p, kName, 0, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
        CHECK(s == kJobs1);
        loomora_project_close(p);
    }
    loomora_editor *e = nullptr;
    REQUIRE(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, nullptr) == 0);
    {
        const Opened s(save_memory(e)); // kept and copied on rewrite
        REQUIRE(s.has(kName));
        CHECK(s.text(kName) == kJobs1);
    }
    REQUIRE(set(e, kName, kJobs2) == 0); // replaces the entry kept from the opened file
    REQUIRE(loomora_editor_save_path(e, path2.c_str(), basic_project::kModifiedAt, 0, nullptr, nullptr, nullptr) == 0);
    {
        loomora_project *p = nullptr;
        REQUIRE(loomora_project_open_path(path2.c_str(), nullptr, nullptr, &p, nullptr) == 0);
        const int64_t n = loomora_project_entry_size(p, kName);
        REQUIRE(n == static_cast<int64_t>(std::strlen(kJobs2)));
        loomora_project_close(p);
    }
    REQUIRE(set(e, kName, nullptr) == 0); // removes the entry kept from the opened file
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kName));
    }
    loomora_editor_close(e);
}

TEST_CASE("jobs: absent from a light export, present in a full export", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    REQUIRE(set(e, kName, kJobs1) == 0);
    const Opened full(save_memory(e));
    loomora_editor_close(e);
    REQUIRE(full.has(kName));

    const Opened light(export_memory(full.p, LOOMORA_PROFILE_LIGHT));
    CHECK_FALSE(light.has(kName));
    const Opened again(export_memory(full.p, LOOMORA_PROFILE_FULL));
    REQUIRE(again.has(kName));
    CHECK(again.text(kName) == kJobs1);
}

TEST_CASE("jobs: setting the entry removes no result", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string before = state_of(e);
    {
        const Opened s(save_memory(e));
        REQUIRE(s.ids(LOOMORA_KIND_RESULT).size() > 0);
    }
    REQUIRE(set(e, kName, kJobs1) == 0);
    CHECK(state_of(e) == before);
    REQUIRE(set(e, kName, kJobs2) == 0);
    CHECK(state_of(e) == before);
    REQUIRE(set(e, kName, nullptr) == 0);
    CHECK(state_of(e) == before);
    loomora_editor_close(e);
}
