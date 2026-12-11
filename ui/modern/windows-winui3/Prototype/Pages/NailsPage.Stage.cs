// The stage of the Nails page (JobStage in LayoutMode): the support outline, the stored zone at its offset, its nails and the picture.
// The zone and its nails are read from the project (CompositionStage.ReadZoneAsync and ReadNailsAsync). The nails of a run replace
// the stored nails until a choice changes. The stage is read only: the zones are changed on the Supports page.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Draws the support, the stored zone at its offset and its nails. Nails of a dependent fill are not read from the zone: they exist
    // only as the run of the page shows them.
    private async Task ShowStageAsync()
    {
        int ticket = ++_stageTicket;
        FrameInfo? support = ChosenFrame;
        if (support == null)
        {
            Stage.SetLayoutShapes(NoOutline, Array.Empty<LayoutNailMm>());
            Stage.SetLayoutZone(null);
            return;
        }
        SupportOutlineMm outline = CompositionStage.OutlineOf(support);
        SupportOutlineMm? zone = null;
        List<LayoutNailMm> nails = new List<LayoutNailMm>();
        ZoneSummary? stored = StoredZone;
        if (stored != null)
        {
            zone = await CompositionStage.ReadZoneAsync(Session, support, (uint)stored.Id);
            nails = IsDependentFill(_fill)
                ? new List<LayoutNailMm>()
                : (await CompositionStage.ReadNailsAsync(Session, (uint)stored.Id)) ?? new List<LayoutNailMm>();
        }
        if (ticket != _stageTicket)
            return;
        Stage.SetLayoutShapes(outline, _runNails ?? nails);
        Stage.SetLayoutZone(zone);
        // The stage moves the zone and the nails by the zone offset, so the zone shapes stay centred on the layout origin.
        Stage.LayoutOffsetMm = (stored?.OffsetXmm ?? 0, stored?.OffsetYmm ?? 0);
    }

    // Loads the chosen picture on the stage, or removes it, and applies the brightness.
    private void ShowPicture()
    {
        if (ChosenImage is ImageItem image)
            Stage.Start(null, ImageEdit.None, new ImageEditInput(null, Session, image.Id));
        else
            Stage.ClearPicture();
        ApplyAdjustments();
    }

    // The brightness of the picture on the stage. The other adjustments stay neutral (the values of the ranges of data-model.md).
    private void ApplyAdjustments() =>
        Stage.Adjustments = new StageAdjustments(BrightnessSlider.Value, 0, 1, 0, null, false, false);
}
