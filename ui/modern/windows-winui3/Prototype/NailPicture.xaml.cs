// The picture of the workshop: the support with its nails, the current nail and the thread (NailPicture.xaml).
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

public sealed partial class NailPicture : UserControl
{
    private const double Side = 240;

    public static readonly DependencyProperty SupportProperty =
        DependencyProperty.Register(nameof(Support), typeof(SupportRow), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty NailsProperty =
        DependencyProperty.Register(nameof(Nails), typeof(IReadOnlyList<NailRow>), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty CurrentProperty =
        DependencyProperty.Register(nameof(Current), typeof(NailRow), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty PreviousProperty =
        DependencyProperty.Register(nameof(Previous), typeof(NailRow), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    // 1 shows the whole support; more than 1 zooms on the current nail.
    public static readonly DependencyProperty ZoomProperty =
        DependencyProperty.Register(nameof(Zoom), typeof(double), typeof(NailPicture),
            new PropertyMetadata(1.0, OnChanged));

    public NailPicture()
    {
        InitializeComponent();
        Stage.Clip = new RectangleGeometry { Rect = new Rect(0, 0, Side, Side) };
    }

    internal SupportRow? Support
    {
        get => (SupportRow?)GetValue(SupportProperty);
        set => SetValue(SupportProperty, value);
    }

    internal IReadOnlyList<NailRow>? Nails
    {
        get => (IReadOnlyList<NailRow>?)GetValue(NailsProperty);
        set => SetValue(NailsProperty, value);
    }

    internal NailRow? Current
    {
        get => (NailRow?)GetValue(CurrentProperty);
        set => SetValue(CurrentProperty, value);
    }

    internal NailRow? Previous
    {
        get => (NailRow?)GetValue(PreviousProperty);
        set => SetValue(PreviousProperty, value);
    }

    public double Zoom
    {
        get => (double)GetValue(ZoomProperty);
        set => SetValue(ZoomProperty, value);
    }

    private static void OnChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
    {
        if (d is NailPicture picture)
            picture.Render();
    }

    // Draws the picture. The support is fitted in the square as in the previews; a nail is at its position in mm.
    private void Render()
    {
        if (Stage == null || Support == null || Nails == null || Current == null)
            return;

        double width = Support.WidthMm;
        double height = Support.HeightMm;
        Rect box = ShapeOutline.FitBox(width, height, Side);
        double scaleX = box.Width / width;
        double scaleY = box.Height / height;
        bool zoomed = Zoom > 1;

        // A point in mm, in the square. When zoomed, the current nail is at the centre.
        Point Base(double x, double y) => new Point(box.X + x * scaleX, box.Y + y * scaleY);
        Point current = Base(Current.X, Current.Y);
        Point Screen(Point p) => zoomed
            ? new Point(Side / 2 + (p.X - current.X) * Zoom, Side / 2 + (p.Y - current.Y) * Zoom)
            : p;

        // The outline, the nails and the thread are drawn at a constant size on screen, whatever the zoom.
        PointCollection? outline = ShapeOutline.Points(Support.Shape, width, height, Side);
        PointCollection outlinePoints = new PointCollection();
        if (outline != null)
        {
            foreach (Point p in outline)
                outlinePoints.Add(Screen(p));
        }
        OutlineShape.Points = outlinePoints;

        double nailRadius = zoomed ? 2.5 : 1.2;
        GeometryGroup dots = new GeometryGroup();
        foreach (NailRow nail in Nails)
        {
            Point p = Screen(Base(nail.X, nail.Y));
            if (p.X < -nailRadius || p.Y < -nailRadius || p.X > Side + nailRadius || p.Y > Side + nailRadius)
                continue;
            dots.Children.Add(new EllipseGeometry { Center = p, RadiusX = nailRadius, RadiusY = nailRadius });
        }
        NailDots.Data = dots;

        Point now = Screen(current);
        double currentRadius = zoomed ? 7 : 4.5;
        CurrentNail.Width = currentRadius * 2;
        CurrentNail.Height = currentRadius * 2;
        Canvas.SetLeft(CurrentNail, now.X - currentRadius);
        Canvas.SetTop(CurrentNail, now.Y - currentRadius);

        // The thread comes from the previous nail; the arrow points where the thread goes, from the current nail.
        if (Previous == null)
        {
            ThreadLine.Data = null;
            ArrowHead.Points = new PointCollection();
            return;
        }

        Point before = Screen(Base(Previous.X, Previous.Y));
        ThreadLine.Data = new LineGeometry { StartPoint = before, EndPoint = now };

        double dx = now.X - before.X;
        double dy = now.Y - before.Y;
        double length = Math.Sqrt(dx * dx + dy * dy);
        if (length == 0)
        {
            ArrowHead.Points = new PointCollection();
            return;
        }
        double ux = dx / length;
        double uy = dy / length;
        double px = -uy;
        double py = ux;
        double start = currentRadius + 3;
        double tip = start + (zoomed ? 14 : 10);
        double half = zoomed ? 6 : 4;
        ArrowHead.Points = new PointCollection
        {
            new Point(now.X + ux * tip, now.Y + uy * tip),
            new Point(now.X + ux * start + px * half, now.Y + uy * start + py * half),
            new Point(now.X + ux * start - px * half, now.Y + uy * start - py * half),
        };
    }
}
