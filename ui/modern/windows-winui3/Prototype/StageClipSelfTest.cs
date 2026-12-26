// The checks of the clip of a polygon to a rectangle (StageClip.ToRect) that need no UI: a square inside the rectangle comes back
// unchanged, a square outside it is removed, a square that crosses the edges keeps the part inside (area 50), a triangle keeps only
// the points inside the square, and fewer than three points give nothing. Called by Settings.SelfTest. Each failing check is added
// to the list as a sentence.
using System;
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StageClipSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckInside(failures);
        CheckOutside(failures);
        CheckCrossing(failures);
        CheckTriangle(failures);
        CheckFewerThanThree(failures);
    }

    // A square inside the rectangle (0 to 10 on both axes) comes back with the same four points in the same order.
    private static void CheckInside(List<string> failures)
    {
        var square = new List<Point> { new(1, 1), new(2, 1), new(2, 2), new(1, 2) };
        List<Point> clipped = StageClip.ToRect(square, 0, 0, 10, 10);
        Expect(failures, SameOrder(clipped, square), "a square inside the rectangle must come back with the same points in the same order");
    }

    // A square from x 20 to 30 lies outside the rectangle (0 to 10): nothing is left.
    private static void CheckOutside(List<string> failures)
    {
        var square = new List<Point> { new(20, 1), new(30, 1), new(30, 2), new(20, 2) };
        Expect(failures, StageClip.ToRect(square, 0, 0, 10, 10).Count == 0, "a square outside the rectangle must give an empty list");
    }

    // A square from -5 to 5 clipped to x 0 to 10 and y -10 to 10 keeps the part with x from 0 to 5: 5 by 10, an area of 50 mm2.
    private static void CheckCrossing(List<string> failures)
    {
        var square = new List<Point> { new(-5, -5), new(5, -5), new(5, 5), new(-5, 5) };
        List<Point> clipped = StageClip.ToRect(square, 0, -10, 10, 10);
        bool inside = clipped.TrueForAll(p => p.X >= 0 && p.X <= 10 && p.Y >= -10 && p.Y <= 10);
        Expect(failures, inside && Math.Abs(Area(clipped) - 50) < 1e-9, "a square crossing the edges must keep its part inside, of area 50 mm2");
    }

    // A triangle with corners (0, -20), (20, 0) and (0, 20) crosses the 10 mm square around the origin: the part inside is kept,
    // every point lies inside the square, and the result is not empty.
    private static void CheckTriangle(List<string> failures)
    {
        var triangle = new List<Point> { new(0, -20), new(20, 0), new(0, 20) };
        List<Point> clipped = StageClip.ToRect(triangle, -10, -10, 10, 10);
        bool inside = clipped.TrueForAll(p => Math.Abs(p.X) <= 10 && Math.Abs(p.Y) <= 10);
        Expect(failures, clipped.Count > 0 && inside, "a triangle crossing the square must keep only the points inside it");
    }

    // Two points, or none, make no polygon: the result is empty.
    private static void CheckFewerThanThree(List<string> failures)
    {
        var line = new List<Point> { new(1, 1), new(2, 2) };
        bool none = StageClip.ToRect(line, 0, 0, 10, 10).Count == 0 && StageClip.ToRect(new List<Point>(), 0, 0, 10, 10).Count == 0;
        Expect(failures, none, "fewer than three points must give an empty list");
    }

    // True when both lists hold the same points, in the same order.
    private static bool SameOrder(IReadOnlyList<Point> a, IReadOnlyList<Point> b)
    {
        if (a.Count != b.Count)
            return false;
        for (int i = 0; i < a.Count; i++)
            if (a[i].X != b[i].X || a[i].Y != b[i].Y)
                return false;
        return true;
    }

    // The area of a closed polygon (shoelace formula), in the square units of its points.
    private static double Area(IReadOnlyList<Point> polygon)
    {
        double twice = 0;
        for (int i = 0; i < polygon.Count; i++)
        {
            Point a = polygon[i];
            Point b = polygon[(i + 1) % polygon.Count];
            twice += a.X * b.Y - b.X * a.Y;
        }
        return Math.Abs(twice) / 2;
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("stage clip, " + what);
    }
}
