// The clip of a closed polygon to a rectangle (Sutherland-Hodgman). The drawn shapes of a stage are cut to the visible part of it, so
// their size stays bounded at any zoom. The coordinates are in the units of the polygon. Pure: no UI and no state.
using System;
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StageClip
{
    // The polygon cut to the rectangle with x from left to right and y from bottom to top, where bottom is the smaller y. The points on
    // an edge are kept. A polygon with fewer than three points gives an empty list. The result can have fewer than three points when the
    // polygon only touches the rectangle, so the caller checks the count.
    internal static List<Point> ToRect(IReadOnlyList<Point> polygon, double left, double bottom, double right, double top)
    {
        if (polygon.Count < 3)
            return new List<Point>();
        List<Point> result = ClipHalf(polygon, p => p.X >= left, (a, b) => CutX(a, b, left));
        result = ClipHalf(result, p => p.X <= right, (a, b) => CutX(a, b, right));
        result = ClipHalf(result, p => p.Y >= bottom, (a, b) => CutY(a, b, bottom));
        return ClipHalf(result, p => p.Y <= top, (a, b) => CutY(a, b, top));
    }

    // One pass of the clip: the points of the closed polygon inside the half-plane, with the crossing of each edge that leaves it or enters it.
    private static List<Point> ClipHalf(IReadOnlyList<Point> input, Func<Point, bool> inside, Func<Point, Point, Point> cut)
    {
        var output = new List<Point>();
        for (int i = 0; i < input.Count; i++)
        {
            Point current = input[i];
            Point previous = input[(i + input.Count - 1) % input.Count];
            bool currentIn = inside(current);
            bool previousIn = inside(previous);
            if (currentIn)
            {
                if (!previousIn)
                    output.Add(cut(previous, current));
                output.Add(current);
            }
            else if (previousIn)
            {
                output.Add(cut(previous, current));
            }
        }
        return output;
    }

    // The point where the edge from a to b crosses the vertical line x. The edge crosses it, so a.X differs from b.X.
    private static Point CutX(Point a, Point b, double x)
    {
        double t = (x - a.X) / (b.X - a.X);
        return new Point(x, a.Y + t * (b.Y - a.Y));
    }

    // The point where the edge from a to b crosses the horizontal line y. The edge crosses it, so a.Y differs from b.Y.
    private static Point CutY(Point a, Point b, double y)
    {
        double t = (y - a.Y) / (b.Y - a.Y);
        return new Point(a.X + t * (b.X - a.X), y);
    }
}
