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
    // The box a support takes inside a square preview of side size: the support's proportions, centered.
    public static Rect FitBox(double widthMm, double heightMm, double size)
    {
        double aspect = widthMm / heightMm;
        double width = size * Math.Min(1, aspect);
        double height = size * Math.Min(1, 1 / aspect);
        return new Rect((size - width) / 2, (size - height) / 2, width, height);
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
