// C binding of the workshop module (loomora_workshop.h): a thin layer over workshop/workshop.hpp. Every call
// catches every exception and returns the LOOMORA_ERR_* code (code_of_current_exception): no C++ type appears in a
// signature and no exception crosses a function declared here. The reader handle is read only when a workshop is
// opened: the handle keeps a copy of the steps and of the nails, so it outlives the project.
#include "../include/loomora.h"

#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "c_api_project_reader_handle.hpp"
#include "format/codec/sequence_codec.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "workshop/workshop.hpp"

// An open workshop reader: the sequence of one result with the positions of the nails of its layout.
struct loomora_workshop {
    loomora::workshop::Sequence seq;
};

namespace {

int32_t fail_code() { return static_cast<int32_t>(loomora::format::code_of_current_exception()); }

} // namespace

extern "C" {

int32_t loomora_workshop_open(const loomora_project *p, uint32_t result, loomora_workshop **ws) {
    if (ws != nullptr)
        *ws = nullptr;
    if (p == nullptr || ws == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::format::ResultRecord *r = p->reader->result(result);
        if (r == nullptr)
            return LOOMORA_ERR_NOT_FOUND;
        const std::uint32_t layout_id = r->result.layout;
        const loomora::format::LayoutRecord *layout = p->reader->layout(layout_id);
        if (layout == nullptr)
            return LOOMORA_ERR_CORRUPT;

        std::unique_ptr<loomora_workshop> w(new loomora_workshop());
        std::vector<loomora::format::SequenceStep> steps;
        p->reader->read_steps(result, 0, static_cast<std::size_t>(r->result.steps), steps);
        w->seq.steps.reserve(steps.size());
        for (std::size_t i = 0; i < steps.size(); ++i) {
            loomora::workshop::Step s;
            s.nail = steps[i].nail_id;
            s.spool_index = steps[i].spool_index;
            s.ccw = steps[i].ccw;
            w->seq.steps.push_back(s);
        }

        loomora::format::model::NailTable table;
        p->reader->read_nails(layout_id, 0, static_cast<std::size_t>(layout->nails_parsed), table);
        for (std::size_t i = 0; i < table.size(); ++i) {
            const loomora::format::model::Nail n = table.get(i);
            loomora::workshop::Point at;
            at.x = n.x;
            at.y = n.y;
            w->seq.nails[n.id] = at;
        }
        // The nails a vector run added (named by index in the steps). A layout nail with the same number wins.
        const std::vector<loomora::format::model::AddedNail> &added = r->result.added_nails;
        for (std::size_t i = 0; i < added.size(); ++i) {
            loomora::workshop::Point at;
            at.x = static_cast<double>(added[i].x_um) / 1000.0;
            at.y = static_cast<double>(added[i].y_um) / 1000.0;
            w->seq.nails.insert(std::make_pair(added[i].index, at));
        }
        *ws = w.release();
        return 0;
    } catch (...) {
        return fail_code();
    }
}

void loomora_workshop_close(loomora_workshop *ws) { delete ws; }

int32_t loomora_workshop_describe(const loomora_workshop *ws, uint64_t step, int32_t convention,
                                  loomora_workshop_step *out, char *line, size_t cap) {
    if (ws == nullptr || out == nullptr || (line == nullptr && cap != 0))
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::workshop::Description d = loomora::workshop::describe(ws->seq, step, convention);
        out->step = d.step;
        out->steps = d.steps;
        out->nail = d.nail;
        out->next_nail = d.next_nail;
        out->spool_index = d.spool_index;
        out->rotation = d.ccw ? 1 : 0;
        out->line_len = d.line.size();
        if (d.line.size() > cap)
            return LOOMORA_ERR_CAPACITY;
        std::memcpy(line, d.line.data(), d.line.size());
        return 0;
    } catch (...) {
        return fail_code();
    }
}

int32_t loomora_workshop_unweave(const loomora_workshop *ws, uint64_t current_step, const uint32_t *nails,
                                 size_t count, uint64_t *found) {
    if (ws == nullptr || found == nullptr || (nails == nullptr && count != 0))
        return LOOMORA_ERR_INVALID;
    try {
        std::vector<std::uint32_t> given;
        if (count != 0)
            given.assign(nails, nails + count);
        *found = loomora::workshop::unweave(ws->seq, current_step, given);
        return 0;
    } catch (...) {
        return fail_code();
    }
}

int32_t loomora_progress_save(const char *dir, const char *project_id, uint32_t result_id,
                              const loomora_progress *state, const char *updated_at) {
    if (dir == nullptr || project_id == nullptr || state == nullptr || updated_at == nullptr)
        return LOOMORA_ERR_INVALID;
    if (state->bookmark_count > LOOMORA_PROGRESS_MAX_BOOKMARKS)
        return LOOMORA_ERR_INVALID;
    try {
        loomora::workshop::Progress progress;
        progress.step = state->step;
        progress.bookmarks.assign(state->bookmarks, state->bookmarks + state->bookmark_count);
        progress.updated_at.assign(updated_at, std::strlen(updated_at));
        loomora::workshop::save_progress(dir, project_id, result_id, progress);
        return 0;
    } catch (...) {
        return fail_code();
    }
}

int32_t loomora_progress_load(const char *dir, const char *project_id, uint32_t result_id,
                              loomora_progress *state) {
    if (dir == nullptr || project_id == nullptr || state == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        const loomora::workshop::Progress progress = loomora::workshop::load_progress(dir, project_id, result_id);
        if (progress.bookmarks.size() > LOOMORA_PROGRESS_MAX_BOOKMARKS ||
            progress.updated_at.size() >= sizeof state->updated_at)
            return LOOMORA_ERR_CORRUPT;
        loomora_progress out;
        std::memset(&out, 0, sizeof out);
        out.step = progress.step;
        out.bookmark_count = static_cast<uint32_t>(progress.bookmarks.size());
        for (std::size_t i = 0; i < progress.bookmarks.size(); ++i)
            out.bookmarks[i] = progress.bookmarks[i];
        std::memcpy(out.updated_at, progress.updated_at.data(), progress.updated_at.size());
        out.updated_at[progress.updated_at.size()] = '\0';
        *state = out;
        return 0;
    } catch (...) {
        return fail_code();
    }
}

} // extern "C"
