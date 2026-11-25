// Definition of the opaque handle loomora_placement (spec 005, T025): the records and the JSON report of
// one run. Shared by c_api_placement.cpp and the placement tests, which build a handle from a synthetic
// result to test the read functions with nails (no placement method is wired yet). Internal header, never
// installed.
#ifndef LOOMORA_C_API_PLACEMENT_HANDLE_HPP
#define LOOMORA_C_API_PLACEMENT_HANDLE_HPP

#include <string>
#include <vector>

#include "../include/loomora.h"
#include "../include/loomora_placement.h"
#include "placement/placement.hpp"

struct loomora_placement {
    std::vector<loomora_nail> records;
    std::string report;
};

// The handle of a result: the records of loomora_nail (each with the diameter in millimetres) and the
// report. May throw std::bad_alloc.
loomora_placement *new_placement_handle(const loomora::placement::Result &result, double diameter_mm);

#endif
