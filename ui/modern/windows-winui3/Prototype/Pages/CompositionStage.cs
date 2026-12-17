// The loading of a composition onto a stage (JobStage in LayoutMode): the support outline, the shape and the nails of the
// zone at its offset, and the picture with its geometry and adjustments. The Compute path page shows its
// read-only preview with these helpers, and the Nails page reads the zones and their nails from them. The conversions
// between the stage's fractions and the stored geometry are here too.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class CompositionStage
{
    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Shows a composition on the stage. frame, layout, image and stored are the items of the composition (null when the project
    // does not hold one of them, and then the stage shows what it has). current tells whether this call is still the latest one:
    // an answer that is no longer current is dropped, so the stage shows the last choice only.
    internal static async Task ShowAsync(JobStage stage, ProjectSession session, FrameInfo? frame, LayoutInfo? layout,
                                         ImageItem? image, CompositionParams? stored, Func<bool> current)
    {
        stage.SetLayoutShapes(frame == null ? NoOutline : StageOutlineOf(frame), Array.Empty<LayoutNailMm>());
        stage.SetLayoutZone(null);
        if (frame == null || layout == null)
            return;
        List<LayoutNailMm>? nails = await ReadNailsAsync(session, layout.Id);
        if (!current())
            return;
        SupportOutlineMm zone = await ReadZoneAsync(session, frame, layout.Id);
        if (!current())
            return;
        stage.SetLayoutShapes(StageOutlineOf(frame), nails ?? new List<LayoutNailMm>());
        stage.SetLayoutZone(zone);
        // The offset belongs to the zone (ADR 0038): the zone is drawn at it, whether or not a composition is given.
        stage.LayoutOffsetMm = (layout.Offset.X, layout.Offset.Y);
        if (stored == null)
            return;
        if (image == null)
        {
            stage.ClearPicture();
            return;
        }
        // The canvas is read before the picture starts: the stage then takes the stored geometry in the same step as the picture,
        // so it never shows the whole picture (at zoom 100 %) while the geometry is on its way.
        (int Width, int Height)? canvas = await CanvasOrNullAsync(session, image.Id, stored.Geometry.Rotation);
        if (!current())
            return;
        stage.Start(null, ImageEdit.None, new ImageEditInput(null, session, image.Id));
        stage.Adjustments = ToStageAdjustments(stored.Adjustments);
        if (canvas != null)
            stage.Geometry = ToStage(stored.Geometry, canvas.Value, stage.PictureBox);
    }

    // The stored adjustments as the stage's adjustments.
    internal static StageAdjustments ToStageAdjustments(CompositionAdjustments stored) => new StageAdjustments(
        stored.Brightness, stored.Contrast, stored.Gamma, stored.Blur, stored.Threshold, stored.Grayscale, stored.Invert);

    // The factors between the stage's fractions and the fractions of the picture after its rotation, for a picture of
    // width x height pixels after the rotation. The stage measures the picture in its box (the stage's PictureBox), where the
    // picture is fitted: when its proportions differ from the box, the fitted size is smaller than the box along one side.
    // The factor is the box over the fitted size.
    private static (double X, double Y) ScaleOf(int width, int height, (double Width, double Height) box)
    {
        if (width <= 0 || height <= 0)
            return (1, 1);
        double fitWidth = Math.Min(box.Width, box.Height * width / (double)height);
        double fitHeight = Math.Min(box.Height, box.Width * height / (double)width);
        return (box.Width / fitWidth, box.Height / fitHeight);
    }

    // The stage's geometry as the composition stores it: the crop and the pan as fractions of the picture after the rotation.
    // The crop may extend beyond the picture (its uncovered part is transparent and gives no nail). The other members stay as they
    // are, the centring too. No caller sets it, so a new picture keeps the default and a reopened composition its own.
    internal static Loomora.WinUI.Session.CompositionGeometry ToStored(CompositionGeometry stage, (int Width, int Height) canvas,
                                                                       (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        double left = 0.5 + (stage.CropX - 0.5) * kx;
        double top = 0.5 + (stage.CropY - 0.5) * ky;
        double width = stage.CropWidth * kx;
        double height = stage.CropHeight * ky;
        return new Loomora.WinUI.Session.CompositionGeometry(
            stage.Rotation, stage.FlipHorizontal, stage.FlipVertical, stage.ZoomPercent,
            new CompositionPoint(stage.PanX * kx, stage.PanY * ky),
            new CompositionCrop(left, top, width, height), stage.Fit, stage.Centring);
    }

    // The inverse of ToStored: the stored geometry as the stage's fractions, to load a reopened composition.
    internal static CompositionGeometry ToStage(Loomora.WinUI.Session.CompositionGeometry stored, (int Width, int Height) canvas,
                                                (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        return new CompositionGeometry(
            stored.Rotation, stored.FlipHorizontal, stored.FlipVertical, stored.Zoom,
            stored.Pan.X / kx, stored.Pan.Y / ky,
            0.5 + (stored.Crop.Left - 0.5) / kx, 0.5 + (stored.Crop.Top - 0.5) / ky,
            stored.Crop.Width / kx, stored.Crop.Height / ky,
            stored.Fit, stored.Centring);
    }

    // The canvas of a picture after its rotation: the size the geometry of a composition is stored against. Throws
    // PictureException when the picture cannot be read.
    internal static async Task<(int Width, int Height)?> CanvasOfAsync(ProjectSession session, uint image, double rotation)
    {
        DecodedPicture picture = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, session, image));
        return await ImageOperations.CanvasSizeAsync(picture.Image, 0, rotation);
    }

    // The canvas of a picture, or null when the picture cannot be read: the stage's own load of the same picture reports the
    // failure on the stage (JobStage.LoadPicture), so the caller only starts the picture without the geometry.
    private static async Task<(int Width, int Height)?> CanvasOrNullAsync(ProjectSession session, uint image, double rotation)
    {
        try
        {
            return await CanvasOfAsync(session, image, rotation);
        }
        catch (PictureException)
        {
            return null;
        }
    }

    // The zone of a layout (the area its nails may lie in), in mm from the centre of the support as the stage draws it. A layout
    // that keeps no zone, or one whose zone cannot be resolved, has the outline of its support as its shape.
    internal static async Task<SupportOutlineMm> ReadZoneAsync(ProjectSession session, FrameInfo frame, uint layout)
    {
        LayoutParams parameters = await new LayoutStore(session).ParamsOfAsync(layout);
        double[]? polyline = null;
        ShapeSpec? spec = parameters.ZoneJson == null ? null : SupportStore.ShapeFromParamsJson(parameters.ZoneJson, out polyline);
        double[]? zone = spec == null ? null : SupportStore.Resolve(spec, polyline, out _);
        return zone == null ? StageOutlineOf(frame) : StagePointsOf(zone);
    }

    // The nails of a layout, read off the UI thread (LayoutStore): X to the right and Y up in mm, the frame of the placement.
    // Null when they cannot be read.
    internal static async Task<List<LayoutNailMm>?> ReadNailsAsync(ProjectSession session, uint layout)
    {
        using NailSet? set = await new LayoutStore(session).OpenNailsAsync(layout);
        return set == null ? null : NailList(set);
    }

    private static unsafe List<LayoutNailMm> NailList(NailSet set)
    {
        int count = set.Count;
        var list = new List<LayoutNailMm>(count);
        Native.LoomoraNail* items = set.Pointer;
        for (int i = 0; i < count; i++)
            list.Add(new LayoutNailMm((int)items[i].Id, items[i].X, items[i].Y, items[i].Diameter));
        return list;
    }

    // The lines a job takes when the project holds none: the spool length over the smaller side of the extent of the nails,
    // rounded to the nearest line (a half goes away from zero), at least 1 and at most the limit of the Number of lines field.
    // Null when that side is 0 (no nail, one nail or nails on one line), so the field is left empty.
    internal static int? DefaultLineCount(double spoolLengthMm, IReadOnlyList<LayoutNailMm> nails)
    {
        if (nails.Count == 0)
            return null;
        double width = nails.Max(nail => nail.X) - nails.Min(nail => nail.X);
        double height = nails.Max(nail => nail.Y) - nails.Min(nail => nail.Y);
        double side = Math.Min(width, height);
        if (side <= 0)
            return null;
        double lines = Math.Round(spoolLengthMm / side, MidpointRounding.AwayFromZero);
        return (int)Math.Clamp(Math.Max(lines, 1), 1, FieldRules.Lines.Maximum);
    }

    // The outline of the support in mm (its polyline), or its rectangle when the frame holds no outline.
    internal static SupportOutlineMm OutlineOf(FrameInfo frame)
    {
        var points = new List<(double X, double Y)>(PointsOf(frame.Outline).Points);
        if (points.Count == 0 && frame.WidthMm > 0 && frame.HeightMm > 0)
        {
            double halfWidth = frame.WidthMm / 2;
            double halfHeight = frame.HeightMm / 2;
            points.Add((-halfWidth, -halfHeight));
            points.Add((halfWidth, -halfHeight));
            points.Add((halfWidth, halfHeight));
            points.Add((-halfWidth, halfHeight));
        }
        return new SupportOutlineMm(points);
    }

    // The outline of the support in the frame of the stage: mm, y up, as the nails are (spec 002 FR-015). JobStage draws y up.
    internal static SupportOutlineMm StageOutlineOf(FrameInfo frame) => StageFrame(OutlineOf(frame));

    // A flat list of x, y pairs of the core (y down) in the frame of the stage (y up).
    internal static SupportOutlineMm StagePointsOf(double[] flat) => StageFrame(PointsOf(flat));

    private static SupportOutlineMm StageFrame(SupportOutlineMm outline) =>
        new SupportOutlineMm(outline.Points.Select(point => (point.X, -point.Y)).ToList());

    // The points of a flat list of x, y pairs (mm).
    private static SupportOutlineMm PointsOf(double[] flat)
    {
        var points = new List<(double X, double Y)>(flat.Length / 2);
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return new SupportOutlineMm(points);
    }
}
