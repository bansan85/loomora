// The stage of the Nails page (JobStage in LayoutMode): the support outline filled with its colour, the nailing area at its offset, its nails
// and the picture. A stored nailing area is read from the project (CompositionStage.ReadNailingAreaAsync and ReadNailsAsync). A new nailing area is drawn
// from the boxes of the Nailing area tab, with the outline of the shape module. The nails of a run replace the stored nails until a choice changes.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The longest side of the stage preview copy, in px: the size of research R5 that the preview benchmark measures (spec 012, Q15).
    private const int NailsPreviewMaxSide = 512;

    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Draws the support, the nailing area at its offset and its nails. Nails of a dependent fill are not read from the nailing area: they exist
    // only as the run of the page shows them.
    private async Task ShowStageAsync()
    {
        int ticket = ++_stageTicket;
        FrameInfo? support = ChosenFrame;
        if (support == null)
        {
            Stage.SetLayoutShapes(NoOutline, Array.Empty<LayoutNailMm>());
            Stage.SetLayoutNailingArea(null);
            return;
        }
        SupportOutlineMm outline = CompositionStage.StageOutlineOf(support);
        // The Source tab shows the support and the picture only. The nails are drawn from the tabs after it, the nailing area outline from the
        // Nailing area tab on. The nailing area is read or computed only on those tabs.
        SupportOutlineMm? nailingArea = null;
        List<LayoutNailMm> nails = new List<LayoutNailMm>();
        if (_tab != Tab.Source)
        {
            if (_nailingAreaId is int stored)
            {
                if (ShowsNailingAreaOutline(_tab))
                    nailingArea = await CompositionStage.ReadNailingAreaAsync(Session, support, (uint)stored);
                nails = IsDependentFill(_fill)
                    ? new List<LayoutNailMm>()
                    : (await CompositionStage.ReadNailsAsync(Session, (uint)stored)) ?? new List<LayoutNailMm>();
            }
            else if (ShowsNailingAreaOutline(_tab))
            {
                nailingArea = NewNailingAreaShape(support);
            }
        }
        if (ticket != _stageTicket)
            return;
        Stage.SetSupportColour(support.Background);
        Stage.SetLayoutShapes(outline, _tab == Tab.Source ? nails : MatchingRunNails ?? nails);
        Stage.SetLayoutNailingArea(nailingArea);
        // The stage moves the nailing area and the nails by the nailing area offset, so the nailing area shapes stay centred on the layout origin.
        if (!double.IsNaN(OffsetXBox.Value) && !double.IsNaN(OffsetYBox.Value))
            Stage.LayoutOffsetMm = (OffsetXBox.Value, OffsetYBox.Value);
    }

    // The outline of a new nailing area centred on the layout origin, in mm, from the shape module (loomora_shape_resolve, in the frame of
    // the stage: y up, as the nails are). Null while a box holds no number, or while the size is not positive.
    private SupportOutlineMm? NewNailingAreaShape(FrameInfo support)
    {
        NailingAreaDraft draft = NailingAreaDraftOf(support);
        if (double.IsNaN(draft.WidthMm) || double.IsNaN(draft.HeightMm) || draft.WidthMm <= 0 || draft.HeightMm <= 0)
            return null;
        Prototype.ShapeSpec? spec = NailsSession.ShapeOf(draft);
        double[]? flat = spec == null ? null : SupportStore.Resolve(spec, null, out _);
        return flat == null ? null : CompositionStage.StagePointsOf(flat);
    }

    // Loads the chosen picture on the stage, or removes it. The adjustments of the controls are applied to it.
    private void ShowPicture()
    {
        if (ChosenImage is ImageItem image)
        {
            Stage.Start(null, ImageEdit.None, new ImageEditInput(null, Session, image.Id));
            ApplyAdjustments();
        }
        else
        {
            Stage.ClearPicture();
        }
        ShowPictureControls();
    }

    // A saved composition: its geometry and its adjustments are set on the picture, once the canvas of the picture is known
    // (CompositionStage.ToStage). The picture starts first, so the stage never shows the picture with a geometry of another one.
    private async Task LoadStoredPictureAsync(CompositionParams stored)
    {
        if (ChosenImage is not ImageItem image)
            return;
        (int Width, int Height)? canvas = await CompositionStage.CanvasOfAsync(Session, image.Id, stored.Geometry.Rotation);
        if (canvas == null || _compositionId != (int?)stored.Id)
            return;
        Stage.Adjustments = CompositionStage.ToStageAdjustments(stored.Adjustments);
        Stage.Geometry = CompositionStage.ToStage(stored.Geometry, canvas.Value, Stage.PictureBox);
        ShowPictureControls();
    }
}
