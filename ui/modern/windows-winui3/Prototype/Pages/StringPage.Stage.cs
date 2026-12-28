// The stage of the String editor (JobStage in LayoutMode), shared by the three sub-tabs: the support outline filled with its
// colour, the nails of the chosen fixed nail set, and the image with its placement. The path of the job is drawn over them.
// No anchored nail is drawn before a run. The stage keeps the rulers, the zoom, the pan and the image handles of the Nails stage.
// A drag or a key of the image changes the placement, which is saved with the String. The nails do not move on their own: the
// fixed nails stay with their support (ADR 0046, point 4).
using System;
using System.Threading.Tasks;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // The longest side of the stage preview copy, in px: the size of research R5 that the preview benchmark measures (spec 012, Q15).
    private const int StagePreviewMaxSide = 512;

    // Sets the stage: the layout mode, its automation id and the image preview size. The stage's changes feed the placement.
    private void ConfigureStage()
    {
        Stage.LayoutMode = true;
        Stage.LayoutMovable = false;
        Stage.StageId = "string.stage";
        Stage.ViewIdPrefix = "string";
        Stage.PreviewMaxSide = StagePreviewMaxSide;
        Stage.StoredOf = (geometry, canvas) => StringStage.PlacementOf(geometry, canvas, Stage.ImageBoxSize);
        Stage.GeometryChanged += Stage_GeometryChanged;
    }

    private void Stage_GeometryChanged(object? sender, EventArgs e) => PlacementChanged();

    // Draws the stage: the support and its fixed nail set, the image with the placement of the String, then the path of the job
    // (RefreshPreviewAsync). The stage is read-only on Run (StageEditable). A call overtaken by a later one is dropped, so the
    // stage shows the last choice only.
    private async Task ShowStageAsync()
    {
        int ticket = ++_stageTicket;
        Stage.ReadOnly = !StageEditable(_tab);
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        LayoutInfo? layout = _fixedSetId is uint set ? _layouts.Find(item => item.Id == set) : null;
        Stage.SetSupportColour(frame?.Background);
        await StringStage.ShowSupportAsync(Stage, Session, frame, layout, () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        _canvas = await StringStage.ShowImageAsync(Stage, Session, _imageId, _geometry, _adjustments, _placement,
                                                   () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        ShowPlacement();
        await RefreshPreviewAsync();
    }
}
