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

    // The zone as rectangles (X, Y, Width, Height, in mm, Y up) covering the cells of cellMm whose centres lie in the zone: one
    // rectangle per run of cells in a row. Only the part of the area inside the box of the outline is searched. Empty when the
    // minimum distance is not positive, the cell is not positive, or the outline or the area has fewer than three points.
    internal static IReadOnlyList<(double X, double Y, double Width, double Height)> Rectangles(
        SupportOutlineMm outline, SupportOutlineMm area, double minDistanceMm, double cellMm)
    {
        var rectangles = new List<(double X, double Y, double Width, double Height)>();
        if (outline.Points.Count < 3 || area.Points.Count < 3 || minDistanceMm <= 0 || !(cellMm > 0))
            return rectangles;
        double left = Math.Max(area.Points.Min(p => p.X), outline.Points.Min(p => p.X));
        double bottom = Math.Max(area.Points.Min(p => p.Y), outline.Points.Min(p => p.Y));
        double right = Math.Min(area.Points.Max(p => p.X), outline.Points.Max(p => p.X));
        double top = Math.Min(area.Points.Max(p => p.Y), outline.Points.Max(p => p.Y));
        int columns = (int)Math.Ceiling((right - left) / cellMm);
        int rows = (int)Math.Ceiling((top - bottom) / cellMm);
        for (int row = 0; row < rows; row++)
        {
            double y = bottom + (row + 0.5) * cellMm;
            int run = -1;
            for (int column = 0; column <= columns; column++)
            {
                bool inZone = column < columns && Contains(outline, area, minDistanceMm, left + (column + 0.5) * cellMm, y);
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
