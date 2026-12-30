// Drawings of a support and of the nails of a layout in a small square, shared by the lists, the combo boxes and the preview.
// The outlines are resolved by the backend (the frame's polyline, x to the right, y up, origin at the centre). This file
// only places them.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class LayoutDrawing
{
    // The most nails kept to draw a layout.
    private const int SampleLimit = 4000;

    // The nails read for a layout, per layout: valid while the project handles and the nail count are the same.
    private static readonly Dictionary<uint, (int Generation, long Count, List<(double X, double Y)> Nails)> Samples =
        new Dictionary<uint, (int, long, List<(double, double)>)>();

    // The size of the support in mm: its dimensions, else the extent of its outline.
    internal static (double Width, double Height) SizeOf(FrameInfo frame)
    {
        if (frame.WidthMm > 0 && frame.HeightMm > 0)
            return (frame.WidthMm, frame.HeightMm);
        Rect box = frame.Outline.Length >= 6 ? SupportPoints.Bounds(frame.Outline) : default;
        return box.Width > 0 && box.Height > 0 ? (box.Width, box.Height) : (200, 200);
    }

    // The scale (px per mm) that fits the support in a square of `size` px.
    internal static double Scale(FrameInfo frame, double size)
    {
        (double width, double height) = SizeOf(frame);
        return size / Math.Max(width, height);
    }

    // The outline of the support (or, when it has none, its rectangle) in a square of `size` px, centred.
    internal static PointCollection OutlinePoints(FrameInfo frame, double size, double margin = 0)
    {
        double scale = Scale(frame, size);
        double centre = size / 2 + margin;
        if (frame.Outline.Length >= 6)
            return PolylinePoints(frame.Outline, scale, centre);
        (double width, double height) = SizeOf(frame);
        double w = width / 2 * scale;
        double h = height / 2 * scale;
        var points = new PointCollection();
        points.Add(new Point(centre - w, centre - h));
        points.Add(new Point(centre + w, centre - h));
        points.Add(new Point(centre + w, centre + h));
        points.Add(new Point(centre - w, centre + h));
        return points;
    }

    // An outline in mm (flat x, y pairs with y up, as the core writes them. Origin at the centre of the support) at `scale` px per
    // mm, around `centre` px. The support and its layout shape go through this placement, so that they line up with the picker.
    internal static PointCollection PolylinePoints(double[] outline, double scale, double centre)
    {
        var points = new PointCollection();
        for (int i = 0; i + 1 < outline.Length; i += 2)
            points.Add(new Point(StageMapping.PixelX(centre, outline[i], scale), StageMapping.PixelY(centre, outline[i + 1], scale)));
        return points;
    }

    // The nailing area of a layout in a square of `size` px, placed as the support is: empty when the layout has no nailing area to draw.
    internal static PointCollection NailingAreaPoints(FrameInfo frame, double[]? nailingArea, double size, double margin = 0)
    {
        return nailingArea is { Length: >= 6 } ? PolylinePoints(nailingArea, Scale(frame, size), size / 2 + margin) : new PointCollection();
    }

    // The outline in mm of the nailing area a layout stores (its shape parameters, as compute.json keeps them), or null when it stores none
    // or its shape is not valid.
    internal static double[]? NailingAreaOf(string? nailingAreaJson)
    {
        if (nailingAreaJson == null)
            return null;
        ShapeSpec? spec = SupportStore.ShapeFromParamsJson(nailingAreaJson, out double[]? polyline);
        return spec == null ? null : SupportStore.Resolve(spec, polyline, out _);
    }

    // The shape of a layout as a closed geometry that is not filled (to be stroked, dashed) in a square of `size` px: its nailing area, or
    // the outline of its support when the nailing area is null (its nails may then lie anywhere on the support).
    internal static Geometry? ShapeGeometry(FrameInfo frame, double[]? nailingArea, double size, double margin = 0)
    {
        return Closed(nailingArea is { Length: >= 6 } ? NailingAreaPoints(frame, nailingArea, size, margin) : OutlinePoints(frame, size, margin));
    }

    // The outline as a closed geometry that is not filled (to be stroked), or null for a support with no outline to draw.
    internal static Geometry? Outline(FrameInfo frame, double size) => Closed(OutlinePoints(frame, size));

    // The outline a mark of colour `mark` takes on a support of colour `fill`: none while the mark reads on the fill (SupportStore.LineOn
    // then gives the mark back), else a black or white outline. The mark keeps its own shape and fill, only its outline is added.
    internal static Brush? MarkOutline(Windows.UI.Color fill, Windows.UI.Color mark)
    {
        Windows.UI.Color line = SupportStore.LineOn(fill, mark);
        bool unchanged = line.R == mark.R && line.G == mark.G && line.B == mark.B;
        return unchanged ? null : new SolidColorBrush(line);
    }

    // The points as a closed figure that is not filled (to be stroked), or null when there are fewer than three of them.
    private static Geometry? Closed(PointCollection points)
    {
        if (points.Count < 3)
            return null;
        var figure = new PathFigure { StartPoint = points[0], IsClosed = true, IsFilled = false };
        for (int i = 1; i < points.Count; i++)
            figure.Segments.Add(new LineSegment { Point = points[i] });
        return new PathGeometry { Figures = new PathFigureCollection { figure } };
    }

    // The nails (mm, origin at the centre of the support) as dots of `radius` px in a square of `size` px.
    internal static Geometry Dots(FrameInfo frame, IEnumerable<(double X, double Y)> nails, double size, double radius,
                                  double margin = 0)
    {
        double scale = Scale(frame, size);
        double centre = size / 2 + margin;
        var points = new List<Point>();
        foreach ((double x, double y) in nails)
            points.Add(new Point(StageMapping.PixelX(centre, x, scale), StageMapping.PixelY(centre, y, scale)));
        return DotsAt(points, radius);
    }

    // A dot of `radius` px centred on each point, as one geometry.
    internal static Geometry DotsAt(IEnumerable<Point> centres, double radius)
    {
        var group = new GeometryGroup();
        foreach (Point centre in centres)
            group.Children.Add(new EllipseGeometry { Center = centre, RadiusX = radius, RadiusY = radius });
        return group;
    }

    // Forgets the nails read for a layout (they changed).
    internal static void Forget(uint layout) => Samples.Remove(layout);

    // The nails of a layout, evenly spread to at most SampleLimit, read off the UI thread; null when they cannot be read. The
    // read is kept while the project handles and the nail count stay the same.
    internal static async Task<List<(double X, double Y)>?> SampleAsync(LayoutStore store, ProjectSession session, LayoutInfo layout)
    {
        int generation = session.HandleGeneration;
        if (Samples.TryGetValue(layout.Id, out var known) && known.Generation == generation && known.Count == layout.NailCount)
            return known.Nails;
        NailSet? set = await store.OpenNailsAsync(layout.Id);
        if (set == null)
            return null;
        List<(double X, double Y)> nails = set.Sample(SampleLimit);
        set.Dispose();
        Samples[layout.Id] = (generation, layout.NailCount, nails);
        return nails;
    }
}
