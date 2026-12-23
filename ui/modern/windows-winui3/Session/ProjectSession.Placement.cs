// The run of the nail placement (loomora_placement_run, spec 005, contracts/ui-generate-nails.md "Running"). The run
// reads the editor on a worker thread, so the session is busy for its whole length: every other operation is refused
// meanwhile, and no progress dialog is shown (the Supports page shows the progress and its Stop button). Nothing is
// written to the project here: the page saves the fixed nail set when the run succeeded (FixedNailsSession.SaveFixedSetAsync).
using System;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

internal sealed partial class ProjectSession
{
    // Computes the nails on a worker thread with the editor. `progress` receives (placed, requested) on the UI context;
    // cancelling `cancel` stops the run at its next progress report (LOOMORA_ERR_CANCELLED, no nails).
    public async Task<PlacementRunOutcome> RunPlacementAsync(PlacementRequest request, Action<ulong, ulong>? progress,
                                                            CancellationToken cancel)
    {
        SessionResult ensured = await EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new PlacementRunOutcome(ensured.Code, string.Empty, ensured.Reason, null, null);
        SessionResult? refused = RefuseWhenBusy(LeftAsIs);
        if (refused != null)
            return new PlacementRunOutcome(refused.Code, string.Empty, refused.Reason, null, null);

        nint handle = editor;
        busy = true;
        RaiseChanged();
        try
        {
            ProjectBackend.Bridge bridge = MakeBridge(progress, cancel);
            return await RunWorker(() => PlacementRunBackend.Run(handle, request, bridge),
                                   _ => new PlacementRunOutcome(Native.ErrInternal, string.Empty, string.Empty, null, null));
        }
        finally
        {
            busy = false;
            RaiseChanged();
        }
    }
}
