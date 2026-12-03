using System;
using System.Collections.Generic;
using System.Globalization;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The scale of the shape of a layout during a hand resize, relative to its extent at the press: 1 on an axis whose edge was not
// grabbed. The page turns it into the width and the height of the shape.
public sealed record ShapeScale(double X, double Y);

// The stage of the nail layout editor (LayoutsPage): the outline of the support, the shape of the layout and its nails on
// millimetre rulers, drawn at the scale that fits the support in the stage, then at the zoom and the pan of its view (StageView:
// the wheel zooms around the pointer, a drag of the empty stage moves the view, the buttons zoom and reset it). Everything keeps
// its position in mm; the rulers follow the view.
//
// The shape is centred on the support (the zone a layout stores has no position of its own), and its eight handles resize it about
// that centre: a press on a handle raises ShapeResizeStarted, then each move of the pointer raises ShapeResized with the scale
// the pointer gives, until the release. The stage owns no data: the page gives it the drawings (Show) and stores the sizes it
// reports. The y axis is up, as the nails and the outlines of the project are drawn elsewhere (JobStage, LayoutDrawing).
// Thread affinity: the UI thread.
public sealed partial class LayoutStage : UserControl
{
    // The room kept around the support, in px, and the size of a support that has no outline, in mm.
    private const double MarginPx = 16;
    private const double DefaultHalfExtentMm = 100;

    // The smallest radius of a nail dot, in px, so that a nail stays visible at a small scale.
    private const double MinDotRadiusPx = 1.5;

    private readonly MmRulers _rulers;
    private readonly StageView _view = new StageView();
    private SupportOutlineMm? _support;
    private SupportOutlineMm? _shape;
    private IReadOnlyList<(double X, double Y)> _nails = Array.Empty<(double, double)>();
    private double _nailDiameterMm;
    private double _scale = 1;
    private double _centreX;
    private double _centreY;
    private bool _readOnly;

    // The colour of the support area (SetSupportColour); white until the page sets the colour of the support.
    private Windows.UI.Color _fill = Windows.UI.Colors.White;

    // The handles grabbed by the press that started a resize, and the half extent of the shape in mm at that press.
    private OutlineHandles.Grab _grab;
    private bool _resizing;
    private double _pressHalfWidthMm;
    private double _pressHalfHeightMm;
    private bool _cursorSet;
    private InputSystemCursorShape _cursorShape;

    public LayoutStage()
    {
        InitializeComponent();
        _rulers = new MmRulers(RulerTop, RulerLeft, RulerTicksPath, RulerLabels);
        SupportOutline.StrokeThickness = DrawingStyle.SupportThickness;
        ShapeOutline.Stroke = DrawingStyle.Brush(DrawingStyle.ShapeColor);
        ShapeOutline.StrokeThickness = DrawingStyle.ShapeThickness;
        ShapeOutline.StrokeDashArray = DrawingStyle.ShapeDashes();
        NailsPath.Fill = DrawingStyle.Brush(DrawingStyle.NailColor);
        HandlesPath.Fill = DrawingStyle.Brush(DrawingStyle.ShapeColor);
        SetSupportColour(SupportStore.DefaultBackground);
        _view.Changed += (sender, e) => Render();
        ViewTools.ZoomInRequested += (sender, e) => _view.ZoomAt(StageCentre(), StageView.StepFactor);
        ViewTools.ZoomOutRequested += (sender, e) => _view.ZoomAt(StageCentre(), 1 / StageView.StepFactor);
        ViewTools.ResetRequested += (sender, e) => _view.Reset();
    }

    // Raised when a press lands on a handle of the shape, and for each move of the pointer while it is dragged.
    public event EventHandler? ShapeResizeStarted;

    public event EventHandler<ShapeScale>? ShapeResized;

    // A read-only stage shows no handles and starts no resize. Its view can still be zoomed and moved.
    public bool ReadOnly
    {
        get => _readOnly;
        set
        {
            _readOnly = value;
            Render();
        }
    }

    // Draws the support, the shape of the layout (null or fewer than three points: none) and the nails, whose dots have the
    // diameter `nailDiameterMm`. The scale follows the support only, so that resizing the shape does not move the drawing under
    // the pointer.
    public void Show(SupportOutlineMm? support, SupportOutlineMm? shape, IReadOnlyList<(double X, double Y)> nails, double nailDiameterMm)
    {
        _support = support;
        _shape = shape;
        _nails = nails;
        _nailDiameterMm = nailDiameterMm;
        Render();
    }

    // The colour of the support, as SupportStore keeps it ("#rrggbb"): the fill of the support area. The outline and the drawings on
    // it keep their colours and styles, and a colour that does not read on the fill takes black or white instead, as SupportStage
    // does for its zones (SupportStore.OutlineBrush, SupportStore.LineOn, LayoutDrawing.MarkOutline). The page gives it before Show.
    public void SetSupportColour(string hex)
    {
        _fill = Swatch.Of(hex).Color;
        SupportOutline.Fill = new SolidColorBrush(_fill);
        SupportOutline.Stroke = SupportStore.OutlineBrush(_fill);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(SupportOutline, "Support outline, solid line, fill " + hex);
        ShapeOutline.Stroke = new SolidColorBrush(SupportStore.LineOn(_fill, DrawingStyle.ShapeColor));
        NailsPath.Stroke = LayoutDrawing.MarkOutline(_fill, DrawingStyle.NailColor);
        NailsPath.StrokeThickness = 1;
        HandlesPath.Stroke = new SolidColorBrush(SupportStore.LineOn(_fill, PageBackground()));
    }

    // The page background of the theme, the colour the handles are stroked with (SupportStore.LineOn keeps it only when it reads on
    // the fill).
    private static Windows.UI.Color PageBackground() =>
        Application.Current.Resources["ApplicationPageBackgroundThemeBrush"] is SolidColorBrush brush ? brush.Color : Windows.UI.Colors.White;

    // Goes back to the view that fits the whole support (the page does it when it opens another editor).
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
        (double halfWidth, double halfHeight) = HalfExtentMm(_support);
        double fitScale = Math.Max(0.01, Math.Min((areaWidth - 2 * MarginPx) / (2 * halfWidth), (areaHeight - 2 * MarginPx) / (2 * halfHeight)));
        _view.SetBase(fitScale, MmRulers.LeftPx + areaWidth / 2, MmRulers.TopPx + areaHeight / 2);
        _scale = _view.Scale;
        _centreX = _view.CentreX;
        _centreY = _view.CentreY;

        SetPolygon(SupportOutline, _support);
        SetPolygon(ShapeOutline, _shape);
        NailsPath.Data = NailsGeometry();
        HandlesPath.Data = HandleBounds() is { } bounds ? OutlineHandles.Grips(bounds) : null;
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

    // A point in mm from the centre of the support, in the stage's pixels (y up in mm, down in px).
    private Point ToStage(double x, double y) => new Point(_centreX + x * _scale, _centreY - y * _scale);

    private void SetPolygon(Polygon polygon, SupportOutlineMm? outline)
    {
        bool drawn = outline != null && outline.Points.Count >= 3;
        polygon.Visibility = drawn ? Visibility.Visible : Visibility.Collapsed;
        var points = new PointCollection();
        if (drawn)
        {
            foreach ((double x, double y) in outline!.Points)
                points.Add(ToStage(x, y));
        }
        polygon.Points = points;
    }

    // The nails as dots of their diameter (at least MinDotRadiusPx).
    private Geometry NailsGeometry()
    {
        double radius = Math.Max(MinDotRadiusPx, _nailDiameterMm / 2 * _scale);
        var group = new GeometryGroup();
        foreach ((double x, double y) in _nails)
            group.Children.Add(new EllipseGeometry { Center = ToStage(x, y), RadiusX = radius, RadiusY = radius });
        return group;
    }

    // ---- the handles of the shape ----

    // The half width and the half height of the shape in mm, around the centre of the support. Null when no shape is drawn.
    private (double Width, double Height)? ShapeHalfExtentMm()
    {
        if (_shape == null || _shape.Points.Count < 3)
            return null;
        double minX = double.MaxValue, maxX = double.MinValue, minY = double.MaxValue, maxY = double.MinValue;
        foreach ((double x, double y) in _shape.Points)
        {
            minX = Math.Min(minX, x);
            maxX = Math.Max(maxX, x);
            minY = Math.Min(minY, y);
            maxY = Math.Max(maxY, y);
        }
        return ((maxX - minX) / 2, (maxY - minY) / 2);
    }

    // The bounds of the shape on the stage, in px (the handles sit on them), or null when there is no shape or the stage is read-only.
    private (double Left, double Top, double Right, double Bottom)? HandleBounds()
    {
        if (_readOnly || ShapeHalfExtentMm() is not { } half || half.Width <= 0 || half.Height <= 0)
            return null;
        return (_centreX - half.Width * _scale, _centreY - half.Height * _scale,
                _centreX + half.Width * _scale, _centreY + half.Height * _scale);
    }

    // ---- the pointer ----

    // A press on a handle starts a resize of the shape; a press on the empty stage, or the middle button anywhere, starts a drag of
    // the view.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        PointerPoint point = e.GetCurrentPoint(Stage);
        Point p = point.Position;
        OutlineHandles.Grab grab = default;
        if (!point.Properties.IsMiddleButtonPressed && HandleBounds() is { } bounds)
            grab = OutlineHandles.At(bounds, p);
        if (grab.Any && ShapeHalfExtentMm() is { } half)
        {
            _grab = grab;
            _resizing = true;
            _pressHalfWidthMm = half.Width;
            _pressHalfHeightMm = half.Height;
            ShapeResizeStarted?.Invoke(this, EventArgs.Empty);
        }
        else
        {
            _view.BeginPan(p);
        }
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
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
        if (!_resizing)
        {
            ShowPointer(p);
            SetCursor(HandleBounds() is { } bounds ? OutlineHandles.Cursor(OutlineHandles.At(bounds, p)) : null);
            return;
        }
        double xMm = (p.X - _centreX) / _scale;
        double yMm = (_centreY - p.Y) / _scale;
        double scaleX = _grab.Left || _grab.Right ? Math.Abs(xMm) / _pressHalfWidthMm : 1;
        double scaleY = _grab.Top || _grab.Bottom ? Math.Abs(yMm) / _pressHalfHeightMm : 1;
        ReadoutText.Text = "Shape " + Millimetres(2 * _pressHalfWidthMm * scaleX) + " × " + Millimetres(2 * _pressHalfHeightMm * scaleY) + " mm";
        ShapeResized?.Invoke(this, new ShapeScale(scaleX, scaleY));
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

    // The position of the pointer in mm from the centre of the support, y up.
    private void ShowPointer(Point p)
    {
        ReadoutText.Text = "x " + Millimetres((p.X - _centreX) / _scale) + " mm, y " + Millimetres((_centreY - p.Y) / _scale) + " mm";
    }

    private void Stage_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
        e.Handled = true;
    }

    private void Stage_PointerCaptureLost(object sender, PointerRoutedEventArgs e) => EndDrag();

    private void EndDrag()
    {
        _resizing = false;
        _grab = default;
        _view.EndPan();
        Stage.ReleasePointerCaptures();
    }

    // Sets the stage cursor (the arrow for null) only when its shape changes.
    private void SetCursor(InputSystemCursorShape? shape)
    {
        InputSystemCursorShape wanted = shape ?? InputSystemCursorShape.Arrow;
        if (_cursorSet && wanted == _cursorShape)
            return;
        _cursorShape = wanted;
        _cursorSet = true;
        Stage.StageCursor = InputSystemCursor.Create(wanted);
    }

    private static string Millimetres(double value) => value.ToString("0.0", CultureInfo.InvariantCulture);
}
