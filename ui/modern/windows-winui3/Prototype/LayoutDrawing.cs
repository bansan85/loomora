// Drawings of a support and of the nails of a layout in a small square, shared by the lists, the combo boxes and the preview.
// The outlines are resolved by the backend (the frame's polyline, x to the right, y down, origin at the centre); this file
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
        var points = new PointCollection();
        if (frame.Outline.Length >= 6)
        {
            for (int i = 0; i + 1 < frame.Outline.Length; i += 2)
                points.Add(new Point(centre + frame.Outline[i] * scale, centre - frame.Outline[i + 1] * scale));
            return points;
        }
        (double width, double height) = SizeOf(frame);
        double w = width / 2 * scale;
        double h = height / 2 * scale;
        points.Add(new Point(centre - w, centre - h));
        points.Add(new Point(centre + w, centre - h));
        points.Add(new Point(centre + w, centre + h));
        points.Add(new Point(centre - w, centre + h));
        return points;
    }

    // The outline as a closed geometry that is not filled (to be stroked), or null for a support with no outline to draw.
    internal static Geometry? Outline(FrameInfo frame, double size)
    {
        PointCollection points = OutlinePoints(frame, size);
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
        var group = new GeometryGroup();
        foreach ((double x, double y) in nails)
            group.Children.Add(new EllipseGeometry { Center = new Point(centre + x * scale, centre - y * scale), RadiusX = radius, RadiusY = radius });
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
