// T012, spec 004 (FR-002, FR-004, SC-002, SC-003, SC-006): the files of the field matrix. The reference files are
// written by Python (tools/gen_field_matrix.py --build, into the build directory, FMT_FIELD_MATRIX_DIR), so they
// carry what the editor cannot allocate (the identifiers 0 and 4294967295, a mesh without vertices, an image
// without source) and are independent of the C++ writer. The corpus of tools/gen_invalid_corpus.py (FMT_CORPUS_DIR)
// gives the invalid files. The saves of the matrix project built through the editor are used for the rest.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "field_matrix_build.hpp"

#include <fstream>
#include <ios>
#include <iterator>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/time.h>
#endif

#include "format/limits.hpp"
#include "format/testing.hpp"

#ifndef FMT_FIELD_MATRIX_DIR
#define FMT_FIELD_MATRIX_DIR ""
#endif
#ifndef FMT_CORPUS_DIR
#define FMT_CORPUS_DIR ""
#endif

using namespace fm;

namespace {

bool exists(const std::string &path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    return f.good();
}

bool have_reference_files() {
    if (!exists(std::string(FMT_FIELD_MATRIX_DIR) + "/matrix.loomora")) {
        WARN("the matrix reference files are not present (python tools/gen_field_matrix.py --build DIR): tests skipped");
        return false;
    }
    return true;
}

// The reference files hold 4294967294 where the matrix says 4294967295 (see build_files in tools/gen_field_matrix.py).
IdMaps reference_ids() {
    IdMaps ids;
    for (int k = 1; k <= 5; ++k)
        ids.kind[k][0xFFFFFFFFu] = 0xFFFFFFFEu;
    return ids;
}

std::string reference(const std::string &variant) { return std::string(FMT_FIELD_MATRIX_DIR) + "/" + variant + ".loomora"; }

// What the reference file of `variant` holds. Its image 4294967295 is written as 4294967294 while
// compute.json keeps 4294967295, so it has no item of an anchored set of that image (anchored_items
// in tools/gen_field_matrix.py). matrix-max-id.loomora holds such an item.
Entries reference_entries(const std::string &variant) {
    Entries entries = Matrix::get().entries(variant);
    const std::string prefix = "images/4294967295/anchored/";
    for (Entries::iterator it = entries.begin(); it != entries.end();) {
        if (it->first.compare(0, prefix.size(), prefix) == 0)
            entries.erase(it++);
        else
            ++it;
    }
    return remap(entries, reference_ids());
}

const char *const kVariants[] = {"matrix",           "text-combining",      "text-emoji",
                                 "text-spaces",      "text-longest",        "min",
                                 "max",              "jobs-empty",          "empty",
                                 "light",            "jobs-triangulation",  "jobs-hatching-min",
                                 "jobs-hatching-max", "jobs-polygon-squares", "jobs-polygon-diamonds",
                                 "jobs-polygon-honeycomb", "jobs-edge-no-threshold", "jobs-path-optional"};

Bytes read_whole(const std::string &path) {
    Bytes b;
    REQUIRE(fstest::read_file(path, b));
    return b;
}

void copy_file(const std::string &from, const std::string &to) { REQUIRE(fstest::write_file(to, read_whole(from))); }

std::vector<std::string> codes_of(const loomora_report *r, int severity) {
    std::vector<std::string> out;
    if (r == nullptr)
        return out;
    for (std::int64_t i = 0; i < loomora_report_count(r); ++i) {
        std::int32_t sev = 0, kind = 0;
        std::uint32_t id = 0;
        REQUIRE(loomora_report_issue(r, static_cast<std::size_t>(i), &sev, &kind, &id) == 0);
        if (severity != 0 && sev != severity)
            continue;
        Bytes text(256);
        const std::int64_t n = loomora_report_text(r, static_cast<std::size_t>(i), 1, &text[0], text.size());
        REQUIRE(n >= 0);
        out.push_back(std::string(text.begin(), text.begin() + n));
    }
    return out;
}

bool has_code(const std::vector<std::string> &v, const std::string &code) {
    return std::find(v.begin(), v.end(), code) != v.end();
}

std::string message_of(const loomora_report *r, std::size_t i) {
    Bytes text(512);
    const std::int64_t n = loomora_report_text(r, i, 3, &text[0], text.size());
    return n > 0 ? std::string(text.begin(), text.begin() + n) : std::string();
}

Failures compare_file(const std::string &path, const Entries &expected, const Ignore &ignore) {
    Opened o(path);
    return compare(expected, read_all(o.get()), ignore);
}

// A matrix project built through the editor, saved, with the editor kept for more saves.
struct Built {
    fstest::ScratchDir dir;
    Builder builder;
    std::string path;
    explicit Built(const std::string &tag = "fmfiles", const std::string &variant = "matrix")
        : dir(tag), builder(buildable_entries(variant)), path(dir.file("a.loomora")) {
        builder.build_all();
    }
    void save(const std::string &to, const char *modified = kMatrixModified) { save_editor(builder.editor(), to, modified); }
};

// ---- modification time ----

#ifdef _WIN32
bool file_time(const std::string &path, unsigned long long *t) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d))
        return false;
    *t = (static_cast<unsigned long long>(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
    return true;
}
// 2001-01-01: any write moves the time forward.
bool set_old_time(const std::string &path) {
    HANDLE h = CreateFileA(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    SYSTEMTIME st = SYSTEMTIME();
    st.wYear = 2001;
    st.wMonth = 1;
    st.wDay = 1;
    FILETIME ft;
    const bool ok = SystemTimeToFileTime(&st, &ft) && SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
    return ok;
}
#else
bool file_time(const std::string &path, unsigned long long *t) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
        return false;
#if defined(__APPLE__)
    *t = static_cast<unsigned long long>(st.st_mtimespec.tv_sec) * 1000000000ull + static_cast<unsigned long long>(st.st_mtimespec.tv_nsec);
#else
    *t = static_cast<unsigned long long>(st.st_mtim.tv_sec) * 1000000000ull + static_cast<unsigned long long>(st.st_mtim.tv_nsec);
#endif
    return true;
}
bool set_old_time(const std::string &path) {
    struct timeval tv[2];
    tv[0].tv_sec = tv[1].tv_sec = 978307200; // 2001-01-01
    tv[0].tv_usec = tv[1].tv_usec = 0;
    return utimes(path.c_str(), tv) == 0;
}
#endif

// ---- the hooks of the atomic save ----

struct Counter {
    unsigned writes, flushes, renames;
    unsigned fail_write_at, fail_flush_at, fail_rename_at; // 1-based, 0 = never
    Counter() : writes(0), flushes(0), renames(0), fail_write_at(0), fail_flush_at(0), fail_rename_at(0) {}
};
bool on_write(void *user, std::uint64_t, std::size_t) {
    Counter *c = static_cast<Counter *>(user);
    return ++c->writes == c->fail_write_at;
}
bool on_flush(void *user) {
    Counter *c = static_cast<Counter *>(user);
    return ++c->flushes == c->fail_flush_at;
}
bool on_rename(void *user) {
    Counter *c = static_cast<Counter *>(user);
    return ++c->renames == c->fail_rename_at;
}
void install(Counter &c) {
    loomora::format::hooks().user = &c;
    loomora::format::hooks().fail_write = on_write;
    loomora::format::hooks().fail_flush = on_flush;
    loomora::format::hooks().fail_rename = on_rename;
}

std::int32_t save_rc(loomora_editor *e, const std::string &path, loomora_progress_fn cb = nullptr, void *user = nullptr) {
    loomora_report *report = nullptr;
    const std::int32_t rc = loomora_editor_save_path(e, path.c_str(), kMatrixModified, 0, cb, user, &report);
    free_report(report);
    return rc;
}

std::int32_t cancel_first(void *user, std::uint64_t, std::uint64_t) {
    ++*static_cast<unsigned *>(user);
    return 1;
}

std::int32_t expected_rc(const std::string &code) {
    if (code == "version.major")
        return LOOMORA_ERR_UNSUPPORTED_VERSION;
    if (code == "feature.unsupported")
        return LOOMORA_ERR_UNSUPPORTED_FEATURE;
    if (code == "entry.bomb")
        return LOOMORA_ERR_BOMB;
    if (code == "zip.not_zip" || code == "zip.mimetype")
        return LOOMORA_ERR_NOT_A_PROJECT;
    return LOOMORA_ERR_CORRUPT;
}

} // namespace

TEST_CASE("field_matrix.reference_files", "[field_matrix][files]") {
    if (!have_reference_files())
        return;
    // The generator derives the "seed" of the settings of a result from its identifier, which differs by one here.
    Ignore none;
    none.insert("settings.seed");
    for (std::size_t v = 0; v < sizeof kVariants / sizeof kVariants[0]; ++v) {
        const std::string variant = kVariants[v];
        SECTION(variant) {
            const std::string path = reference(variant);
            const Entries want = reference_entries(variant);
            // The reader gives back exactly what the generator wrote, with the identifiers of the matrix.
            {
                Opened o(path);
                const Source src = read_all(o.get());
                const Failures f = compare(want, src, none);
                INFO(describe(f));
                CHECK(f.empty());
                CHECK(loomora_project_is_light(o.get()) == (variant == "light" ? 1 : 0));
                const std::shared_ptr<Document> man = parse(to_string(src.data.find("manifest.json")->second));
                static const char *names[5] = {"frames", "layouts", "images", "spools", "results"};
                static const int kinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE, LOOMORA_KIND_SPOOL,
                                             LOOMORA_KIND_RESULT};
                for (int k = 0; k < 5; ++k) {
                    const Value &order = (*man)["order"][names[k]];
                    std::vector<std::uint32_t> ids(order.Size() + 1);
                    INFO(names[k]);
                    REQUIRE(loomora_project_count(o.get(), kinds[k]) == static_cast<std::int64_t>(order.Size()));
                    REQUIRE(loomora_project_ids(o.get(), kinds[k], &ids[0], ids.size()) == static_cast<std::int64_t>(order.Size()));
                    for (rapidjson::SizeType i = 0; i < order.Size(); ++i)
                        CHECK(ids[i] == order[i].GetUint()); // the display order, the extremes 0 and 4294967295 included
                }
                // The validator agrees with the reader.
                loomora_report *report = nullptr;
                CHECK(loomora_validate_path(path.c_str(), nullptr, nullptr, &report) == 0);
                CHECK(loomora_report_error_count(report) == 0);
                free_report(report);
                if (variant == "matrix") {
                    // The smallest mesh (3d-min, 3 vertices and 1 triangle) and the extreme identifiers read through the range functions.
                    loomora_mesh_info info = loomora_mesh_info();
                    REQUIRE(loomora_frame_mesh_info(o.get(), 12, &info) == 0);
                    CHECK(info.vertices == 3u);
                    CHECK(info.triangles == 1u);
                    CHECK(loomora_layout_nail_count(o.get(), 4294967294u) > 0);
                    CHECK(loomora_result_step_count(o.get(), 4294967294u) >= 0);
                }
            }
            // An editor opened on the file and saved without a change keeps every entry as it was, and the
            // identifiers the editor never allocates.
            if (variant == "light") {
                loomora_editor *e = nullptr;
                loomora_report *report = nullptr;
                CHECK(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, &report) == LOOMORA_ERR_READ_ONLY_PROJECT);
                CHECK(e == nullptr);
                free_report(report);
            } else {
                fstest::ScratchDir dir("fmref");
                const std::string out = dir.file("again.loomora");
                const std::string modified = (*want.find("manifest.json")->second.doc)["modified_at"].GetString();
                {
                    EditorOn ed(path);
                    save_editor(ed.get(), out, modified.c_str());
                }
                Ignore ig = producer_ignore();
                ig.insert("settings.seed");
                const Failures f = compare_file(out, want, ig);
                INFO(describe(f));
                CHECK(f.empty());
                const Zip a = read_zip_file(path), b = read_zip_file(out);
                for (Zip::const_iterator it = a.begin(); it != a.end(); ++it) {
                    if (it->first == "manifest.json" || it->first == "mimetype")
                        continue;
                    INFO(it->first);
                    REQUIRE(b.count(it->first) == 1);
                    CHECK(same_stored(it->second, b.find(it->first)->second)); // copied as compressed bytes
                }
                // A full export copies the anchored sets the same way.
                const std::string exported = dir.file("export.loomora");
                {
                    Opened o(path);
                    loomora_report *report = nullptr;
                    REQUIRE(loomora_project_export_path(
                                o.get(), exported.c_str(), LOOMORA_PROFILE_FULL, nullptr, 0,
                                modified.c_str(), 0, nullptr, nullptr, &report) == 0);
                    free_report(report);
                }
                const Zip x = read_zip_file(exported);
                for (Zip::const_iterator it = a.begin(); it != a.end(); ++it) {
                    if (it->first.find("/anchored/") == std::string::npos)
                        continue;
                    INFO("export: " << it->first);
                    REQUIRE(x.count(it->first) == 1);
                    CHECK(same_stored(it->second, x.find(it->first)->second));
                }
            }
        }
    }
}

TEST_CASE("field_matrix.invalid_corpus", "[field_matrix][files]") {
    const std::string corpus = FMT_CORPUS_DIR;
    std::ifstream index((corpus + "/corpus.json").c_str(), std::ios::binary);
    if (corpus.empty() || !index.good()) {
        WARN("the corpus is not present (python tools/gen_invalid_corpus.py): the invalid-corpus test is skipped");
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(index)), std::istreambuf_iterator<char>());
    const std::shared_ptr<Document> doc = parse(text);
    REQUIRE_FALSE(doc->HasParseError());
    unsigned refused = 0, warned = 0;
    const Value &files = (*doc)["files"];
    for (Value::ConstMemberIterator it = files.MemberBegin(); it != files.MemberEnd(); ++it) {
        const std::string file = it->name.GetString(), kind = it->value["kind"].GetString();
        const std::string code = it->value["code"].IsString() ? it->value["code"].GetString() : "";
        const std::string path = corpus + "/" + file;
        INFO(file << " (" << code << ")");
        if (kind == "invalid" || kind == "hostile") {
            // The reader, the validator and the editor give the same answer, and none returns a handle.
            loomora_project *p = nullptr;
            loomora_report *r = nullptr;
            const std::int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, &r);
            CHECK(rc == expected_rc(code));
            CHECK(p == nullptr);
            free_report(r);
            loomora_editor *e = nullptr;
            r = nullptr;
            CHECK(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, &r) == rc);
            CHECK(e == nullptr);
            free_report(r);
            r = nullptr;
            CHECK(loomora_validate_path(path.c_str(), nullptr, nullptr, &r) == rc);
            free_report(r);
            ++refused;
        } else if (kind == "warning" && code != "warn.light_project") {
            // A warning never blocks, in use mode or in edit mode.
            loomora_project *p = nullptr;
            loomora_report *r = nullptr;
            REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, &r) == 0);
            CHECK(has_code(codes_of(r, 1), code));
            loomora_project_close(p);
            free_report(r);
            loomora_editor *e = nullptr;
            r = nullptr;
            CHECK(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, &r) == 0);
            CHECK(has_code(codes_of(r, 1), code));
            loomora_editor_close(e);
            free_report(r);
            ++warned;
        }
    }
    CHECK(refused >= 90);
    CHECK(warned >= 5);
}

TEST_CASE("field_matrix.invalid_matrix_files", "[field_matrix][files]") {
    if (!have_reference_files())
        return;
    // The matrix file damaged in two ways: a flipped byte inside an entry, and a missing end.
    fstest::ScratchDir dir("fminvalid");
    const Bytes good = read_whole(reference("matrix"));
    const Zip zip = read_zip(good);
    std::size_t at = 0;
    {
        // The middle of the compressed data of results/1/sequence.bin, found by searching the entry.
        const ZipItem &item = zip.find("results/1/sequence.bin")->second;
        REQUIRE(item.compressed.size() > 4);
        const Bytes &c = item.compressed;
        const Bytes::const_iterator pos = std::search(good.begin(), good.end(), c.begin(), c.end());
        REQUIRE(pos != good.end());
        at = static_cast<std::size_t>(pos - good.begin()) + c.size() / 2;
    }
    Bytes flipped = good;
    flipped[at] ^= 0xFF;
    const Bytes cut(good.begin(), good.end() - 40);
    const char *names[2] = {"flipped", "cut"};
    const Bytes *damaged[2] = {&flipped, &cut};
    for (std::size_t i = 0; i < 2; ++i) {
        INFO(names[i]);
        const std::string path = dir.file(std::string(names[i]) + ".loomora");
        REQUIRE(fstest::write_file(path, *damaged[i]));
        loomora_project *p = nullptr;
        loomora_report *r = nullptr;
        const std::int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, &r);
        CHECK(rc < 0);
        CHECK(p == nullptr);
        free_report(r);
        loomora_editor *e = nullptr;
        r = nullptr;
        CHECK(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, &r) == rc);
        CHECK(e == nullptr);
        free_report(r);
    }
}

TEST_CASE("field_matrix.use_mode_readonly", "[field_matrix][files]") {
    if (!have_reference_files())
        return;
    fstest::ScratchDir dir("fmuse");
    const std::string path = dir.file("matrix.loomora");
    copy_file(reference("matrix"), path);
    REQUIRE(set_old_time(path));
    const Bytes before = read_whole(path);
    unsigned long long time_before = 0;
    REQUIRE(file_time(path, &time_before));

    {
        Opened o(path);
        const Source src = read_all(o.get()); // reads every entry
        CHECK(src.data.size() > 100);
        // every item through the reader
        static const int kinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE, LOOMORA_KIND_SPOOL,
                                     LOOMORA_KIND_RESULT};
        for (int k = 0; k < 5; ++k) {
            std::vector<std::uint32_t> ids(static_cast<std::size_t>(loomora_project_count(o.get(), kinds[k])));
            REQUIRE(loomora_project_ids(o.get(), kinds[k], &ids[0], ids.size()) == static_cast<std::int64_t>(ids.size()));
            for (std::size_t i = 0; i < ids.size(); ++i)
                CHECK(loomora_project_item_json(o.get(), kinds[k], ids[i], nullptr, 0) > 0);
        }
        // exports: every profile, a subset, to another file
        const std::string out = dir.file("out.loomora");
        const std::uint32_t some[2] = {1, 8};
        for (int i = 0; i < 3; ++i) {
            loomora_report *report = nullptr;
            REQUIRE(loomora_project_export_path(o.get(), out.c_str(), i == 1 ? LOOMORA_PROFILE_LIGHT : LOOMORA_PROFILE_FULL,
                                                i == 2 ? some : nullptr, i == 2 ? 2 : 0, kMatrixModified, 0, nullptr, nullptr,
                                                &report) == 0);
            free_report(report);
        }
        CHECK(read_whole(path) == before); // while the reader is still open
    }
    CHECK(read_whole(path) == before);
    unsigned long long time_after = 0;
    REQUIRE(file_time(path, &time_after));
    CHECK(time_after == time_before);
    // the folder holds the file and the export, no temporary file
    CHECK(dir.names().size() == 2);
}

TEST_CASE("field_matrix.determinism", "[field_matrix][files]") {
    // The same input gives the same bytes: two builds, two saves of one build, an export, an edit, stored entries.
    Built a("fmdet-a"), b("fmdet-b");
    a.builder.build_all();
    b.builder.build_all();
    const std::string pa = a.dir.file("1.loomora"), pb = b.dir.file("1.loomora"), pa2 = a.dir.file("2.loomora");
    a.save(pa);
    b.save(pb);
    a.save(pa2);
    const Bytes first = read_whole(pa);
    CHECK(read_whole(pb) == first);  // two builds
    CHECK(read_whole(pa2) == first); // two saves of one build
    {
        Opened o(pa);
        const std::string e1 = a.dir.file("e1.loomora"), e2 = a.dir.file("e2.loomora");
        for (int i = 0; i < 2; ++i) {
            loomora_report *report = nullptr;
            REQUIRE(loomora_project_export_path(o.get(), (i == 0 ? e1 : e2).c_str(), LOOMORA_PROFILE_LIGHT, nullptr, 0,
                                                kMatrixModified, 0, nullptr, nullptr, &report) == 0);
            free_report(report);
        }
        CHECK(read_whole(e1) == read_whole(e2)); // an export, twice
    }
    const std::string s1 = a.dir.file("s1.loomora"), s2 = a.dir.file("s2.loomora");
    for (int i = 0; i < 2; ++i) {
        EditorOn ed(pa);
        REQUIRE(loomora_editor_set_title(ed.get(), "Same edit") == 0);
        save_editor(ed.get(), i == 0 ? s1 : s2);
    }
    CHECK(read_whole(s1) == read_whole(s2)); // an edit applied to two editors opened on the same file
    const std::string t1 = a.dir.file("t1.loomora"), t2 = a.dir.file("t2.loomora");
    for (int i = 0; i < 2; ++i) {
        loomora_report *report = nullptr;
        REQUIRE(loomora_editor_save_path(a.builder.editor(), (i == 0 ? t1 : t2).c_str(), kMatrixModified, LOOMORA_SAVE_STORE_ALL,
                                         nullptr, nullptr, &report) == 0);
        free_report(report);
    }
    CHECK(read_whole(t1) == read_whole(t2)); // stored entries
    CHECK(read_whole(t1) != first);
}

TEST_CASE("field_matrix.atomic_save", "[field_matrix][files]") {
    Built p("fmatomic");
    p.builder.build_all();
    Built old("fmatomic-old", "text-emoji"); // the previous file: another project, a complete one
    old.builder.build_all();
    const std::string path = p.dir.file("project.loomora");
    old.save(path);
    const Bytes previous = read_whole(path);

    // The steps of a save of the matrix project.
    Counter count;
    {
        loomora::format::ScopedHooks scope;
        install(count);
        REQUIRE(save_rc(p.builder.editor(), p.dir.file("count.loomora")) == 0);
    }
    REQUIRE(fstest::remove_file(p.dir.file("count.loomora")));
    const unsigned writes = count.writes;
    CHECK(count.flushes == 1u);
    CHECK(count.renames == 1u);
    REQUIRE(writes > 20u);

    auto intact = [&](const char *what, unsigned step) {
        INFO(what << " " << step);
        CHECK(read_whole(path) == previous);
        CHECK(p.dir.names().size() == 1u); // no temporary file
        Opened o(path);                    // and the previous file is still a complete project
        CHECK(loomora_project_count(o.get(), LOOMORA_KIND_FRAME) > 0);
    };

    // A failure at a write: each of the first twenty, then one in seven, and the last.
    std::vector<unsigned> steps;
    for (unsigned k = 1; k <= writes; k += (k < 20 ? 1 : 7))
        steps.push_back(k);
    steps.push_back(writes);
    for (std::size_t i = 0; i < steps.size(); ++i) {
        loomora::format::ScopedHooks scope;
        Counter c;
        c.fail_write_at = steps[i];
        install(c);
        CHECK(save_rc(p.builder.editor(), path) == LOOMORA_ERR_IO);
        loomora::format::hooks().fail_write = nullptr;
        intact("write", steps[i]);
    }
    {
        loomora::format::ScopedHooks scope;
        Counter c;
        c.fail_flush_at = 1;
        install(c);
        CHECK(save_rc(p.builder.editor(), path) == LOOMORA_ERR_IO);
        loomora::format::hooks().fail_flush = nullptr;
        intact("flush", 1);
    }
    {
        loomora::format::ScopedHooks scope;
        Counter c;
        c.fail_rename_at = 1;
        install(c);
        CHECK(save_rc(p.builder.editor(), path) == LOOMORA_ERR_IO);
        loomora::format::hooks().fail_rename = nullptr;
        intact("replace", 1);
    }
    {
        unsigned calls = 0;
        CHECK(save_rc(p.builder.editor(), path, cancel_first, &calls) == LOOMORA_ERR_CANCELLED);
        CHECK(calls >= 1u);
        intact("cancel", 1);
    }
    {
        // The same failure on a save of an edited, opened matrix file (copy-through of the kept entries).
        Built seed("fmatomic-seed");
        seed.builder.build_all();
        const std::string seed_path = seed.dir.file("seed.loomora");
        seed.save(seed_path);
        EditorOn ed(seed_path);
        REQUIRE(loomora_editor_set_title(ed.get(), "Edited") == 0);
        loomora::format::ScopedHooks scope;
        Counter c;
        c.fail_rename_at = 1;
        install(c);
        CHECK(save_rc(ed.get(), path) == LOOMORA_ERR_IO);
        loomora::format::hooks().fail_rename = nullptr;
        intact("replace after an edit", 1);
    }
    // Without a fault the file is replaced by the matrix project, complete.
    REQUIRE(save_rc(p.builder.editor(), path) == 0);
    CHECK(read_whole(path) != previous);
    CHECK(p.dir.names().size() == 1u);
    const Failures f = compare_file(path, remap(p.builder.entries(), p.builder.ids()), producer_ignore());
    INFO(describe(f));
    CHECK(f.empty());
}

namespace {

// The count the warning of a threshold names: "<n> nails in layout ... (threshold <m>)".
std::uint64_t counted(const loomora_report *r, const std::string &what) {
    std::uint64_t largest = 0;
    for (std::int64_t i = 0; i < loomora_report_count(r); ++i) {
        const std::string msg = message_of(r, static_cast<std::size_t>(i));
        if (msg.find(what) != std::string::npos && msg.find("(threshold") != std::string::npos)
            largest = std::max<std::uint64_t>(largest, std::strtoull(msg.c_str(), nullptr, 10));
    }
    return largest;
}

bool warns(const std::string &path, const std::string &what) {
    loomora_project *p = nullptr;
    loomora_report *r = nullptr;
    REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, &r) == 0); // a warning never blocks
    REQUIRE(loomora_report_error_count(r) == 0);
    const bool found = counted(r, what) != 0;
    loomora_project_close(p);
    free_report(r);
    return found;
}

} // namespace

TEST_CASE("field_matrix.thresholds", "[field_matrix][files]") {
    Built p("fmlimits");
    p.builder.build_all();
    p.save(p.path);
    const Entries want = remap(p.builder.entries(), p.builder.ids());

    // The largest count of each kind in the matrix, worked out from the expected content.
    std::uint64_t max_nails = 0, max_steps = 0, max_triangles = 0, max_items = 0;
    std::map<std::string, std::uint64_t> items;
    for (Entries::const_iterator it = want.begin(); it != want.end(); ++it) {
        const std::string kind = entry_kind(it->first);
        if (kind == "frame" || kind == "layout" || kind == "image" || kind == "result")
            ++items[kind];
        if (kind == "layout")
            max_nails = std::max<std::uint64_t>(max_nails, (*it->second.doc)["nail_count"].GetUint());
        if (kind == "result")
            max_steps = std::max<std::uint64_t>(max_steps, (*it->second.doc)["steps"].GetUint());
        if (kind == "frame" && it->second.doc->HasMember("mesh"))
            max_triangles = std::max<std::uint64_t>(max_triangles, (*it->second.doc)["mesh"]["triangles"].GetUint());
    }
    items["spool"] = (*want.find("spools.json")->second.doc)["spools"].Size();
    for (std::map<std::string, std::uint64_t>::const_iterator i = items.begin(); i != items.end(); ++i)
        max_items = std::max(max_items, i->second);
    REQUIRE(max_nails > 5);
    REQUIRE(max_steps > 5);
    REQUIRE(max_triangles > 5);
    REQUIRE(max_items > 5);

    struct Threshold {
        const char *what;      // text of the warning
        std::uint64_t *limit;  // the limit that is lowered
        std::uint64_t count;   // what the matrix holds
    };
    loomora::format::Limits &l = loomora::format::limits();
    const Threshold thresholds[] = {{"nails in layout", &l.warn_nails_per_layout, max_nails},
                                    {"steps in result", &l.warn_steps_per_result, max_steps},
                                    {"triangles in the mesh", &l.warn_triangles_per_mesh, max_triangles},
                                    {"frames", &l.warn_items_per_kind, items["frame"]}};
    for (std::size_t i = 0; i < sizeof thresholds / sizeof thresholds[0]; ++i) {
        const Threshold &t = thresholds[i];
        INFO(t.what << ", " << t.count << " in the matrix");
        loomora::format::ScopedLimits scope;
        // The warning names the count the reader finds: the one the matrix holds.
        *t.limit = 0;
        {
            loomora_project *pr = nullptr;
            loomora_report *r = nullptr;
            REQUIRE(loomora_project_open_path(p.path.c_str(), nullptr, nullptr, &pr, &r) == 0);
            CHECK(counted(r, t.what) == t.count);
            loomora_project_close(pr);
            free_report(r);
        }
        *t.limit = t.count; // at the threshold: no warning
        CHECK_FALSE(warns(p.path, t.what));
        *t.limit = t.count + 1000;
        CHECK_FALSE(warns(p.path, t.what));
        *t.limit = t.count - 1; // above the threshold: a warning, the file opens
        CHECK(warns(p.path, t.what));
        // The editor opens it too, with the same warning.
        loomora_editor *e = nullptr;
        loomora_report *r = nullptr;
        CHECK(loomora_editor_open_path(p.path.c_str(), nullptr, nullptr, &e, &r) == 0);
        CHECK(counted(r, t.what) == t.count);
        loomora_editor_close(e);
        free_report(r);
    }
    {
        // The total of the decompressed bytes: the count the reader finds is the boundary.
        loomora::format::ScopedLimits scope;
        l.warn_decompressed_total = 0;
        loomora_project *pr = nullptr;
        loomora_report *r = nullptr;
        REQUIRE(loomora_project_open_path(p.path.c_str(), nullptr, nullptr, &pr, &r) == 0);
        const std::uint64_t total = counted(r, "bytes in the project once decompressed");
        loomora_project_close(pr);
        free_report(r);
        REQUIRE(total > 10000u);
        l.warn_decompressed_total = total;
        CHECK_FALSE(warns(p.path, "bytes in the project once decompressed"));
        l.warn_decompressed_total = total - 1;
        CHECK(warns(p.path, "bytes in the project once decompressed"));
    }
    {
        // Defaults again: the matrix is far below every threshold and opens without a warning of this kind.
        CHECK_FALSE(warns(p.path, "nails in layout"));
        CHECK_FALSE(warns(p.path, "bytes in the project once decompressed"));
    }
    {
        // A decompression bomb is refused, by the reader and by the editor: 8 MiB of spaces in an extension entry
        // (a .json entry is the one the writer deflates) become a few kilobytes, far above the ratio of 250 : 1
        // after the first MiB.
        const Bytes spaces(8u * 1024u * 1024u, ' ');
        REQUIRE(loomora_editor_set_extension(p.builder.editor(), "x-acme/spaces.json", &spaces[0], spaces.size()) == 0);
        const std::string bomb = p.dir.file("bomb.loomora");
        p.save(bomb);
        loomora_project *pr = nullptr;
        loomora_report *r = nullptr;
        CHECK(loomora_project_open_path(bomb.c_str(), nullptr, nullptr, &pr, &r) == LOOMORA_ERR_BOMB);
        CHECK(pr == nullptr);
        CHECK(has_code(codes_of(r, 2), "entry.bomb"));
        free_report(r);
        loomora_editor *e = nullptr;
        r = nullptr;
        CHECK(loomora_editor_open_path(bomb.c_str(), nullptr, nullptr, &e, &r) == LOOMORA_ERR_BOMB);
        CHECK(e == nullptr);
        free_report(r);
    }
}

TEST_CASE("field_matrix.save_then_edit", "[field_matrix][files]") {
    // Open, edit, save, edit again, save again: the second save is made from the content of the first (the
    // editor follows the file it saved, as test_save_stale_source.cpp checks for a source that changed).
    Built p("fmstale");
    p.builder.build_all();
    const std::string path = p.dir.file("a.loomora");
    p.save(path);
    const Zip original = read_zip_file(path);
    const IdMaps &ids = p.builder.ids();
    const Entries want0 = remap(p.builder.entries(), ids);

    const std::uint32_t spool = ids.get(LOOMORA_KIND_SPOOL, 2), frame = ids.get(LOOMORA_KIND_FRAME, 2);
    const std::string frame_entry = "frames/" + dec(frame) + "/frame.json";
    Entries want = with_member(want0, "spools.json", "name", "First edit", "spools", spool, "id");
    std::string spool_json;
    {
        const Value &list = (*want["spools.json"].doc)["spools"];
        for (Value::ConstValueIterator i = list.Begin(); i != list.End(); ++i)
            if ((*i)["id"].GetUint() == spool)
                spool_json = dump(*i);
    }
    EditorOn ed(path);
    REQUIRE(loomora_editor_replace_item(ed.get(), LOOMORA_KIND_SPOOL, spool, spool_json.c_str(), 0) == 0);
    save_editor(ed.get(), path, "2026-11-18T10:00:00Z"); // the first save replaces the file the editor was opened on
    {
        Opened o(path);
        CHECK(sha_of(read_entry_bytes(o.get(), "spools.json")) != sha_of(want0.find("spools.json")->second.bytes));
    }
    // the second edit, of another item, then the second save
    want = with_member(want, frame_entry, "name", "Second edit");
    const std::string frame_json = dump(*want[frame_entry].doc);
    REQUIRE(loomora_editor_replace_item(ed.get(), LOOMORA_KIND_FRAME, frame, frame_json.c_str(), 0) == 0);
    save_editor(ed.get(), path, "2026-11-19T10:00:00Z");

    Ignore ig = producer_ignore();
    ig.insert("manifest.modified_at");
    const Failures f = compare_file(path, want, ig); // both edits, nothing else changed
    INFO(describe(f));
    CHECK(f.empty());
    const Zip after = read_zip_file(path);
    for (Zip::const_iterator it = original.begin(); it != original.end(); ++it) {
        if (it->first == "manifest.json" || it->first == "spools.json" || it->first == frame_entry)
            continue;
        INFO("untouched entry " << it->first);
        REQUIRE(after.count(it->first) == 1);
        CHECK(same_stored(it->second, after.find(it->first)->second));
    }
    CHECK(p.dir.names().size() == 1u);
    Opened o(path);
    CHECK((*parse(to_string(manifest_bytes(o.get()))))["modified_at"] == "2026-11-19T10:00:00Z");
}

// Reported with T012 as a known failure, fixed by ADR 0030: the next_id counter of the manifest is 64-bit
// (up to 4294967296, one past the identifier 4294967295), so the reader opens the matrix-max-id file.
TEST_CASE("field_matrix.id_max", "[field_matrix][files]") {
    if (!have_reference_files())
        FAIL("no reference files: the known failure cannot be shown");
    loomora_project *p = nullptr;
    loomora_report *r = nullptr;
    const std::int32_t rc = loomora_project_open_path(reference("matrix-max-id").c_str(), nullptr, nullptr, &p, &r);
    UNSCOPED_INFO(report_lines(r));
    free_report(r);
    loomora_project_close(p);
    CHECK(rc == 0);
}
