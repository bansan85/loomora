// Miniatures of the four placements of the nails, in a 36 × 36 square. The square is the support (the frame of the icon), the
// black circle is the shape of the picture and is the same in the four, and the dots are the nails at the place of their
// placement (y down).
using System;
using System.Collections.Generic;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class PlacementIcons
{
    // The support: a square that is the frame of the icon, one pixel inside its edges.
    private const double Left = 1;
    private const double Top = 1;
    private const double Side = 34;

    // The shape of the picture: a black circle at the centre of the support.
    private static readonly Point Centre = new Point(18, 18);
    private const double ShapeRadius = 11;

    private const double NailRadius = 1.6;

    // Draws the icon of a placement index (the order of the radio buttons) in the canvas of its icon: the support, the
    // shape and the nails. The nails take the accent colour of the theme; the support and the shape keep theirs.
    public static void Fill(Canvas icon, int placement)
    {
        icon.Children.Clear();
        icon.Children.Add(new Path
        {
            Data = new RectangleGeometry { Rect = new Rect(Left, Top, Side, Side) },
            Stroke = new SolidColorBrush(Colors.Gray),
            StrokeThickness = 1,
        });
        icon.Children.Add(new Path
        {
            Data = new EllipseGeometry { Center = Centre, RadiusX = ShapeRadius, RadiusY = ShapeRadius },
            Fill = new SolidColorBrush(Colors.Black),
        });
        icon.Children.Add(new Path
        {
            Data = Nails(placement),
            Fill = (Brush)Application.Current.Resources["AccentFillColorDefaultBrush"],
        });
    }

    private static Geometry Nails(int placement)
    {
        List<Point> nails = placement switch
        {
            0 => OnFrame(),
            1 => OnShape(),
            2 => Density(),
            _ => Mesh(),
        };
        GeometryGroup group = new GeometryGroup();
        foreach (Point nail in nails)
            group.Children.Add(new EllipseGeometry { Center = nail, RadiusX = NailRadius, RadiusY = NailRadius });
        return group;
    }

    // Evenly along the outline of the support: sixteen nails at the same distance along the frame, corners included.
    private static List<Point> OnFrame()
    {
        var nails = new List<Point>();
        double step = 4 * Side / 16;
        for (int i = 0; i < 16; i++)
            nails.Add(OnSquare(i * step));
        return nails;
    }

    // The point at a distance t along the frame, from its top left corner, clockwise.
    private static Point OnSquare(double t)
    {
        if (t < Side)
            return new Point(Left + t, Top);
        if (t < 2 * Side)
            return new Point(Left + Side, Top + (t - Side));
        if (t < 3 * Side)
            return new Point(Left + Side - (t - 2 * Side), Top + Side);
        return new Point(Left, Top + Side - (t - 3 * Side));
    }

    // Along the contour of the shape: twelve nails at the same angle on its circle.
    private static List<Point> OnShape()
    {
        var nails = new List<Point>();
        for (int i = 0; i < 12; i++)
            nails.Add(OnCircle(ShapeRadius, 2 * Math.PI * i / 12));
        return nails;
    }

    // Denser where the picture is darker: seven nails inside the black shape, three on the white support.
    private static List<Point> Density()
    {
        var nails = new List<Point> { Centre };
        for (int i = 0; i < 6; i++)
            nails.Add(OnCircle(5.5, 2 * Math.PI * i / 6));
        nails.Add(new Point(6, 6));
        nails.Add(new Point(30, 6));
        nails.Add(new Point(18, 31));
        return nails;
    }

    // In a regular grid across the support: four rows of four nodes, the nodes of the frame included.
    private static List<Point> Mesh()
    {
        var nails = new List<Point>();
        for (int i = 0; i < 4; i++)
        {
            for (int j = 0; j < 4; j++)
                nails.Add(new Point(Left + i * Side / 3, Top + j * Side / 3));
        }
        return nails;
    }

    // The point at an angle of the circle around the centre, with y up (the frame of the nails): the screen y is taken
    // downwards.
    private static Point OnCircle(double radius, double angle)
    {
        return new Point(Centre.X + radius * Math.Cos(angle), Centre.Y - radius * Math.Sin(angle));
    }
}
