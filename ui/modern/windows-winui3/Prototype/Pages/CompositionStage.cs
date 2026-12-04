// The loading of a composition onto a stage of the Composition tab's kind (JobStage in LayoutMode): the support outline, the
// shape and the nails of the layout at the composition's offset, and the picture with its geometry and adjustments. The
// Composition page loads its editable stage with these helpers, and the Compute nails page its read-only preview, so both
// show the same thing.
using System;
using System.Collections.Generic;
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
        stage.SetLayoutShapes(frame == null ? NoOutline : OutlineOf(frame), Array.Empty<LayoutNailMm>());
        stage.SetLayoutZone(null);
        if (frame == null || layout == null)
            return;
        List<LayoutNailMm>? nails = await ReadNailsAsync(session, layout.Id);
        if (!current())
            return;
        SupportOutlineMm zone = await ReadZoneAsync(session, frame, layout.Id);
        if (!current())
            return;
        stage.SetLayoutShapes(OutlineOf(frame), nails ?? new List<LayoutNailMm>());
        stage.SetLayoutZone(zone);
        if (stored == null)
            return;
        stage.LayoutOffsetMm = (layout.Offset.X, layout.Offset.Y);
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
        stage.Adjustments = CompositionPage.ToStageAdjustments(stored.Adjustments);
        if (canvas != null)
            stage.Geometry = CompositionPage.ToStage(stored.Geometry, canvas.Value, stage.PictureBox);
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
    // that keeps no zone, or one whose zone cannot be resolved, has the outline of its support as its shape (the shape that
    // LayoutsPage shows for such a layout).
    internal static async Task<SupportOutlineMm> ReadZoneAsync(ProjectSession session, FrameInfo frame, uint layout)
    {
        LayoutParams parameters = await new LayoutStore(session).ParamsOfAsync(layout);
        double[]? polyline = null;
        ShapeSpec? spec = parameters.ZoneJson == null ? null : SupportStore.ShapeFromParamsJson(parameters.ZoneJson, out polyline);
        double[]? zone = spec == null ? null : SupportStore.Resolve(spec, polyline, out _);
        return zone == null ? OutlineOf(frame) : PointsOf(zone);
    }

    // The nails of a layout, read off the UI thread (LayoutStore), as the stage draws them: X to the right and Y as the layout
    // editor draws it (downwards). Null when they cannot be read.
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

    // The points of a flat list of x, y pairs (mm).
    private static SupportOutlineMm PointsOf(double[] flat)
    {
        var points = new List<(double X, double Y)>(flat.Length / 2);
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return new SupportOutlineMm(points);
    }
}
