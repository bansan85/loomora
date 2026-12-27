// Definition of the opaque handle loomora_editor, shared by the C API files that edit a project (the
// editor functions, the extension entries). Internal header, never installed.
#ifndef LOOMORA_C_API_PROJECT_EDITOR_HANDLE_HPP
#define LOOMORA_C_API_PROJECT_EDITOR_HANDLE_HPP

#include "../include/loomora.h"

#include <memory>
#include <string>

#include "format/project_editor.hpp"
#include "format/project_reader.hpp"
#include "jobs/jobs.hpp"

// The editor handle: the staged project.
struct loomora_editor {
    loomora::format::ProjectEditor editor;

    loomora_editor(const std::string &project_id, const std::string &title, const std::string &created_at)
        : editor(project_id, title, created_at) {}
    explicit loomora_editor(std::shared_ptr<const loomora::format::ProjectReader> base) : editor(base) {}
};

// The ids of the items of the editor's project, for jobs::validate and jobs::nail_sources. Defined
// in c_api_jobs.cpp, the one place that builds them from an editor.
loomora::jobs::ItemIds editor_item_ids(const loomora_editor *e);

#endif
