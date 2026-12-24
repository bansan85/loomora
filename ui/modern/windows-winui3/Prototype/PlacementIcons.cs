// Miniatures of the placements of the nails, in a 36 × 36 square: 0 outline, 1 edge, 2 density, 3 grid, 4 motif, 5 grid following
// the contours. The square is the support (the frame of the icon), the black circle is the shape of the image in Fill (FixedSetFill
// draws no shape), and the dots are the nails at the place of their placement (y down).
using System;
using System.Collections.Generic;
using Microsoft.UI;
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

    // The shape of the image: a black circle at the centre of the support.
    private static readonly Point Centre = new Point(18, 18);
    private const double ShapeRadius = 11;

    // The radius of a nail (px). A fixed nail set draws its nails at FixedSetNailRadius, twice as large.
    internal const double NailRadius = 1.6;
    internal const double FixedSetNailRadius = 2 * NailRadius;

    // Draws the icon of a placement index (the order of the radio buttons) in the canvas of its icon: the support, the
    // shape and the nails. The support has no fill here, so its outline is the default one of DrawingStyle. The nails take the
    // nailing area colour (DrawingStyle.NailingAreaColor). The shape keeps black.
    public static void Fill(Canvas icon, int placement)
    {
        icon.Children.Clear();
        icon.Children.Add(SupportPath());
        icon.Children.Add(new Path
        {
            Data = new EllipseGeometry { Center = Centre, RadiusX = ShapeRadius, RadiusY = ShapeRadius },
            Fill = new SolidColorBrush(Colors.Black),
        });
        icon.Children.Add(NailPath(Nails(placement, NailRadius)));
    }

    // The icon of a fill of a fixed nail set (the Fill dropdown of Fixed nails): the support and its nails, the nails at
    // FixedSetNailRadius, and no shape, because the image is defined later.
    public static void FixedSetFill(Canvas icon, int placement)
    {
        icon.Children.Clear();
        icon.Children.Add(SupportPath());
        icon.Children.Add(NailPath(Nails(placement, FixedSetNailRadius)));
    }

    private static Path SupportPath() => new Path
    {
        Data = new RectangleGeometry { Rect = new Rect(Left, Top, Side, Side) },
        Stroke = DrawingStyle.SupportOutlineDefault,
        StrokeThickness = DrawingStyle.SupportThickness,
    };

    private static Path NailPath(Geometry nails) => new Path
    {
        Data = nails,
        Fill = new SolidColorBrush(DrawingStyle.NailingAreaColor),
    };

    private static Geometry Nails(int placement, double radius)
    {
        GeometryGroup group = new GeometryGroup();
        foreach (Point nail in NailPoints(placement))
            group.Children.Add(new EllipseGeometry { Center = nail, RadiusX = radius, RadiusY = radius });
        return group;
    }

    // The centres of the nails of a placement index (0 to 5, see the header). Any other index is a programming error.
    internal static IReadOnlyList<Point> NailPoints(int placement) => placement switch
    {
        0 => OnFrame(),
        1 => OnShape(),
        2 => Density(),
        3 => Mesh(),
        4 => Hatching(),
        5 => Contours(),
        _ => throw new ArgumentOutOfRangeException(nameof(placement), placement, "There are six placement icons."),
    };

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

    // Denser where the image is darker: seven nails inside the black shape, three on the white support.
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

    // Along hatching lines across the shape: three lines at 45 degrees, a nail every 4 px on each, kept inside the shape.
    private static List<Point> Hatching()
    {
        var nails = new List<Point>();
        foreach (double across in new[] { -6.0, 0, 6.0 })
        {
            foreach (double along in new[] { -8.0, -4.0, 0, 4.0, 8.0 })
            {
                // `across` is the offset between two lines and `along` the step on a line. The lines run from the lower left to the upper right.
                if (Math.Sqrt(across * across + along * along) > ShapeRadius - 1.5)
                    continue;
                nails.Add(new Point(Centre.X + (across + along) / Math.Sqrt(2), Centre.Y + (across - along) / Math.Sqrt(2)));
            }
        }
        return nails;
    }

    // Along the contours of the shape: two rings inside it, 12 nails on the outer one and 6 on the inner one, at the same angles.
    private static List<Point> Contours()
    {
        var nails = new List<Point>();
        AddRing(nails, 8.5, 12);
        AddRing(nails, 4.25, 6);
        return nails;
    }

    private static void AddRing(List<Point> nails, double radius, int count)
    {
        for (int i = 0; i < count; i++)
            nails.Add(OnCircle(radius, 2 * Math.PI * i / count));
    }

    // The point at an angle of the circle around the centre, with y up (the frame of the nails): the screen y is taken
    // downwards.
    private static Point OnCircle(double radius, double angle)
    {
        return new Point(Centre.X + radius * Math.Cos(angle), Centre.Y - radius * Math.Sin(angle));
    }
}
