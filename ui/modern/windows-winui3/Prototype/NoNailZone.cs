// The zone where no nail of a fixed nail set fits: the part of the nailing area that lies inside the support and closer than the
// minimum distance to the support outline. A nail center must lie at least the minimum distance from the edge of the support,
// measured to its unclipped outline. Pure: the points are in mm from the center of the support (X to the right, Y up).
using System;
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Prototype;

internal static class NoNailZone
{
    // Whether a nail center at (x, y) lies in the zone: inside the nailing area and the support, and closer than minDistanceMm to
    // the outline. A center at exactly the minimum distance is allowed, so it is not in the zone.
    internal static bool Contains(SupportOutlineMm outline, SupportOutlineMm area, double minDistanceMm, double x, double y) =>
        Contains(outline, new[] { area }, minDistanceMm, x, y);

    // The same test for an area of several rings (a solid shape and its holes): a center is in the area when an odd number of the rings
    // holds it, the even-odd rule.
    internal static bool Contains(SupportOutlineMm outline, IReadOnlyList<SupportOutlineMm> areas, double minDistanceMm,
                                  double x, double y) =>
        areas.Count(area => area.Contains(x, y)) % 2 == 1 && outline.Contains(x, y) && DistanceToOutline(outline, x, y) < minDistanceMm;

    // The area moved by an offset in mm, its shape kept.
    internal static SupportOutlineMm Moved(SupportOutlineMm area, (double X, double Y) offset) =>
        new(area.Points.Select(p => (p.X + offset.X, p.Y + offset.Y)).ToList());

    // The zone as rectangles (X, Y, Width, Height, in mm, Y up) covering the cells of cellMm whose centers lie in the zone and in
    // window (Left, Bottom, Right, Top, in mm): one rectangle per run of cells in a row. The cells are laid out from the corner of
    // the box where the area and the outline meet, whatever the window, so a window only selects cells. A run cut by the edge of
    // the window ends there. Empty when the minimum distance is not positive, the cell is not positive, or the outline or the area
    // has fewer than three points.
    // Each row works on ranges of cells, not on each cell: the cells inside the area and the outline, and the cells within the
    // minimum distance of an edge, are sorted disjoint ranges whose intersection is the zone of the row.
    internal static IReadOnlyList<(double X, double Y, double Width, double Height)> Rectangles(
        SupportOutlineMm outline, SupportOutlineMm area, double minDistanceMm, double cellMm,
        (double Left, double Bottom, double Right, double Top) window) =>
        Rectangles(outline, new[] { area }, minDistanceMm, cellMm, window);

    // The same zone for an area of several rings (a solid shape and its holes), cut with the even-odd rule over all the rings.
    internal static IReadOnlyList<(double X, double Y, double Width, double Height)> Rectangles(
        SupportOutlineMm outline, IReadOnlyList<SupportOutlineMm> areas, double minDistanceMm, double cellMm,
        (double Left, double Bottom, double Right, double Top) window)
    {
        var rectangles = new List<(double X, double Y, double Width, double Height)>();
        (double X, double Y)[][] areaRings = areas.Select(area => area.Points.ToArray()).ToArray();
        (double X, double Y)[] areaPoints = areaRings.SelectMany(ring => ring).ToArray();
        if (outline.Points.Count < 3 || areaPoints.Length < 3 || minDistanceMm <= 0 || !(cellMm > 0))
            return rectangles;
        (double X, double Y)[] outlinePoints = outline.Points.ToArray();
        (double X, double Y)[][] outlineRings = { outlinePoints };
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
        var nearEdges = new List<int>();
        var areaCrossings = new List<double>();
        var outlineCrossings = new List<double>();
        for (int row = firstRow; row < endRow; row++)
        {
            double y = bottom + (row + 0.5) * cellMm;
            NearEdges(outlinePoints, y, minDistanceMm, nearEdges);
            // No edge of the outline reaches this row: no cell of it is closer than the minimum distance.
            if (nearEdges.Count == 0)
                continue;
            Crossings(areaRings, y, areaCrossings);
            Crossings(outlineRings, y, outlineCrossings);
            var inside = Intersect(InsideCells(areaCrossings, left, cellMm), InsideCells(outlineCrossings, left, cellMm));
            var zone = Intersect(inside, BandCells(outlinePoints, nearEdges, y, minDistanceMm, left, cellMm));
            foreach ((int from, int to) in Joined(zone))
            {
                int start = Math.Max(from, firstColumn);
                int end = Math.Min(to, endColumn);
                if (start < end)
                    rectangles.Add((left + start * cellMm, bottom + row * cellMm, (end - start) * cellMm, cellMm));
            }
        }
        return rectangles;
    }

    // The cells of a row inside a closed outline, as ranges [From, To) of cell indices. The even-odd rule of Contains: a center on
    // a crossing is inside from the left crossing of a pair, not from the right one.
    private static List<(int From, int To)> InsideCells(List<double> crossings, double left, double cellMm)
    {
        crossings.Sort();
        var cells = new List<(int From, int To)>();
        for (int i = 0; i + 1 < crossings.Count; i += 2)
            AddRange(cells, CellAtOrAfter(crossings[i], left, cellMm), CellAtOrAfter(crossings[i + 1], left, cellMm));
        return cells;
    }

    // The cells of a row strictly within minDistanceMm of the outline, as ranges [From, To): the merged spans of its near edges.
    private static List<(int From, int To)> BandCells(
        (double X, double Y)[] points, List<int> edges, double y, double minDistanceMm, double left, double cellMm)
    {
        var spans = new List<(double Low, double High)>();
        foreach (int i in edges)
        {
            int j = i == 0 ? points.Length - 1 : i - 1;
            if (CapsuleSpan(points[j], points[i], y, minDistanceMm) is { } span)
                spans.Add(span);
        }
        spans.Sort((a, b) => a.Low.CompareTo(b.Low));
        var cells = new List<(int From, int To)>();
        bool open = false;
        double low = 0;
        double high = 0;
        foreach ((double spanLow, double spanHigh) in spans)
        {
            if (open && spanLow < high)
            {
                high = Math.Max(high, spanHigh);
                continue;
            }
            if (open)
                AddRange(cells, CellAfter(low, left, cellMm), CellAtOrAfter(high, left, cellMm));
            (low, high, open) = (spanLow, spanHigh, true);
        }
        if (open)
            AddRange(cells, CellAfter(low, left, cellMm), CellAtOrAfter(high, left, cellMm));
        return cells;
    }

    // The x-range of the points strictly within minDistanceMm of the segment from a to b, on the line at y. The points within that
    // distance form a capsule: the discs of radius minDistanceMm at both ends, and the band between them. Each part meets the line
    // in one range, so the range of the capsule is the widest of them. Null when the line misses the capsule.
    private static (double Low, double High)? CapsuleSpan(
        (double X, double Y) a, (double X, double Y) b, double y, double minDistanceMm)
    {
        double low = double.PositiveInfinity;
        double high = double.NegativeInfinity;
        foreach (var end in new[] { a, b })
        {
            double dy = y - end.Y;
            if (Math.Abs(dy) >= minDistanceMm)
                continue;
            double half = Math.Sqrt(minDistanceMm * minDistanceMm - dy * dy);
            low = Math.Min(low, end.X - half);
            high = Math.Max(high, end.X + half);
        }
        double length = Math.Sqrt((b.X - a.X) * (b.X - a.X) + (b.Y - a.Y) * (b.Y - a.Y));
        if (length > 0)
        {
            double normalX = -(b.Y - a.Y) / length * minDistanceMm;
            double normalY = (b.X - a.X) / length * minDistanceMm;
            var corners = new[] { (X: a.X + normalX, Y: a.Y + normalY), (X: b.X + normalX, Y: b.Y + normalY),
                                  (X: b.X - normalX, Y: b.Y - normalY), (X: a.X - normalX, Y: a.Y - normalY) };
            for (int k = 0; k < corners.Length; k++)
            {
                var p = corners[k];
                var q = corners[(k + 1) % corners.Length];
                if (p.Y == q.Y || y < Math.Min(p.Y, q.Y) || y > Math.Max(p.Y, q.Y))
                    continue;
                double x = p.X + (y - p.Y) * (q.X - p.X) / (q.Y - p.Y);
                low = Math.Min(low, x);
                high = Math.Max(high, x);
            }
        }
        return low <= high ? (low, high) : null;
    }

    // The position of x among the cell centers: the cell with index c has its center at left + (c + 0.5) * cellMm.
    private static double CellAt(double x, double left, double cellMm) => (x - left) / cellMm - 0.5;

    // The first cell whose center is at or after x.
    private static int CellAtOrAfter(double x, double left, double cellMm) => ToIndex(Math.Ceiling(CellAt(x, left, cellMm)));

    // The first cell whose center is after x.
    private static int CellAfter(double x, double left, double cellMm) => ToIndex(Math.Floor(CellAt(x, left, cellMm)) + 1);

    // Clamped to a range an int holds, so a far span cannot overflow the conversion.
    private static int ToIndex(double index) => (int)Math.Clamp(index, -1e9, 1e9);

    private static void AddRange(List<(int From, int To)> ranges, int from, int to)
    {
        if (from < to)
            ranges.Add((from, to));
    }

    // The cells in both lists of sorted, disjoint ranges.
    private static List<(int From, int To)> Intersect(List<(int From, int To)> a, List<(int From, int To)> b)
    {
        var both = new List<(int From, int To)>();
        int i = 0;
        int j = 0;
        while (i < a.Count && j < b.Count)
        {
            AddRange(both, Math.Max(a[i].From, b[j].From), Math.Min(a[i].To, b[j].To));
            if (a[i].To < b[j].To)
                i++;
            else
                j++;
        }
        return both;
    }

    // The ranges of a sorted list, with the touching ones joined into one run.
    private static List<(int From, int To)> Joined(List<(int From, int To)> ranges)
    {
        var joined = new List<(int From, int To)>();
        foreach ((int from, int to) in ranges)
        {
            if (joined.Count > 0 && joined[^1].To == from)
                joined[^1] = (joined[^1].From, to);
            else
                joined.Add((from, to));
        }
        return joined;
    }

    // The x of each crossing of the line at y with an edge of the closed polygons, computed as Contains computes it. The crossings of all
    // the polygons are listed together, so the sorted pairs of crossings give the even-odd cells of all of them.
    private static void Crossings((double X, double Y)[][] polygons, double y, List<double> crossings)
    {
        crossings.Clear();
        foreach ((double X, double Y)[] points in polygons)
        {
            for (int i = 0, j = points.Length - 1; i < points.Length; j = i++)
            {
                (double xi, double yi) = points[i];
                (double xj, double yj) = points[j];
                if ((yi > y) != (yj > y))
                    crossings.Add((xj - xi) * (y - yi) / (yj - yi) + xi);
            }
        }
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
