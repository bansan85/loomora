// The zone where no nail of a fixed nail set fits: the part of the nailing area that lies inside the support and closer than the
// minimum distance to the support outline. A nail centre must lie at least the minimum distance from the edge of the support,
// measured to its unclipped outline. Pure: the points are in mm from the centre of the support (X to the right, Y up).
using System;
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Prototype;

internal static class NoNailZone
{
    // Whether a nail centre at (x, y) lies in the zone: inside the nailing area and the support, and closer than minDistanceMm to
    // the outline. A centre at exactly the minimum distance is allowed, so it is not in the zone.
    internal static bool Contains(SupportOutlineMm outline, SupportOutlineMm area, double minDistanceMm, double x, double y) =>
        area.Contains(x, y) && outline.Contains(x, y) && DistanceToOutline(outline, x, y) < minDistanceMm;

    // The area moved by an offset in mm, its shape kept.
    internal static SupportOutlineMm Moved(SupportOutlineMm area, (double X, double Y) offset) =>
        new(area.Points.Select(p => (p.X + offset.X, p.Y + offset.Y)).ToList());

    // The zone as rectangles (X, Y, Width, Height, in mm, Y up) covering the cells of cellMm whose centres lie in the zone and in
    // window (Left, Bottom, Right, Top, in mm): one rectangle per run of cells in a row. The cells are laid out from the corner of
    // the box where the area and the outline meet, whatever the window, so a window only selects cells. A run cut by the edge of
    // the window ends there. Empty when the minimum distance is not positive, the cell is not positive, or the outline or the area
    // has fewer than three points.
    internal static IReadOnlyList<(double X, double Y, double Width, double Height)> Rectangles(
        SupportOutlineMm outline, SupportOutlineMm area, double minDistanceMm, double cellMm,
        (double Left, double Bottom, double Right, double Top) window)
    {
        var rectangles = new List<(double X, double Y, double Width, double Height)>();
        if (outline.Points.Count < 3 || area.Points.Count < 3 || minDistanceMm <= 0 || !(cellMm > 0))
            return rectangles;
        (double X, double Y)[] outlinePoints = outline.Points.ToArray();
        (double X, double Y)[] areaPoints = area.Points.ToArray();
        double left = Math.Max(areaPoints.Min(p => p.X), outlinePoints.Min(p => p.X));
        double bottom = Math.Max(areaPoints.Min(p => p.Y), outlinePoints.Min(p => p.Y));
        double right = Math.Min(areaPoints.Max(p => p.X), outlinePoints.Max(p => p.X));
        double top = Math.Min(areaPoints.Max(p => p.Y), outlinePoints.Max(p => p.Y));
        // The index range of the cells: the whole box, cut to the window. A double keeps a fine cell from overflowing an int.
        double columns = Math.Ceiling((right - left) / cellMm);
        double rows = Math.Ceiling((top - bottom) / cellMm);
        int firstColumn = (int)Math.Max(0, Math.Floor((window.Left - left) / cellMm));
        int endColumn = (int)Math.Min(columns, Math.Ceiling((window.Right - left) / cellMm));
        int firstRow = (int)Math.Max(0, Math.Floor((window.Bottom - bottom) / cellMm));
        int endRow = (int)Math.Min(rows, Math.Ceiling((window.Top - bottom) / cellMm));
        var areaCrossings = new List<double>();
        var outlineCrossings = new List<double>();
        var nearEdges = new List<int>();
        for (int row = firstRow; row < endRow; row++)
        {
            double y = bottom + (row + 0.5) * cellMm;
            NearEdges(outlinePoints, y, minDistanceMm, nearEdges);
            // No edge of the outline reaches this row: no cell of it is closer than the minimum distance.
            if (nearEdges.Count == 0)
                continue;
            Crossings(areaPoints, y, areaCrossings);
            Crossings(outlinePoints, y, outlineCrossings);
            int run = -1;
            for (int column = firstColumn; column <= endColumn; column++)
            {
                double x = left + (column + 0.5) * cellMm;
                bool inZone = column < endColumn && Crossed(areaCrossings, x) && Crossed(outlineCrossings, x)
                    && NearOutline(outlinePoints, nearEdges, minDistanceMm, x, y);
                if (inZone && run < 0)
                    run = column;
                else if (!inZone && run >= 0)
                {
                    rectangles.Add((left + run * cellMm, bottom + row * cellMm, (column - run) * cellMm, cellMm));
                    run = -1;
                }
            }
        }
        return rectangles;
    }

    // The x of each crossing of the line at y with an edge of a closed polygon, computed as Contains computes it. A point of the
    // line is inside when an odd number of crossings lie to its right (Crossed).
    private static void Crossings((double X, double Y)[] points, double y, List<double> crossings)
    {
        crossings.Clear();
        for (int i = 0, j = points.Length - 1; i < points.Length; j = i++)
        {
            (double xi, double yi) = points[i];
            (double xj, double yj) = points[j];
            if ((yi > y) != (yj > y))
                crossings.Add((xj - xi) * (y - yi) / (yj - yi) + xi);
        }
    }

    // Whether x is inside, given the crossings of its line: an odd number of crossings lie to its right.
    private static bool Crossed(List<double> crossings, double x)
    {
        int toRight = 0;
        foreach (double crossing in crossings)
            if (x < crossing)
                toRight++;
        return toRight % 2 == 1;
    }

    // The index (of its end point) of each edge whose y range, widened by the minimum distance, contains y. An edge outside that
    // range is farther than the minimum distance from every point of the line at y.
    private static void NearEdges((double X, double Y)[] points, double y, double minDistanceMm, List<int> edges)
    {
        edges.Clear();
        for (int i = 0, j = points.Length - 1; i < points.Length; j = i++)
        {
            double low = Math.Min(points[i].Y, points[j].Y) - minDistanceMm;
            double high = Math.Max(points[i].Y, points[j].Y) + minDistanceMm;
            if (y >= low && y <= high)
                edges.Add(i);
        }
    }

    // Whether the point (x, y) is closer than minDistanceMm to the outline. Only the edges of NearEdges are measured, the others
    // are all farther.
    private static bool NearOutline((double X, double Y)[] points, List<int> edges, double minDistanceMm, double x, double y)
    {
        foreach (int i in edges)
        {
            int j = i == 0 ? points.Length - 1 : i - 1;
            if (DistanceToSegment(x, y, points[j], points[i]) < minDistanceMm)
                return true;
        }
        return false;
    }

    // The distance from (x, y) to the nearest edge of the closed outline, in mm.
    private static double DistanceToOutline(SupportOutlineMm outline, double x, double y)
    {
        IReadOnlyList<(double X, double Y)> points = outline.Points;
        double nearest = double.MaxValue;
        for (int i = 0, j = points.Count - 1; i < points.Count; j = i++)
            nearest = Math.Min(nearest, DistanceToSegment(x, y, points[j], points[i]));
        return nearest;
    }

    // The distance from (x, y) to the segment from a to b, in mm.
    private static double DistanceToSegment(double x, double y, (double X, double Y) a, (double X, double Y) b)
    {
        double dx = b.X - a.X;
        double dy = b.Y - a.Y;
        double lengthSquared = dx * dx + dy * dy;
        double t = lengthSquared == 0 ? 0 : Math.Clamp(((x - a.X) * dx + (y - a.Y) * dy) / lengthSquared, 0, 1);
        double ex = a.X + t * dx - x;
        double ey = a.Y + t * dy - y;
        return Math.Sqrt(ex * ex + ey * ey);
    }
}
