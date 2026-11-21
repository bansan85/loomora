// Outlines of the support shapes, drawn as polygons for the previews. Formulas follow §3.2 of the
// requirements (heart, drop, star, clover); the crescent is the difference of two circles.
// A free silhouette has no outline here: it comes from an SVG, which the prototype does not read.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class ShapeOutline
{
    private const int Samples = 96;

    // The box the shape takes inside a square preview of side size: the support's proportions, centred.
    public static Rect FitBox(double widthMm, double heightMm, double size)
    {
        double aspect = widthMm / heightMm;
        double width = size * Math.Min(1, aspect);
        double height = size * Math.Min(1, 1 / aspect);
        return new Rect((size - width) / 2, (size - height) / 2, width, height);
    }

    // Outline in pixels of the preview square, or null when the shape has no outline in the prototype.
    public static PointCollection? Points(string shape, double widthMm, double heightMm, double size)
    {
        List<Point>? natural = Natural(shape);
        if (natural == null || natural.Count < 3)
            return null;

        double minX = double.MaxValue, maxX = double.MinValue, minY = double.MaxValue, maxY = double.MinValue;
        foreach (Point p in natural)
        {
            minX = Math.Min(minX, p.X);
            maxX = Math.Max(maxX, p.X);
            minY = Math.Min(minY, p.Y);
            maxY = Math.Max(maxY, p.Y);
        }

        Rect box = FitBox(widthMm, heightMm, size);
        PointCollection points = new PointCollection();
        foreach (Point p in natural)
        {
            points.Add(new Point(
                box.X + (p.X - minX) / (maxX - minX) * box.Width,
                box.Y + (p.Y - minY) / (maxY - minY) * box.Height));
        }
        return points;
    }

    // Points in the shape's own units, with y pointing down (screen coordinates).
    private static List<Point>? Natural(string shape)
    {
        List<Point> points = new List<Point>();
        switch (shape)
        {
            case "Circle":
            case "Ellipse":
                for (int i = 0; i < Samples; i++)
                {
                    double t = 2 * Math.PI * i / Samples;
                    points.Add(new Point(Math.Cos(t), Math.Sin(t)));
                }
                return points;

            case "Rectangle":
            case "Square":
            case "Box":
                points.Add(new Point(-1, -1));
                points.Add(new Point(1, -1));
                points.Add(new Point(1, 1));
                points.Add(new Point(-1, 1));
                return points;

            case "Regular polygon":
                for (int i = 0; i < 5; i++)
                {
                    double t = -Math.PI / 2 + 2 * Math.PI * i / 5;
                    points.Add(new Point(Math.Cos(t), Math.Sin(t)));
                }
                return points;

            case "Heart":
                // x = 16 sin³t, y = 13 cos t − 5 cos 2t − 2 cos 3t − cos 4t (y up in the formula, so flipped).
                for (int i = 0; i < Samples; i++)
                {
                    double t = 2 * Math.PI * i / Samples;
                    double x = 16 * Math.Pow(Math.Sin(t), 3);
                    double y = 13 * Math.Cos(t) - 5 * Math.Cos(2 * t) - 2 * Math.Cos(3 * t) - Math.Cos(4 * t);
                    points.Add(new Point(x, -y));
                }
                return points;

            case "Drop":
                // x = a cos t, y = b sin t · sin(t/2) with a = b = 1.
                for (int i = 0; i < Samples; i++)
                {
                    double t = 2 * Math.PI * i / Samples;
                    points.Add(new Point(Math.Cos(t), -Math.Sin(t) * Math.Sin(t / 2)));
                }
                return points;

            case "Star":
                // Five points: outer radius 1, inner radius 0.5.
                for (int i = 0; i < 10; i++)
                {
                    double radius = i % 2 == 0 ? 1 : 0.5;
                    double t = -Math.PI / 2 + i * Math.PI / 5;
                    points.Add(new Point(radius * Math.Cos(t), radius * Math.Sin(t)));
                }
                return points;

            case "Clover":
                // Polar curve r = cos(3θ).
                for (int i = 0; i < Samples * 2; i++)
                {
                    double t = 2 * Math.PI * i / (Samples * 2);
                    double r = Math.Cos(3 * t);
                    points.Add(new Point(r * Math.Cos(t), r * Math.Sin(t)));
                }
                return points;

            case "Crescent moon":
                return Crescent();

            default:
                return null;
        }
    }

    // Circle of radius 1 at the origin, minus a circle of radius 0.8 centred at (0.5, 0).
    private static List<Point> Crescent()
    {
        const double innerRadius = 0.8;
        const double innerCentre = 0.5;

        List<Point> outerRing = new List<Point>();
        List<bool> outerKept = new List<bool>();
        for (int i = 0; i < Samples; i++)
        {
            double t = 2 * Math.PI * i / Samples;
            Point p = new Point(Math.Cos(t), Math.Sin(t));
            outerRing.Add(p);
            outerKept.Add(Distance(p, new Point(innerCentre, 0)) >= innerRadius);
        }

        List<Point> innerRing = new List<Point>();
        List<bool> innerKept = new List<bool>();
        for (int i = 0; i < Samples; i++)
        {
            double t = 2 * Math.PI * i / Samples;
            Point p = new Point(innerCentre + innerRadius * Math.Cos(t), innerRadius * Math.Sin(t));
            innerRing.Add(p);
            innerKept.Add(Distance(p, new Point(0, 0)) <= 1);
        }

        // The outer arc, then the inner arc walked back from its end: the outline of the crescent.
        List<Point> outline = Arc(outerRing, outerKept);
        List<Point> inner = Arc(innerRing, innerKept);
        if (outline.Count == 0 || inner.Count == 0)
            return outline;
        Point end = outline[outline.Count - 1];
        if (Distance(inner[0], end) > Distance(inner[inner.Count - 1], end))
            inner.Reverse();
        outline.AddRange(inner);
        return outline;
    }

    // The contiguous run of kept points of a closed ring, in ring order, starting at its first kept point.
    private static List<Point> Arc(List<Point> ring, List<bool> kept)
    {
        List<Point> arc = new List<Point>();
        int n = ring.Count;
        int start = -1;
        for (int i = 0; i < n; i++)
        {
            if (kept[i] && !kept[(i - 1 + n) % n])
            {
                start = i;
                break;
            }
        }
        if (start < 0)
            return arc;
        for (int k = 0; k < n; k++)
        {
            int i = (start + k) % n;
            if (!kept[i])
                break;
            arc.Add(ring[i]);
        }
        return arc;
    }

    private static double Distance(Point a, Point b)
    {
        return Math.Sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));
    }
}
