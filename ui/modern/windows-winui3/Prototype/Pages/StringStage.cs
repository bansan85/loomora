// The loading of a String onto a stage (JobStage in LayoutMode): the support outline, the nails of its fixed nail set at the
// set's offset, and the image with its geometry and its placement. The String page shows its stage and its read-only preview
// with these helpers. The conversions between the stage's fractions and the stored geometry and placement are here too.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class StringStage
{
    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Shows the support and the nails of a fixed nail set on the stage. A null frame shows no outline, a null layout no nails.
    // current tells whether this call is still the latest one: an answer that is no longer current is dropped.
    internal static async Task ShowSupportAsync(JobStage stage, ProjectSession session, FrameInfo? frame, LayoutInfo? layout,
                                                Func<bool> current)
    {
        stage.SetLayoutShapes(frame == null ? NoOutline : StageOutlineOf(frame), Array.Empty<LayoutNailMm>());
        stage.SetLayoutNailingArea(null);
        if (frame == null || layout == null)
            return;
        List<LayoutNailMm>? nails = await ReadNailsAsync(session, layout.Id);
        if (!current())
            return;
        stage.SetLayoutShapes(StageOutlineOf(frame), nails ?? new List<LayoutNailMm>());
        // The offset belongs to the fixed nail set: its nails are drawn at it.
        stage.LayoutOffsetMm = (layout.Offset.X, layout.Offset.Y);
    }

    // Shows the image of a String on the stage with its rotation and mirrors, its adjustments and its placement. A null image
    // clears the stage's image. Returns the canvas the placement is stored against, or null when it is not known. The canvas is
    // read before the image starts, so the stage never shows the whole image at zoom 100 % while the placement is on its way.
    internal static async Task<(int Width, int Height)?> ShowImageAsync(JobStage stage, ProjectSession session, uint? image,
                                                                        ImageGeometry geometry, ImageAdjustments adjustments,
                                                                        StringPlacement placement, Func<bool> current)
    {
        if (image == null)
        {
            stage.ClearImage();
            return null;
        }
        (int Width, int Height)? canvas = await CanvasOrNullAsync(session, image.Value, geometry.RotationDeg);
        if (!current())
            return null;
        stage.Start(null, ImageEdit.None, new ImageEditInput(null, session, image.Value));
        stage.Adjustments = ToStageAdjustments(adjustments);
        if (canvas != null)
            stage.Geometry = ToStage(geometry, placement, canvas.Value, stage.ImageBoxSize);
        return canvas;
    }

    // The stored adjustments as the stage's adjustments.
    internal static StageAdjustments ToStageAdjustments(ImageAdjustments stored) => new StageAdjustments(
        stored.Brightness, stored.Contrast, stored.Gamma, stored.Blur, stored.Threshold, stored.Grayscale, stored.Invert);

    // The factors between the stage's fractions and the fractions of the image after its rotation, for an image of
    // width x height pixels after the rotation. The stage measures the image in its box (the stage's ImageBoxSize), where the
    // image is fitted: when its proportions differ from the box, the fitted size is smaller than the box along one side.
    // The factor is the box over the fitted size.
    private static (double X, double Y) ScaleOf(int width, int height, (double Width, double Height) box)
    {
        if (width <= 0 || height <= 0)
            return (1, 1);
        double fitWidth = Math.Min(box.Width, box.Height * width / (double)height);
        double fitHeight = Math.Min(box.Height, box.Width * height / (double)width);
        return (box.Width / fitWidth, box.Height / fitHeight);
    }

    // The image geometry the stage holds: the turn and the mirrors, which belong to the image.
    internal static ImageGeometry GeometryOf(StringGeometry stage) =>
        new ImageGeometry(stage.Rotation, stage.FlipHorizontal, stage.FlipVertical);

    // The placement the stage holds: the zoom, the pan and the crop as fractions of the image after the rotation. The crop may
    // extend beyond the image (its uncovered part is transparent and gives no nail).
    internal static StringPlacement PlacementOf(StringGeometry stage, (int Width, int Height) canvas, (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        double left = 0.5 + (stage.CropX - 0.5) * kx;
        double top = 0.5 + (stage.CropY - 0.5) * ky;
        return new StringPlacement(stage.ZoomPercent, new PlacementPoint(stage.PanX * kx, stage.PanY * ky),
            new PlacementCrop(left, top, stage.CropWidth * kx, stage.CropHeight * ky));
    }

    // The inverse of PlacementOf: the stored geometry and placement as the stage's fractions, to load a String.
    internal static StringGeometry ToStage(ImageGeometry geometry, StringPlacement placement, (int Width, int Height) canvas,
                                           (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        return new StringGeometry(
            geometry.RotationDeg, geometry.FlipHorizontal, geometry.FlipVertical, placement.ZoomPercent,
            placement.Pan.X / kx, placement.Pan.Y / ky,
            0.5 + (placement.Crop.Left - 0.5) / kx, 0.5 + (placement.Crop.Top - 0.5) / ky,
            placement.Crop.Width / kx, placement.Crop.Height / ky);
    }

    // The canvas of an image after its rotation: the size the placement of a String is stored against. Throws
    // ImageException when the image cannot be read.
    internal static async Task<(int Width, int Height)?> CanvasOfAsync(ProjectSession session, uint image, double rotation)
    {
        DecodedImage decoded = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, session, image));
        return await ImageOperations.CanvasSizeAsync(decoded.Image, 0, rotation);
    }

    // The canvas of an image, or null when the image cannot be read: the stage's own load of the same image reports the
    // failure on the stage (JobStage.LoadImage), so the caller only starts the image without the geometry.
    private static async Task<(int Width, int Height)?> CanvasOrNullAsync(ProjectSession session, uint image, double rotation)
    {
        try
        {
            return await CanvasOfAsync(session, image, rotation);
        }
        catch (ImageException)
        {
            return null;
        }
    }

    // The nails of a fixed nail set, read off the UI thread (LayoutStore): X to the right and Y up in mm, the frame of the
    // placement. Null when they cannot be read.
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
