// Outlines of the support shapes, drawn as polygons for the previews. The parameters are in ShapeDetails
// (Shape details of a support); the formulas follow §3.2 of the requirements. A free silhouette has no outline
// here: it comes from an SVG, which the prototype does not read.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The parameters of the shapes. Each shape reads only its own; the others ignore them.
internal sealed record ShapeDetails(
    int Sides = 5,                // regular polygon: 3 to 12
    int Points = 5,               // star: 4 to 12
    double InnerPercent = 50,     // star: inner radius, % of the outer radius
    int Petals = 3,               // clover: k of r = a·cos(kθ) or a·sin(kθ), 3 to 5
    bool Sine = false,            // clover: sin(kθ) instead of cos(kθ)
    double CrescentPercent = 80,  // crescent: radius of the inner circle, % of the outer radius
    double OffsetPercent = 50,    // crescent: offset of the inner circle, % of the outer radius
    double CornerPercent = 0,     // rectangle, square: corner radius, % of the shorter side (0 to 50)
    double Exponent = 1);         // drop: m of y = b·sin t·sin^m(t/2)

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

    // The shapes drawn in a square of the shorter side: a circle is never an ellipse.
    public static bool IsRegular(string shape)
    {
        return shape is "Circle" or "Square" or "Regular polygon" or "Star" or "Crescent moon";
    }

    // The side, in mm, that the outline of a shape fits in: the shorter side for a regular shape, else the longer one.
    public static double ExtentMm(string shape, double widthMm, double heightMm)
    {
        return IsRegular(shape) ? Math.Min(widthMm, heightMm) : Math.Max(widthMm, heightMm);
    }

    // Pixels per mm of the outline drawn in a square of side size (the same scale as Points, so that a shape and
    // the zones drawn in the same preview keep their sizes relative to each other).
    public static double PixelsPerMm(string shape, double widthMm, double heightMm, double size)
    {
        return size / ExtentMm(shape, widthMm, heightMm);
    }

    // Outline in pixels of the preview square, or null when the shape has no outline in the prototype.
    public static PointCollection? Points(string shape, double widthMm, double heightMm, double size, ShapeDetails? details = null)
    {
        ShapeDetails d = details ?? new ShapeDetails();
        if (IsRegular(shape))
        {
            double side = Math.Min(widthMm, heightMm);
            widthMm = side;
            heightMm = side;
        }

        List<Point>? natural = Natural(shape, widthMm, heightMm, d);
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
    private static List<Point>? Natural(string shape, double widthMm, double heightMm, ShapeDetails d)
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
                return RoundedRectangle(widthMm, heightMm, d.CornerPercent);

            case "Regular polygon":
                for (int i = 0; i < d.Sides; i++)
                {
                    double t = -Math.PI / 2 + 2 * Math.PI * i / d.Sides;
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
                // x = a cos t, y = b sin t · sin^m(t/2) with a = b = 1.
                for (int i = 0; i < Samples; i++)
                {
                    double t = 2 * Math.PI * i / Samples;
                    points.Add(new Point(Math.Cos(t), -Math.Sin(t) * Math.Pow(Math.Sin(t / 2), d.Exponent)));
                }
                return points;

            case "Star":
                // N points, outer radius 1, inner radius InnerPercent % of it.
                double inner = d.InnerPercent / 100;
                for (int i = 0; i < 2 * d.Points; i++)
                {
                    double radius = i % 2 == 0 ? 1 : inner;
                    double t = -Math.PI / 2 + i * Math.PI / d.Points;
                    points.Add(new Point(radius * Math.Cos(t), radius * Math.Sin(t)));
                }
                return points;

            case "Clover":
                // Polar curve r = cos(kθ) or sin(kθ). For odd k the curve closes after θ = π, for even k after 2π:
                // sampling over that period draws each petal once (over 2π, an odd k draws every petal twice).
                double period = d.Petals % 2 == 1 ? Math.PI : 2 * Math.PI;
                for (int i = 0; i < Samples * 2; i++)
                {
                    double t = period * i / (Samples * 2);
                    double r = d.Sine ? Math.Sin(d.Petals * t) : Math.Cos(d.Petals * t);
                    points.Add(new Point(r * Math.Cos(t), r * Math.Sin(t)));
                }
                return points;

            case "Crescent moon":
                return Crescent(d.CrescentPercent / 100, d.OffsetPercent / 100);

            default:
                return null;
        }
    }

    // Rectangle with rounded corners, in mm: the corner radius is a percentage of the shorter side.
    private static List<Point> RoundedRectangle(double width, double height, double cornerPercent)
    {
        double halfWidth = width / 2;
        double halfHeight = height / 2;
        double radius = Math.Clamp(cornerPercent / 100 * Math.Min(width, height), 0, Math.Min(halfWidth, halfHeight));
        List<Point> points = new List<Point>();
        if (radius <= 0)
        {
            points.Add(new Point(-halfWidth, -halfHeight));
            points.Add(new Point(halfWidth, -halfHeight));
            points.Add(new Point(halfWidth, halfHeight));
            points.Add(new Point(-halfWidth, halfHeight));
            return points;
        }

        AddArc(points, halfWidth - radius, -(halfHeight - radius), radius, -Math.PI / 2);
        AddArc(points, halfWidth - radius, halfHeight - radius, radius, 0);
        AddArc(points, -(halfWidth - radius), halfHeight - radius, radius, Math.PI / 2);
        AddArc(points, -(halfWidth - radius), -(halfHeight - radius), radius, Math.PI);
        return points;
    }

    private static void AddArc(List<Point> points, double centreX, double centreY, double radius, double start)
    {
        const int steps = 12;
        for (int i = 0; i <= steps; i++)
        {
            double t = start + Math.PI / 2 * i / steps;
            points.Add(new Point(centreX + radius * Math.Cos(t), centreY + radius * Math.Sin(t)));
        }
    }

    // Circle of radius 1 at the origin, minus a circle of radius innerRadius centred at (offset, 0).
    private static List<Point>? Crescent(double innerRadius, double offset)
    {
        List<Point> outerRing = new List<Point>();
        List<bool> outerKept = new List<bool>();
        for (int i = 0; i < Samples; i++)
        {
            double t = 2 * Math.PI * i / Samples;
            Point p = new Point(Math.Cos(t), Math.Sin(t));
            outerRing.Add(p);
            outerKept.Add(Distance(p, new Point(offset, 0)) >= innerRadius);
        }

        List<Point> innerRing = new List<Point>();
        List<bool> innerKept = new List<bool>();
        for (int i = 0; i < Samples; i++)
        {
            double t = 2 * Math.PI * i / Samples;
            Point p = new Point(offset + innerRadius * Math.Cos(t), innerRadius * Math.Sin(t));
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
