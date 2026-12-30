// The loading of a String onto a stage (JobStage in LayoutMode): the support outline, the nails of its fixed nail set at the
// set's offset or the anchored nails of its run, and the image with its geometry and its placement. The String page shows its
// stage and its read-only preview with these helpers. The conversions between the stage's fractions and the stored geometry and
// placement are here too, and so are the parts of the anchored run that need no page.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

// The anchored nails of a String: the anchored set whose rules place them, the image of the String and its support.
internal sealed record AnchoredSource(uint Set, uint Image, uint Support);

// The area a no-nail zone is cut from: the nailing area of a fixed set, the image rectangle of a photograph, the solid shapes of a
// solid-shape image, or none.
internal enum NoNailArea { None, NailingArea, ImageRectangle, SolidShapes }

// The parts of a String that choose the area of its no-nail zone: its support, its image and the type of the image, and its fixed
// and anchored nail sets.
internal sealed record NoNailRefs(uint? Support, uint? Image, string? ImageType, uint? FixedSet, uint? AnchoredSet);

// The inputs of an anchored run: its nails depend on these alone. The support is compared as the page read it: a read of the project
// makes a new FrameInfo, so the next run starts.
internal sealed record AnchoredRunKey(AnchoredSource Source, ImageGeometry Geometry, ImageAdjustments Adjustments,
                                      StringPlacement Placement, FrameInfo Frame);

// A copy of the image of a String at the stage preview size, and the blur scale of that copy (ImageEditPipeline.PreviewBlurScale).
internal sealed record BandCopy(RgbaImage Image, double BlurScale);

internal static class StringStage
{
    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // Shows the support and the nails of a fixed nail set on the stage. A null frame shows no outline, a null layout no nails, and
    // showNails false draws the support without its nails. current tells whether this call is still the latest one: an answer that
    // is no longer current is dropped.
    internal static async Task ShowSupportAsync(JobStage stage, ProjectSession session, FrameInfo? frame, LayoutInfo? layout,
                                                bool showNails, Func<bool> current)
    {
        stage.SetLayoutShapes(frame == null ? NoOutline : StageOutlineOf(frame), Array.Empty<LayoutNailMm>(), frame?.Id);
        stage.SetLayoutNailingArea(null);
        if (frame == null || layout == null || !showNails)
            return;
        List<LayoutNailMm>? nails = await ReadNailsAsync(session, layout.Id);
        if (!current())
            return;
        stage.SetLayoutShapes(StageOutlineOf(frame), nails ?? new List<LayoutNailMm>(), frame?.Id);
        // The offset belongs to the fixed nail set: its nails are drawn at it.
        stage.LayoutOffsetMm = (layout.Offset.X, layout.Offset.Y);
    }

    // Shows the image of a String on the stage with its rotation and mirrors, its adjustments and its placement. A null image
    // clears the stage's image. Returns the canvas the placement is stored against, or null when it is not known. The canvas is
    // read before the image starts, so the stage never shows the whole image at zoom 100 % while the placement is on its way.
    // visible false clears the image from the stage and keeps the canvas, so the placement and the no-nail zone keep their size.
    internal static async Task<(int Width, int Height)?> ShowImageAsync(JobStage stage, ProjectSession session, uint? image,
                                                                        ImageGeometry geometry, ImageAdjustments adjustments,
                                                                        StringPlacement placement, bool visible, Func<bool> current)
    {
        if (image == null)
        {
            stage.ClearImage();
            return null;
        }
        (int Width, int Height)? canvas = await CanvasOrNullAsync(session, image.Value, geometry.RotationDeg);
        if (!current())
            return null;
        if (visible)
        {
            stage.Start(null, ImageEdit.None, new ImageEditInput(null, session, image.Value));
            stage.Adjustments = ToStageAdjustments(adjustments);
        }
        else
        {
            // shortcut: a hidden image is cleared, so showing it again decodes it again. Upgrade when JobStage can hide its image
            // and keep it loaded.
            stage.ClearImage();
        }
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
        (double fitWidth, double fitHeight) = FitOf(width, height, box);
        return (box.Width / fitWidth, box.Height / fitHeight);
    }

    // The size of an image of width x height pixels fitted in the box, its proportions kept: one of its sides fills the box.
    private static (double Width, double Height) FitOf(int width, int height, (double Width, double Height) box) =>
        (Math.Min(box.Width, box.Height * width / (double)height), Math.Min(box.Height, box.Width * height / (double)width));

    // The image geometry the stage holds: the turn and the mirrors, which belong to the image.
    internal static ImageGeometry GeometryOf(StringGeometry stage) =>
        new ImageGeometry(stage.Rotation, stage.FlipHorizontal, stage.FlipVertical);

    // The placement the stage holds: the zoom, the pan and the crop as fractions of the image after the rotation. The pan is
    // stored y up, as the mm position of the image is: the stage's pan is down positive. The crop may extend beyond the image
    // (its uncovered part is transparent and gives no nail). The 0.0 subtraction gives +0 for a zero pan, not -0.
    internal static StringPlacement PlacementOf(StringGeometry stage, (int Width, int Height) canvas, (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        double left = 0.5 + (stage.CropX - 0.5) * kx;
        double top = 0.5 + (stage.CropY - 0.5) * ky;
        return new StringPlacement(stage.ZoomPercent, new PlacementPoint(stage.PanX * kx, 0.0 - stage.PanY * ky),
            new PlacementCrop(left, top, stage.CropWidth * kx, stage.CropHeight * ky));
    }

    // The inverse of PlacementOf: the stored geometry and placement as the stage's fractions, to load a String.
    internal static StringGeometry ToStage(ImageGeometry geometry, StringPlacement placement, (int Width, int Height) canvas,
                                           (double Width, double Height) box)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height, box);
        return new StringGeometry(
            geometry.RotationDeg, geometry.FlipHorizontal, geometry.FlipVertical, placement.ZoomPercent,
            placement.Pan.X / kx, 0.0 - placement.Pan.Y / ky,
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

    // ---- the no-nail zone ----

    // The type tokens of a photograph and of a solid-shape image (images.<id>.adjustments.type).
    private const string PhotographToken = "photograph";
    private const string SolidShapesToken = "solid_shapes";

    // The kinds of a ring of loomora_placement_solid_shapes (LOOMORA_RING_OUTER, LOOMORA_RING_HOLE).
    private const int RingOuter = 1;
    private const int RingHole = 2;

    // The area the no-nail zone of a String is cut from. A String with no support or no image has none. A fixed nail set takes its
    // nailing area whatever the kind of the image. Without one, an anchored set takes the image rectangle of a photograph or the solid
    // shapes of a solid-shape image.
    internal static NoNailArea NoNailAreaOf(NoNailRefs refs)
    {
        if (refs.Support == null || refs.Image == null)
            return NoNailArea.None;
        if (refs.FixedSet != null)
            return NoNailArea.NailingArea;
        if (refs.AnchoredSet == null)
            return NoNailArea.None;
        if (refs.ImageType == PhotographToken)
            return NoNailArea.ImageRectangle;
        return refs.ImageType == SolidShapesToken ? NoNailArea.SolidShapes : NoNailArea.None;
    }

    // The areas of the rings of loomora_placement_solid_shapes, in mm from the center of the box: the points, and the rings as the index
    // of their first point, their point count and their kind. Each ring is one area, so the zone cuts the areas with the even-odd rule and
    // a hole lies outside its shape. Null when a ring has fewer than three points, runs past the points, or has an unknown kind.
    internal static List<SupportOutlineMm>? RingAreasOf(List<(double X, double Y)> points, List<(long First, long Count, int Kind)> rings)
    {
        var areas = new List<SupportOutlineMm>(rings.Count);
        foreach ((long first, long count, int kind) in rings)
        {
            bool known = kind == RingOuter || kind == RingHole;
            bool fits = first >= 0 && count >= 3 && first <= points.Count && count <= points.Count - first;
            if (!known || !fits)
                return null;
            areas.Add(new SupportOutlineMm(points.GetRange((int)first, (int)count)));
        }
        return areas;
    }

    // The solid shapes of a gray raster as the areas of the no-nail zone, in mm from the center of the box (y up). The core
    // traces the whole raster on each call: the first call measures the shapes, the second fills buffers of the measured sizes.
    // Null when the core refuses the raster or fails. Call it off the UI thread.
    internal static unsafe List<SupportOutlineMm>? SolidAreasOf(PlacementGray gray, double widthMm, double heightMm)
    {
        nuint pointCount = 0;
        nuint ringCount = 0;
        fixed (byte* luma = gray.Luma)
        {
            int code = Native.PlacementSolidShapes(luma, (uint)gray.Width, (uint)gray.Height, (nuint)gray.Luma.Length, widthMm, heightMm,
                                                   null, 0, null, 0, &pointCount, &ringCount);
            if (code == 0 && pointCount == 0)
                return new List<SupportOutlineMm>();
            if (code != Native.ErrCapacity)
                return null;
            var points = new Native.LoomoraPoint[(int)pointCount];
            var rings = new Native.LoomoraSolidRing[(int)ringCount];
            fixed (Native.LoomoraPoint* pointBuffer = points)
            fixed (Native.LoomoraSolidRing* ringBuffer = rings)
                code = Native.PlacementSolidShapes(luma, (uint)gray.Width, (uint)gray.Height, (nuint)gray.Luma.Length, widthMm, heightMm,
                                                   pointBuffer, pointCount, ringBuffer, ringCount, &pointCount, &ringCount);
            if (code != 0)
                return null;
            return RingAreasOf(points.Select(p => (p.X, p.Y)).ToList(),
                               rings.Select(r => ((long)r.First, (long)r.Count, r.Kind)).ToList());
        }
    }

    // The nailing area of a fixed set as the stage places it: its shape moved by the offset of the set. Null when the set keeps no shape.
    internal static SupportOutlineMm? FixedAreaOf(ShapeSpec? spec, (double X, double Y) offset)
    {
        double[]? flat = spec == null ? null : SupportStore.Resolve(spec, null, out _);
        return flat == null ? null : NoNailZone.Moved(StagePointsOf(flat), offset);
    }

    // The photograph area of a String as the stage places it, in mm from the center of the support (y up): the image fitted in the
    // support box, zoomed by the placement, centered at its pan (a fraction of the shown size) and cut to its crop (fractions of the
    // shown image, from its top left corner). The crop part outside the image gives no nail, so it is left out. Null when the canvas or
    // the support has no size, or when the crop holds no part of the image.
    internal static SupportOutlineMm? ImageRectangleMm(StringPlacement placement, (int Width, int Height) canvas,
                                                       (double Width, double Height) supportMm)
    {
        if (canvas.Width <= 0 || canvas.Height <= 0 || !(supportMm.Width > 0 && supportMm.Height > 0))
            return null;
        (double fitWidth, double fitHeight) = FitOf(canvas.Width, canvas.Height, supportMm);
        double width = fitWidth * placement.ZoomPercent / 100;
        double height = fitHeight * placement.ZoomPercent / 100;
        double imageLeft = placement.Pan.X * width - width / 2;
        double imageTop = placement.Pan.Y * height + height / 2;
        PlacementCrop crop = placement.Crop;
        double left = Math.Max(imageLeft, imageLeft + crop.Left * width);
        double right = Math.Min(imageLeft + width, imageLeft + (crop.Left + crop.Width) * width);
        double top = Math.Min(imageTop, imageTop - crop.Top * height);
        double bottom = Math.Max(imageTop - height, imageTop - (crop.Top + crop.Height) * height);
        if (!(right > left && top > bottom))
            return null;
        return new SupportOutlineMm(new[] { (left, bottom), (right, bottom), (right, top), (left, top) });
    }

    // ---- the anchored nails ----

    // The anchored nails the stage shows: the anchored set of the String, its image and its support. Null when it shows none, which is
    // the case when the String holds a fixed nail set, or lacks its anchored set, its image or its support.
    internal static AnchoredSource? AnchoredSourceOf(uint? anchored, uint? fixedSet, uint? image, uint? support) =>
        anchored is uint set && fixedSet == null && image is uint picture && support is uint frame
            ? new AnchoredSource(set, picture, frame)
            : null;

    // True when `shown` and `wanted` are keys of the same run: both exist and hold the same inputs, the support compared by its content
    // (SameSupport). A null key never is the same run.
    internal static bool SameAnchoredRun(AnchoredRunKey? shown, AnchoredRunKey? wanted) =>
        wanted != null && shown != null && shown.Source == wanted.Source && shown.Geometry == wanted.Geometry
        && shown.Adjustments == wanted.Adjustments && shown.Placement == wanted.Placement && SameSupport(shown.Frame, wanted.Frame);

    // The nails the anchored run of `shown` drew, when that run holds for `wanted`, else 0. The count under the stage reads it.
    internal static int PlacedCountOf((AnchoredRunKey Key, List<LayoutNailMm> Nails)? shown, AnchoredRunKey? wanted) =>
        shown is { } run && SameAnchoredRun(run.Key, wanted) ? run.Nails.Count : 0;

    // True when the solid rings of `shown` hold for `wanted`: the same image, geometry, adjustments, anchored set and support. The
    // placement is not compared, since the rings are read again for each placement. A null key never holds.
    internal static bool SameBandSource(AnchoredRunKey? shown, AnchoredRunKey? wanted) =>
        wanted != null && shown != null && shown.Source == wanted.Source && shown.Geometry == wanted.Geometry
        && shown.Adjustments == wanted.Adjustments && SameSupport(shown.Frame, wanted.Frame);

    // True when two reads name the same support: the same id, box, outline and exclusions. A read of the project makes new FrameInfo
    // objects, so the support is compared by its content, which is what the nails and the rings depend on.
    internal static bool SameSupport(FrameInfo shown, FrameInfo wanted) =>
        shown.Id == wanted.Id && PlacementGeometry.BoxOf(shown) == PlacementGeometry.BoxOf(wanted)
        && shown.Outline.SequenceEqual(wanted.Outline) && shown.Json == wanted.Json;

    // The target of an anchored String at full size, with its adjustments applied: the image turned and mirrored, cut to the placement,
    // then adjusted. The job applies the same adjustments to the same target. Throws ImageException when the image cannot be read.
    internal static async Task<RgbaImage> TargetAsync(ProjectSession session, uint image, ImageGeometry geometry,
                                                      ImageAdjustments adjustments, StringPlacement placement)
    {
        DecodedImage source = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, session, image));
        return await ImageEditPipeline.BuildStringPreviewAsync(source.Image, EditOf(adjustments), geometry, placement);
    }

    // The adjustments of an image as the edit of its target.
    private static ImageEdit EditOf(ImageAdjustments adjustments) => new ImageEdit(
        Brightness: adjustments.Brightness, Contrast: adjustments.Contrast, Gamma: adjustments.Gamma, Blur: adjustments.Blur,
        Threshold: adjustments.Threshold, Grayscale: adjustments.Grayscale, Invert: adjustments.Invert);

    // The gray of the target of a String built from its preview copy: the copy turned, cut to the placement and adjusted as TargetAsync
    // does, its luminance capped to maxSide px, and cut to the proportions of the support box. The result is read at the size of the
    // copy, so it costs little at each change of the placement. Throws ImageException when the target cannot be built.
    internal static async Task<PlacementGray> PreviewGrayAsync(BandCopy copy, AnchoredRunKey key, int maxSide)
    {
        RgbaImage target = await ImageEditPipeline.BuildStringPreviewAsync(copy.Image,
            ImageEditPipeline.WithPreviewBlur(EditOf(key.Adjustments), copy.BlurScale), key.Geometry, key.Placement);
        (double width, double height) = PlacementGeometry.BoxOf(key.Frame);
        return CoverGrayOf(ImagesPage.PlacementGrayOf(target, maxSide), width, height);
    }

    // The gray of a target cut to the proportions of its support box, centered, as the core cuts a job target (frame_window). The run
    // maps the gray onto the box, so a gray of other proportions would be stretched. A box with no size keeps the gray.
    internal static PlacementGray CoverGrayOf(PlacementGray gray, double widthMm, double heightMm)
    {
        if (!(widthMm > 0 && heightMm > 0))
            return gray;
        double ratio = widthMm / heightMm;
        bool wider = gray.Width / (double)gray.Height > ratio;
        int width = wider ? Math.Max(1, (int)Math.Round(gray.Height * ratio)) : gray.Width;
        int height = wider ? gray.Height : Math.Max(1, (int)Math.Round(gray.Width / ratio));
        int left = (gray.Width - width) / 2;
        int top = (gray.Height - height) / 2;
        var luma = new byte[width * height];
        for (int y = 0; y < height; y++)
            Array.Copy(gray.Luma, (top + y) * gray.Width + left, luma, y * width, width);
        return new PlacementGray(luma, width, height);
    }

    // The request of an anchored run: the rules of the set with the image, the box, the outline and the exclusions of the support, and
    // the gray of the target. The run has no layout and no offset: the rules place the nails alone.
    internal static PlacementRequest AnchoredRequestOf(AnchoredRules rules, FrameInfo frame, uint image, string? type,
                                                       PlacementGray gray)
    {
        ComputeNailsParams parameters = rules.Fill with { Image = image, Frame = frame.Id, Layout = 0 };
        var layout = new LayoutParams(rules.MinDistanceMm, rules.NailDiameterMm, Stored: true, MaxNails: parameters.Count);
        string json = JobsEntry.PlacementJson(parameters, layout, hasImage: true, layoutOffset: (0.0, 0.0), imageType: type);
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        return new PlacementRequest(json, width, height, frame.Outline, PlacementGeometry.ExclusionsOf(frame.Json), gray);
    }

    // The nails of a run as the stage draws them: each keeps its id, its center in mm (y up) and its diameter.
    internal static List<LayoutNailMm> LayoutNailsOf(IReadOnlyList<Native.LoomoraNail> nails)
    {
        var list = new List<LayoutNailMm>(nails.Count);
        foreach (Native.LoomoraNail nail in nails)
            list.Add(new LayoutNailMm((int)nail.Id, nail.X, nail.Y, nail.Diameter));
        return list;
    }

    // Draws the anchored nails of a run with the support outline, in one call as the fixed nails are. The run places them from the
    // center of the support, so the offset of the stage is zero.
    internal static void DrawAnchoredNails(JobStage stage, FrameInfo frame, IReadOnlyList<LayoutNailMm> nails)
    {
        stage.SetLayoutShapes(StageOutlineOf(frame), nails, frame.Id);
        stage.LayoutOffsetMm = (0.0, 0.0);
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

    // The outline of the support in the frame of the stage: mm, y up, as the core and the nails are (spec 002 FR-015).
    internal static SupportOutlineMm StageOutlineOf(FrameInfo frame) => OutlineOf(frame);

    // A flat list of x, y pairs of the core (y up) in the frame of the stage: the same frame, no flip.
    internal static SupportOutlineMm StagePointsOf(double[] flat) => PointsOf(flat);

    // The points of a flat list of x, y pairs (mm).
    private static SupportOutlineMm PointsOf(double[] flat)
    {
        var points = new List<(double X, double Y)>(flat.Length / 2);
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return new SupportOutlineMm(points);
    }
}
