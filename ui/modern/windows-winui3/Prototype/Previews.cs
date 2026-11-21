// Drawings shared by the previews and the thumbnails of the prototype.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class Previews
{
    // The nails as small dots on the preview square of side size (px), at their positions in mm from the
    // top left corner of the support. The same drawing is used by the layout preview and by the list thumbnails.
    public static Geometry NailDots(SupportRow support, IEnumerable<NailEntry> nails, double size)
    {
        GeometryGroup group = new GeometryGroup();
        Rect box = ShapeOutline.FitBox(support.WidthMm, support.HeightMm, size);
        double radius = Math.Max(1, size / 120);
        foreach (NailEntry nail in nails)
        {
            double x = box.X + nail.X / support.WidthMm * box.Width;
            double y = box.Y + nail.Y / support.HeightMm * box.Height;
            group.Children.Add(new EllipseGeometry { Center = new Point(x, y), RadiusX = radius, RadiusY = radius });
        }
        return group;
    }
}
