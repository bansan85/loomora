using System;
using System.Collections.Generic;
using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// An exclusion zone as the stage draws it: its outline in mm around its own centre, the position of that centre in mm from the
// centre of the support, and the page's own handle for it (given back by the events). Y grows downwards, as on the screen.
public sealed record StageZone(SupportOutlineMm Outline, double X, double Y, object Tag);

// A zone dragged to a new position, in mm from the centre of the support (rounded to 0.1 mm).
public sealed record StageZoneMove(object Tag, double X, double Y);

// The stage of the support editor (SupportsPage): the outline of the support and its exclusion zones on millimetre rulers, drawn
// at the scale that fits the support in the stage, then at the zoom and the pan of its view (StageView: the wheel zooms around the
// pointer, a drag of the empty stage moves the view, the buttons zoom and reset it). The support and the zones keep their
// positions in mm; the rulers follow the view. The stage owns no data: the page gives it the outlines (Show) and stores the
// positions it reports (ZoneMoved). Thread affinity: the UI thread.
public sealed partial class SupportStage : UserControl
{
    // The room kept around the support, in px, and the size of a support that has no outline, in mm.
    private const double MarginPx = 16;
    private const double DefaultHalfExtentMm = 100;

    // An exclusion zone is red and dashed, with a light fill: it is not the shape of a nail layout (DrawingStyle), so it keeps the
    // red of the Supports page.
    private static readonly Windows.UI.Color ExclusionColor = Windows.UI.Color.FromArgb(255, 0xC4, 0x2B, 0x1C);
    private static readonly Windows.UI.Color ExclusionFill = Windows.UI.Color.FromArgb(48, 0xC4, 0x2B, 0x1C);
    private const double ExclusionThickness = 1.5;

    // A zone as drawn: its polygon, its hit area on the stage (px) and the zone it shows.
    private sealed record Drawn(Polygon Polygon, Rect Bounds, StageZone Zone);

    private readonly MmRulers _rulers;
    // A support opens at 80 %, and Reset goes back to that zoom.
    private readonly StageView _view = new StageView(defaultZoom: 0.8);
    private readonly List<Drawn> _drawn = new List<Drawn>();
    private SupportOutlineMm? _support;

    // The area the drawing is clipped to, in px: the stage inside the rulers (set by Render).
    private Rect _frame;

    // The colour of the support area (SetSupportColour); white until the page sets the colour of the support.
    private Windows.UI.Color _fill = Microsoft.UI.Colors.White;
    private IReadOnlyList<StageZone> _zones = Array.Empty<StageZone>();
    private double _scale = 1;
    private double _centreX;
    private double _centreY;

    // The zone being dragged, the pointer at the press (px) and the position of the zone at the press (mm).
    private StageZone? _dragging;
    private Point _dragStart;
    private double _originX;
    private double _originY;

    public SupportStage()
    {
        InitializeComponent();
        _rulers = new MmRulers(RulerTop, RulerLeft, RulerTicksPath, RulerLabels);
        SupportOutline.StrokeThickness = DrawingStyle.SupportThickness;
        _view.Changed += (sender, e) => Render();
        ViewTools.ZoomInRequested += (sender, e) => _view.ZoomAt(StageCentre(), StageView.StepFactor);
        ViewTools.ZoomOutRequested += (sender, e) => _view.ZoomAt(StageCentre(), 1 / StageView.StepFactor);
        ViewTools.ResetRequested += (sender, e) => _view.Reset();
    }

    // Raised when a press lands on a zone (the page selects it), and for each move of the pointer while it is dragged.
    public event EventHandler<object>? ZonePressed;

    public event EventHandler<StageZoneMove>? ZoneMoved;

    // A read-only stage takes no press on a zone: the zones cannot be dragged. Its view can still be zoomed and moved.
    public bool ReadOnly { get; set; }

    // The outline of a support from the flat x, y pairs (mm from its centre) the backend resolves.
    public static SupportOutlineMm OutlineOf(double[] flat)
    {
        var points = new List<(double X, double Y)>(flat.Length / 2);
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return new SupportOutlineMm(points);
    }

    // The colour of the support area, as "#rrggbb" (the page has checked it): the fill of the outline, which is also named in its
    // accessible name. The outline keeps the accent colour of the theme unless the accent does not read on the fill, and the zones
    // keep their red dashed line unless red does not read on the fill (SupportStore.OutlineBrush, SupportStore.LineOn).
    public void SetSupportColour(string hex)
    {
        _fill = Swatch.Of(hex).Color;
        SupportOutline.Fill = new SolidColorBrush(_fill);
        SupportOutline.Stroke = SupportStore.OutlineBrush(_fill);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(SupportOutline, "Support outline, solid line, fill " + hex);
        Render();
    }

    // Draws the support (null or fewer than three points: none) and its zones. The scale follows the support only, so that
    // dragging a zone does not move the drawing under the pointer.
    public void Show(SupportOutlineMm? support, IReadOnlyList<StageZone> zones)
    {
        _support = support;
        _zones = zones;
        Render();
    }

    // Goes back to the default view of a support: 80 %, no pan (the page does it when it opens another support).
    public void ResetView() => _view.Reset();

    private void Stage_SizeChanged(object sender, SizeChangedEventArgs e) => Render();

    // The middle of the area the support is drawn in: the point the buttons zoom around.
    private Point StageCentre() =>
        new Point(MmRulers.LeftPx + (Stage.ActualWidth - MmRulers.LeftPx) / 2, MmRulers.TopPx + (Stage.ActualHeight - MmRulers.TopPx) / 2);

    private void Render()
    {
        double width = Stage.ActualWidth;
        double height = Stage.ActualHeight;
        if (width <= 0 || height <= 0)
            return;
        double areaWidth = width - MmRulers.LeftPx;
        double areaHeight = height - MmRulers.TopPx;
        // A stage narrower than its rulers has an empty frame, never a negative size.
        _frame = new Rect(MmRulers.LeftPx, MmRulers.TopPx, Math.Max(0, areaWidth), Math.Max(0, areaHeight));
        (double halfWidth, double halfHeight) = HalfExtentMm(_support);
        double fitScale = Math.Max(0.01, Math.Min((areaWidth - 2 * MarginPx) / (2 * halfWidth), (areaHeight - 2 * MarginPx) / (2 * halfHeight)));
        _view.SetBase(fitScale, MmRulers.LeftPx + areaWidth / 2, MmRulers.TopPx + areaHeight / 2);
        _scale = _view.Scale;
        _centreX = _view.CentreX;
        _centreY = _view.CentreY;

        bool hasOutline = _support != null && _support.Points.Count >= 3;
        PointCollection outline = hasOutline ? Place(_support!, 0, 0) : new PointCollection();
        // The outline is clipped to the frame, and not drawn when no part of it lies in the frame.
        bool drawn = hasOutline && StageView.IsVisible(BoundsOf(outline), _frame);
        SupportOutline.Visibility = drawn ? Visibility.Visible : Visibility.Collapsed;
        SupportOutline.Points = outline;
        SupportOutline.Clip = FrameClip();
        DrawZones();
        _rulers.Render(width, height, _centreX, _centreY, _scale);
        ViewTools.Show(_view.Zoom);
        ViewTools.PlaceTopRight(width);
        Canvas.SetLeft(ReadoutText, MmRulers.LeftPx + 8);
        Canvas.SetTop(ReadoutText, Math.Max(MmRulers.TopPx, height - 28));
    }

    // The half extent of the support around its centre, in mm: the farthest point on each axis, or the default.
    private static (double Width, double Height) HalfExtentMm(SupportOutlineMm? outline)
    {
        double halfWidth = 0;
        double halfHeight = 0;
        if (outline != null)
        {
            foreach ((double x, double y) in outline.Points)
            {
                halfWidth = Math.Max(halfWidth, Math.Abs(x));
                halfHeight = Math.Max(halfHeight, Math.Abs(y));
            }
        }
        return (halfWidth > 0 ? halfWidth : DefaultHalfExtentMm, halfHeight > 0 ? halfHeight : DefaultHalfExtentMm);
    }

    // The outline moved by (dx, dy) mm, in the stage's pixels.
    private PointCollection Place(SupportOutlineMm outline, double dx, double dy)
    {
        var points = new PointCollection();
        foreach ((double x, double y) in outline.Points)
            points.Add(new Point(_centreX + (x + dx) * _scale, _centreY + (y + dy) * _scale));
        return points;
    }

    // A zone wholly outside the frame is not drawn. A zone partly outside it is clipped to the frame.
    private void DrawZones()
    {
        foreach (Drawn old in _drawn)
            Stage.Children.Remove(old.Polygon);
        _drawn.Clear();
        int index = Stage.Children.IndexOf(SupportOutline) + 1;
        foreach (StageZone zone in _zones)
        {
            if (zone.Outline.Points.Count < 3)
                continue;
            PointCollection points = Place(zone.Outline, zone.X, zone.Y);
            Rect bounds = BoundsOf(points);
            if (!StageView.IsVisible(bounds, _frame))
                continue;
            var polygon = new Polygon
            {
                Points = points,
                Stroke = new SolidColorBrush(SupportStore.LineOn(_fill, ExclusionColor)),
                StrokeThickness = ExclusionThickness,
                StrokeDashArray = new DoubleCollection { 4, 3 },
                Fill = new SolidColorBrush(ExclusionFill),
                IsHitTestVisible = false,
                Clip = FrameClip(),
            };
            Stage.Children.Insert(index++, polygon);
            _drawn.Add(new Drawn(polygon, bounds, zone));
        }
    }

    // The clip of a drawn shape: the frame, in the coordinates of the stage (the rulers lie outside it).
    private RectangleGeometry FrameClip() => new RectangleGeometry { Rect = _frame };

    // The smallest rectangle (px) that holds the points.
    private static Rect BoundsOf(PointCollection points)
    {
        double minX = double.MaxValue, maxX = double.MinValue, minY = double.MaxValue, maxY = double.MinValue;
        foreach (Point p in points)
        {
            minX = Math.Min(minX, p.X);
            maxX = Math.Max(maxX, p.X);
            minY = Math.Min(minY, p.Y);
            maxY = Math.Max(maxY, p.Y);
        }
        return new Rect(minX, minY, maxX - minX, maxY - minY);
    }

    // ---- the pointer ----

    // A press on a zone starts its drag; a press on the empty stage, or the middle button anywhere, starts a drag of the view.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        PointerPoint point = e.GetCurrentPoint(Stage);
        Point p = point.Position;
        Drawn? hit = ReadOnly || point.Properties.IsMiddleButtonPressed ? null : ZoneAt(p);
        if (hit == null)
        {
            _view.BeginPan(p);
            Stage.CapturePointer(e.Pointer);
            e.Handled = true;
            return;
        }
        _dragging = hit.Zone;
        _dragStart = p;
        _originX = hit.Zone.X;
        _originY = hit.Zone.Y;
        ZonePressed?.Invoke(this, hit.Zone.Tag);
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    private Drawn? ZoneAt(Point p)
    {
        for (int i = _drawn.Count - 1; i >= 0; i--)
        {
            if (_drawn[i].Bounds.Contains(p))
                return _drawn[i];
        }
        return null;
    }

    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        Point p = e.GetCurrentPoint(Stage).Position;
        if (_view.IsPanning)
        {
            _view.PanTo(p);
            ShowPointer(p);
            e.Handled = true;
            return;
        }
        if (_dragging == null)
        {
            ShowPointer(p);
            return;
        }
        double x = Math.Round(_originX + (p.X - _dragStart.X) / _scale, 1);
        double y = Math.Round(_originY + (p.Y - _dragStart.Y) / _scale, 1);
        ReadoutText.Text = "Zone x " + Millimetres(x) + " mm, y " + Millimetres(y) + " mm";
        ZoneMoved?.Invoke(this, new StageZoneMove(_dragging.Tag, x, y));
        e.Handled = true;
    }

    // The wheel zooms the view around the pointer.
    private void Stage_PointerWheelChanged(object sender, PointerRoutedEventArgs e)
    {
        Point p = e.GetCurrentPoint(Stage).Position;
        e.Handled = _view.TryZoomWheel(e, p);
        if (e.Handled)
            ShowPointer(p);
    }

    // The position of the pointer in mm from the centre of the support.
    private void ShowPointer(Point p)
    {
        ReadoutText.Text = "x " + Millimetres((p.X - _centreX) / _scale) + " mm, y " + Millimetres((p.Y - _centreY) / _scale) + " mm";
    }

    private void Stage_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
        e.Handled = true;
    }

    private void Stage_PointerCaptureLost(object sender, PointerRoutedEventArgs e) => EndDrag();

    private void EndDrag()
    {
        _dragging = null;
        _view.EndPan();
        Stage.ReleasePointerCaptures();
    }

    private static string Millimetres(double value) => value.ToString("0.0", CultureInfo.InvariantCulture);
}
