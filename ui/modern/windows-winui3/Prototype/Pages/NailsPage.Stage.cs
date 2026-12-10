// The stage of the Nails page (JobStage in LayoutMode): the support outline, the zone at its offset, its nails and the picture.
// A stored zone is read from the project (CompositionStage.ReadZoneAsync and ReadNailsAsync). A new zone is drawn from the
// boxes of step 2. The nails of a run replace the stored nails until a choice changes.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The number of sides of the polygon that draws a circular zone.
    private const int CircleSides = 96;

    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Draws the support, the zone at its offset, its nails and the composition offset. Nails of a dependent fill are not read from
    // the zone: they exist only as the run of the page shows them.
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
        SupportOutlineMm? zone;
        List<LayoutNailMm> nails;
        if (_zoneId is int stored)
        {
            zone = await CompositionStage.ReadZoneAsync(Session, support, (uint)stored);
            nails = IsDependentFill(_fill)
                ? new List<LayoutNailMm>()
                : (await CompositionStage.ReadNailsAsync(Session, (uint)stored)) ?? new List<LayoutNailMm>();
        }
        else
        {
            zone = NewZoneShape();
            nails = new List<LayoutNailMm>();
        }
        if (ticket != _stageTicket)
            return;
        Stage.SetLayoutShapes(outline, _runNails ?? nails);
        Stage.SetLayoutZone(zone);
        // The stage moves the zone and the nails by the zone offset, so the zone shapes stay centred on the layout origin.
        if (!double.IsNaN(OffsetXBox.Value) && !double.IsNaN(OffsetYBox.Value))
            Stage.LayoutOffsetMm = (OffsetXBox.Value, OffsetYBox.Value);
    }

    // The outline of a new zone centred on the layout origin, in mm: a rectangle, or a circle of CircleSides sides. Null while a box
    // holds no number, or while the size is not positive.
    private SupportOutlineMm? NewZoneShape()
    {
        double width = WidthBox.Value;
        double height = _shape == ShapeCircle ? width : HeightBox.Value;
        if (double.IsNaN(width) || double.IsNaN(height) || width <= 0 || height <= 0)
            return null;
        var points = new List<(double X, double Y)>();
        if (_shape == ShapeCircle)
        {
            for (int i = 0; i < CircleSides; i++)
            {
                double angle = 2 * Math.PI * i / CircleSides;
                points.Add((width / 2 * Math.Cos(angle), width / 2 * Math.Sin(angle)));
            }
        }
        else
        {
            points.Add((-width / 2, -height / 2));
            points.Add((width / 2, -height / 2));
            points.Add((width / 2, height / 2));
            points.Add((-width / 2, height / 2));
        }
        return new SupportOutlineMm(points);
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
