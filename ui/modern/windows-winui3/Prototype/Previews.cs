// Drawings shared by the previews and the thumbnails of the prototype. The outlines are resolved by the backend
// (SupportStore.Resolve); this file only places them in a square.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Prototype.Pages;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class Previews
{
    // The box a support takes inside a square preview of side size: the support's proportions, centred.
    public static Rect FitBox(double widthMm, double heightMm, double size)
    {
        double aspect = widthMm / heightMm;
        double width = size * Math.Min(1, aspect);
        double height = size * Math.Min(1, 1 / aspect);
        return new Rect((size - width) / 2, (size - height) / 2, width, height);
    }

    // The nails as small dots on the preview square of side size (px), at their positions in mm from the
    // top left corner of a frame of widthMm × heightMm. The same drawing is used by the layout preview and by the thumbnails.
    public static Geometry NailDots(double widthMm, double heightMm, IEnumerable<NailEntry> nails, double size)
    {
        GeometryGroup group = new GeometryGroup();
        Rect box = FitBox(widthMm, heightMm, size);
        double radius = Math.Max(1, size / 120);
        foreach (NailEntry nail in nails)
        {
            double x = box.X + nail.X / widthMm * box.Width;
            double y = box.Y + nail.Y / heightMm * box.Height;
            group.Children.Add(new EllipseGeometry { Center = new Point(x, y), RadiusX = radius, RadiusY = radius });
        }
        return group;
    }

    // Dots along an outline (the closed polyline the backend resolves: flat x, y pairs in mm, or null when there is
    // none), for a thumbnail of a layout that has no nails: about 24 dots.
    public static Geometry OutlineDots(double[]? outline, double size)
    {
        GeometryGroup group = new GeometryGroup();
        PointCollection? points = outline == null ? null : SupportPoints.Fit(outline, size);
        if (points == null)
            return group;
        double radius = Math.Max(1, size / 120);
        int step = Math.Max(1, points.Count / 24);
        for (int i = 0; i < points.Count; i += step)
            group.Children.Add(new EllipseGeometry { Center = points[i], RadiusX = radius, RadiusY = radius });
        return group;
    }
}
