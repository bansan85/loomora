// Miniatures of the four placements of the nails, in a 36 × 36 square. Each dot is a nail.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class PlacementIcons
{
    // The drawing of placement index (the order of the radio buttons of the placement).
    public static Geometry Draw(int placement)
    {
        List<Point> nails = placement switch
        {
            0 => Outline(),
            1 => Edges(),
            2 => Darkness(),
            _ => Mesh(),
        };
        GeometryGroup group = new GeometryGroup();
        foreach (Point nail in nails)
            group.Children.Add(new EllipseGeometry { Center = nail, RadiusX = 1.6, RadiusY = 1.6 });
        return group;
    }

    // Evenly along the outline: twelve nails at the same distance on a circle.
    private static List<Point> Outline()
    {
        List<Point> nails = new List<Point>();
        for (int i = 0; i < 12; i++)
        {
            double t = 2 * Math.PI * i / 12;
            nails.Add(new Point(18 + 13 * Math.Cos(t), 18 + 13 * Math.Sin(t)));
        }
        return nails;
    }

    // Along the strong edges: the nails follow one curve of the picture, such as a silhouette.
    private static List<Point> Edges()
    {
        List<Point> nails = new List<Point>();
        for (int i = 0; i <= 12; i++)
        {
            double x = 4 + 28 * i / 12.0;
            nails.Add(new Point(x, 18 + 8 * Math.Sin((x - 4) / 28 * 2 * Math.PI)));
        }
        return nails;
    }

    // Denser where the picture is darker: the nails are closer on the right, where the darkness is.
    private static List<Point> Darkness()
    {
        List<Point> nails = new List<Point>();
        for (int i = 0; i < 10; i++)
        {
            double x = 4 + 28 * Math.Sqrt((i + 0.5) / 10);
            nails.Add(new Point(x, 12));
            nails.Add(new Point(x, 18));
            nails.Add(new Point(x, 24));
        }
        return nails;
    }

    // Structured inner mesh: a regular grid of nails inside the shape.
    private static List<Point> Mesh()
    {
        List<Point> nails = new List<Point>();
        for (int i = 0; i < 4; i++)
        {
            for (int j = 0; j < 4; j++)
                nails.Add(new Point(6 + 8 * i, 6 + 8 * j));
        }
        return nails;
    }
}
