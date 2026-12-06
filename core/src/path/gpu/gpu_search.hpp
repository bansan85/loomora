// GPU search (spec 009, research D2, D4, D6). It runs the greedy string search of spec 006 on the
// GPU, in batches of lines. It is the GPU twin of GreedySearch: it has the same LineSearch
// interface, the same steps and the same stop reasons. Declaration only: the definitions are in
// gpu_search.cpp. Offers: the LineSearch methods and the number of batches. Hides: the device, the
// buffers, the kernels, the readback of the state record and the batch sizes (pimpl). It names no
// Direct3D type and includes no Windows header.
// Thread use: one thread at a time, as GreedySearch. The runtime passed in must outlive the search.
#ifndef LOOMORA_PATH_GPU_GPU_SEARCH_HPP
#define LOOMORA_PATH_GPU_GPU_SEARCH_HPP

#include <cstddef>
#include <memory>
#include <vector>

#include "path/gpu/gpu_runtime.hpp"
#include "path/greedy.hpp"
#include "path/line_search.hpp"

namespace loomora {
namespace path {
namespace gpu {

// LineSearch on the GPU. Its results may differ from GreedySearch in the last rounding of the
// tangent geometry (research D3). Its stop reasons are the CPU ones for the same project, or the
// difference is reported (research D12).
class GpuSearch : public LineSearch {
  public:
    // Creates the device on the adapter of kind, the buffers and the kernels. Uploads the canvas,
    // the admissibility bits, the nails, the transmittance table and the start state. input is
    // moved in. Pre: runtime.capability() reported a usable GPU, or kind is kSoftware and the
    // runtime compiled its kernels. Throws GpuError when a GPU object cannot be created. The
    // objects created so far are released before the throw (FR-017).
    GpuSearch(GreedyInput input, AdapterKind adapter, GpuRuntime &runtime);
    ~GpuSearch() override;
    GpuSearch(const GpuSearch &) = delete;
    GpuSearch &operator=(const GpuSearch &) = delete;

    // Draws lines until max_lines lines have been drawn in all, or the run stops, one batch of
    // lines at a time. Returns kStopLineLimit when the call stops at the limit and the run can go
    // on. Any other stop is final, and every later call returns it. A batch never draws past
    // max_lines. The callback is called after each batch with the lines drawn in all and max_lines.
    // A non-zero return stops the run after the current batch (FR-006). Throws GpuError when a
    // batch fails. The lines of the earlier batches stay in steps().
    StopReason run(std::size_t max_lines, GreedyCallback callback, void *user) override;

    // The records so far: the start first, then one per line, as GreedySearch::steps.
    const std::vector<GreedyStep> &steps() const override;
    std::size_t lines() const override;
    double length_um() const override;     // string used, micrometres
    double error_percent() const override; // transmittance error, percent

    // Number of batches submitted to the GPU so far. Each batch is one wait of the CPU (research
    // D6, SC-007).
    std::size_t batches() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
