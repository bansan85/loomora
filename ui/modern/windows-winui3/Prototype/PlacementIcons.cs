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
            nails.Add(OnCircle(13, t));
        }
        return nails;
    }

    // Along the strong edges: twelve nails on the circle, denser towards the top. Angles in degrees, y up as the layouts
    // (the nails' own frame): 90 is the top.
    private static readonly double[] EdgeAngles = { 225, 260, 295, 330, 0, 15, 45, 75, 105, 135, 165, 180 };

    private static List<Point> Edges()
    {
        List<Point> nails = new List<Point>();
        foreach (double degrees in EdgeAngles)
            nails.Add(OnCircle(13, degrees * Math.PI / 180));
        return nails;
    }

    // Denser where the picture is darker: the edge nails, and inside them a second ring with the same density.
    private static readonly double[] InnerAngles = { 30, 60, 90, 120, 150, 210, 270, 330 };

    private static List<Point> Darkness()
    {
        List<Point> nails = Edges();
        foreach (double degrees in InnerAngles)
            nails.Add(OnCircle(6.5, degrees * Math.PI / 180));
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

    // The point at an angle of the circle around the centre of the square, with y up (the frame of the nails): the screen
    // y is taken downwards.
    private static Point OnCircle(double radius, double angle)
    {
        return new Point(18 + radius * Math.Cos(angle), 18 - radius * Math.Sin(angle));
    }
}
