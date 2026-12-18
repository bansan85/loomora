// The picture of the workshop: the support with its nails, the current nail and the thread (NailPicture.xaml).
using System;
using System.Collections.Generic;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

public sealed partial class NailPicture : UserControl
{
    private const double Side = 240;

    // The arc around the current nail is 10 px wider than the red dot: its radius is the dot's radius plus 5 px.
    private const double ArcExtraRadius = 5;

    public static readonly DependencyProperty SupportProperty =
        DependencyProperty.Register(nameof(Support), typeof(FrameInfo), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty NailsProperty =
        DependencyProperty.Register(nameof(Nails), typeof(IReadOnlyList<NailDot>), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty CurrentProperty =
        DependencyProperty.Register(nameof(Current), typeof(NailDot), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty PreviousProperty =
        DependencyProperty.Register(nameof(Previous), typeof(NailDot), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    public static readonly DependencyProperty NextProperty =
        DependencyProperty.Register(nameof(Next), typeof(NailDot), typeof(NailPicture),
            new PropertyMetadata(null, OnChanged));

    // 1 shows the whole support; more than 1 zooms on the current nail.
    public static readonly DependencyProperty ZoomProperty =
        DependencyProperty.Register(nameof(Zoom), typeof(double), typeof(NailPicture),
            new PropertyMetadata(1.0, OnChanged));

    // The colour of the support ("#rrggbb", as SupportStore keeps it): the fill of its outline. SupportStore.DefaultBackground when it
    // is absent or invalid.
    public static readonly DependencyProperty SupportBackgroundProperty =
        DependencyProperty.Register(nameof(SupportBackground), typeof(string), typeof(NailPicture),
            new PropertyMetadata(SupportStore.DefaultBackground, OnChanged));

    // The colour of the current nail, its thread and its arc: the red of the picture, which its caption names.
    private static readonly Windows.UI.Color CurrentNailColour = Windows.UI.Color.FromArgb(255, 0xC4, 0x2B, 0x1C);

    public NailPicture()
    {
        InitializeComponent();
        Stage.Clip = new RectangleGeometry { Rect = new Rect(0, 0, Side, Side) };
        OutlineShape.Stroke = DrawingStyle.SupportOutlineDefault;
        OutlineShape.StrokeThickness = DrawingStyle.SupportThickness;
    }

    internal FrameInfo? Support
    {
        get => (FrameInfo?)GetValue(SupportProperty);
        set => SetValue(SupportProperty, value);
    }

    internal IReadOnlyList<NailDot>? Nails
    {
        get => (IReadOnlyList<NailDot>?)GetValue(NailsProperty);
        set => SetValue(NailsProperty, value);
    }

    internal NailDot? Current
    {
        get => (NailDot?)GetValue(CurrentProperty);
        set => SetValue(CurrentProperty, value);
    }

    internal NailDot? Previous
    {
        get => (NailDot?)GetValue(PreviousProperty);
        set => SetValue(PreviousProperty, value);
    }

    // The nail the thread goes to next: the arc around the current nail ends towards it.
    internal NailDot? Next
    {
        get => (NailDot?)GetValue(NextProperty);
        set => SetValue(NextProperty, value);
    }

    public double Zoom
    {
        get => (double)GetValue(ZoomProperty);
        set => SetValue(ZoomProperty, value);
    }

    public string? SupportBackground
    {
        get => (string?)GetValue(SupportBackgroundProperty);
        set => SetValue(SupportBackgroundProperty, value);
    }

    private static void OnChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
    {
        if (d is NailPicture picture)
            picture.Render();
    }

    // Draws the picture. The support is fitted in the square as in the previews; a nail is at its position in mm.
    private void Render()
    {
        // The colour of the support, as SupportStore keeps it ("#rrggbb"). The outline of the support is named with it, as the
        // layout editor names its outline, and has the id of this picture followed by ".support-outline": the two pictures of
        // the workshop are told apart by it. Set before the early return, as the support colour comes before the current nail.
        string hex = SupportStore.NormaliseColour(SupportBackground) ?? SupportStore.DefaultBackground;
        string pictureId = AutomationProperties.GetAutomationId(this);
        if (pictureId.Length != 0)
            AutomationProperties.SetAutomationId(OutlineShape, pictureId + ".support-outline");
        AutomationProperties.SetName(OutlineShape, "Support outline, solid line, fill " + hex);

        if (Stage == null || Support == null || Nails == null || Current == null)
            return;

        (double width, double height) = NailDot.SizeOf(Support);
        Rect box = Previews.FitBox(width, height, Side);
        double scaleX = box.Width / width;
        double scaleY = box.Height / height;
        bool zoomed = Zoom > 1;

        // A point in mm, in the square. When zoomed, the current nail is at the centre.
        Point Base(double x, double y) => new Point(box.X + x * scaleX, box.Y + y * scaleY);
        Point current = Base(Current.X, Current.Y);
        Point Screen(Point p) => zoomed
            ? new Point(Side / 2 + (p.X - current.X) * Zoom, Side / 2 + (p.Y - current.Y) * Zoom)
            : p;

        // The outline the backend resolves (mm from the centre of the support, y up: +width/2 and height/2 - y bring it to
        // the top left corner the nails are measured from, y down), the nails and the thread are drawn at a constant size on
        // screen, whatever the zoom.
        double[]? outline = Support.Outline.Length >= 6 ? Support.Outline : null;
        PointCollection outlinePoints = new PointCollection();
        if (outline != null)
        {
            for (int i = 0; i + 1 < outline.Length; i += 2)
                outlinePoints.Add(Screen(Base(outline[i] + width / 2, height / 2 - outline[i + 1])));
        }
        // The support area takes its colour. Its outline takes the brush of that colour (DrawingStyle.SupportOutlineBrush), as the
        // support editor draws it.
        Windows.UI.Color fill = Swatch.Of(hex).Color;
        OutlineShape.Fill = new SolidColorBrush(fill);
        OutlineShape.Stroke = DrawingStyle.SupportOutlineBrush(fill);
        OutlineShape.Points = outlinePoints;

        double nailRadius = zoomed ? 2.5 : 1.2;
        GeometryGroup dots = new GeometryGroup();
        // A large layout is drawn from every nth nail on the whole view; the zoom draws the nails around the current one.
        int stride = zoomed ? 1 : Math.Max(1, Nails.Count / 4000);
        for (int index = 0; index < Nails.Count; index += stride)
        {
            NailDot nail = Nails[index];
            Point p = Screen(Base(nail.X, nail.Y));
            if (p.X < -nailRadius || p.Y < -nailRadius || p.X > Side + nailRadius || p.Y > Side + nailRadius)
                continue;
            dots.Children.Add(new EllipseGeometry { Center = p, RadiusX = nailRadius, RadiusY = nailRadius });
        }
        NailDots.Data = dots;

        // The dots keep their colour and size. Their colour is semi-transparent: the colour they show is that colour over the
        // fill. A dot that does not read on the fill (3:1) takes a black or white outline, as the marks do (LayoutDrawing.MarkOutline).
        NailDots.Stroke = LayoutDrawing.MarkOutline(fill, DotColour(fill));
        NailDots.StrokeThickness = 1;

        Point now = Screen(current);
        double currentRadius = zoomed ? 7 : 4.5;
        CurrentNail.Width = currentRadius * 2;
        CurrentNail.Height = currentRadius * 2;
        Canvas.SetLeft(CurrentNail, now.X - currentRadius);
        Canvas.SetTop(CurrentNail, now.Y - currentRadius);

        // The thread comes from the previous nail. The arc around the current nail goes from the previous nail's side
        // to the next nail's side, and its arrow shows the way the thread wraps around the nail.
        ThreadLine.Data = Previous == null ? null : new LineGeometry { StartPoint = Screen(Base(Previous.X, Previous.Y)), EndPoint = now };
        DrawArc(now, currentRadius + ArcExtraRadius, (x, y) => Screen(Base(x, y)));

        // The red marks keep their colour. A thread or an arc (lines) takes black or white when red does not read on the support
        // area; the current nail and the arrow of the arc (filled) get a black or white outline instead (LayoutDrawing.MarkOutline).
        Brush red = new SolidColorBrush(SupportStore.LineOn(fill, CurrentNailColour));
        ThreadLine.Stroke = red;
        ArcPath.Stroke = red;
        CurrentNail.Stroke = ArcHead.Stroke = LayoutDrawing.MarkOutline(fill, CurrentNailColour);
        CurrentNail.StrokeThickness = 1;
        ArcHead.StrokeThickness = 1;
    }

    // The colour the nail dots show on a fill of colour `fill`: the theme colour of secondary text (the fill of the dots in
    // NailPicture.xaml), with its alpha composed over the fill.
    private static Windows.UI.Color DotColour(Windows.UI.Color fill)
    {
        Windows.UI.Color text = Application.Current.Resources["TextFillColorSecondaryBrush"] is SolidColorBrush brush
            ? brush.Color
            : Microsoft.UI.Colors.Gray;
        return Windows.UI.Color.FromArgb(255,
            Over(text.R, fill.R, text.A), Over(text.G, fill.G, text.A), Over(text.B, fill.B, text.A));
    }

    // A channel `over` of alpha `alpha` (0 to 255) drawn on a channel `under`.
    private static byte Over(byte over, byte under, byte alpha) => (byte)((over * alpha + under * (255 - alpha)) / 255);

    // Draws the arc around the current nail (screen px), from the previous nail's direction to the next nail's, with
    // an arrow at the end. Without a previous nail the arc starts opposite the next one; without a next nail it is a
    // quarter turn after the previous one. screenOf gives the screen position of a nail, in mm of the support.
    private void DrawArc(Point centre, double radius, Func<double, double, Point> screenOf)
    {
        ArcPath.Data = null;
        ArcHead.Points = new PointCollection();
        if (Previous == null && Next == null)
            return;

        double? from = Previous != null ? AngleTo(centre, screenOf(Previous.X, Previous.Y)) : null;
        double? to = Next != null ? AngleTo(centre, screenOf(Next.X, Next.Y)) : null;
        double start = from ?? (to ?? 0) + Math.PI;
        double end = to ?? start + Math.PI / 2;

        // Shortest way from the start to the end: the sweep is in (-π, π].
        double sweep = end - start;
        while (sweep > Math.PI)
            sweep -= 2 * Math.PI;
        while (sweep <= -Math.PI)
            sweep += 2 * Math.PI;
        if (Math.Abs(sweep) < 0.05)
            return;

        Point p1 = OnCircle(centre, radius, start);
        Point p2 = OnCircle(centre, radius, start + sweep);
        bool clockwise = sweep > 0;
        ArcPath.Data = new PathGeometry
        {
            Figures = new PathFigureCollection
            {
                new PathFigure
                {
                    StartPoint = p1,
                    IsClosed = false,
                    Segments = new PathSegmentCollection
                    {
                        new ArcSegment
                        {
                            Point = p2,
                            Size = new Size(radius, radius),
                            IsLargeArc = false,
                            SweepDirection = clockwise ? SweepDirection.Clockwise : SweepDirection.Counterclockwise,
                        },
                    },
                },
            },
        };

        // Arrow at the end of the arc, pointing along the direction of travel (the tangent at the end).
        double sign = clockwise ? 1 : -1;
        double tx = -Math.Sin(start + sweep) * sign;
        double ty = Math.Cos(start + sweep) * sign;
        double nx = Math.Cos(start + sweep);
        double ny = Math.Sin(start + sweep);
        Point tip = new Point(p2.X + tx * 7, p2.Y + ty * 7);
        Point back1 = new Point(p2.X - tx * 2 + nx * 4, p2.Y - ty * 2 + ny * 4);
        Point back2 = new Point(p2.X - tx * 2 - nx * 4, p2.Y - ty * 2 - ny * 4);
        ArcHead.Points = new PointCollection { tip, back1, back2 };
    }

    private static double AngleTo(Point from, Point to)
    {
        return Math.Atan2(to.Y - from.Y, to.X - from.X);
    }

    private static Point OnCircle(Point centre, double radius, double angle)
    {
        return new Point(centre.X + radius * Math.Cos(angle), centre.Y + radius * Math.Sin(angle));
    }
}
