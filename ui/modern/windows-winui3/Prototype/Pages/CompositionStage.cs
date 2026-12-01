// The loading of a composition onto a stage of the Composition tab's kind (JobStage in LayoutMode): the support outline, the
// nails of the layout at the composition's offset, and the picture with its geometry and adjustments. The Composition page
// loads its editable stage with these helpers, and the Compute nails page its read-only preview, so both show the same thing.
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
        if (frame == null || layout == null)
            return;
        List<LayoutNailMm>? nails = await ReadNailsAsync(session, layout.Id);
        if (!current())
            return;
        stage.SetLayoutShapes(OutlineOf(frame), nails ?? new List<LayoutNailMm>());
        if (stored == null)
            return;
        stage.LayoutOffsetMm = (stored.Offset.X, stored.Offset.Y);
        if (image == null)
        {
            stage.ClearPicture();
            return;
        }
        stage.Start(null, ImageEdit.None, new ImageEditInput(null, session, image.Id));
        stage.Adjustments = CompositionPage.ToStageAdjustments(stored.Adjustments);
        (int Width, int Height)? canvas;
        try
        {
            canvas = await CanvasOfAsync(session, image.Id, stored.Geometry.Rotation);
        }
        catch (PictureException)
        {
            return;
        }
        if (!current() || canvas == null)
            return;
        stage.Geometry = CompositionPage.ToStage(stored.Geometry, canvas.Value, stage.PictureBox);
    }

    // The canvas of a picture after its rotation: the size the geometry of a composition is stored against. Throws
    // PictureException when the picture cannot be read.
    internal static async Task<(int Width, int Height)?> CanvasOfAsync(ProjectSession session, uint image, double rotation)
    {
        DecodedPicture picture = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, session, image));
        return await ImageOperations.CanvasSizeAsync(picture.Image, 0, rotation);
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
        var points = new List<(double X, double Y)>();
        for (int i = 0; i + 1 < frame.Outline.Length; i += 2)
            points.Add((frame.Outline[i], frame.Outline[i + 1]));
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
}
