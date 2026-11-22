// Drawings shared by the previews and the thumbnails of the prototype.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class Previews
{
    // The nails as small dots on the preview square of side size (px), at their positions in mm from the
    // top left corner of a frame of widthMm × heightMm. The same drawing is used by the layout preview and by the thumbnails.
    public static Geometry NailDots(double widthMm, double heightMm, IEnumerable<NailEntry> nails, double size)
    {
        GeometryGroup group = new GeometryGroup();
        Rect box = ShapeOutline.FitBox(widthMm, heightMm, size);
        double radius = Math.Max(1, size / 120);
        foreach (NailEntry nail in nails)
        {
            double x = box.X + nail.X / widthMm * box.Width;
            double y = box.Y + nail.Y / heightMm * box.Height;
            group.Children.Add(new EllipseGeometry { Center = new Point(x, y), RadiusX = radius, RadiusY = radius });
        }
        return group;
    }

    // Dots along the outline of a shape, for a thumbnail of a layout that has no nails: about 24 dots.
    public static Geometry OutlineDots(string shape, double widthMm, double heightMm, double size)
    {
        GeometryGroup group = new GeometryGroup();
        PointCollection? outline = ShapeOutline.Points(shape, widthMm, heightMm, size);
        if (outline == null)
            return group;
        double radius = Math.Max(1, size / 120);
        int step = Math.Max(1, outline.Count / 24);
        for (int i = 0; i < outline.Count; i += step)
            group.Children.Add(new EllipseGeometry { Center = outline[i], RadiusX = radius, RadiusY = radius });
        return group;
    }
}
