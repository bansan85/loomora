// The stage of the Images editor: the image as customised in its frame, the anchored nails of the image, and the millimetre rulers and
// the zoom of the support stage (JobStage). The frame is the box of the image: it has no support outline and keeps no nail from its
// edge. Its centre is 0 mm, at the centre of the base view. The page sets the picture, the frame and the nails. The
// stage owns the view: the zoom buttons, the wheel zooms around the pointer, and a drag moves the view. Thread affinity: the UI thread.
using System;
using System.Collections.Generic;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The stage of the Images editor. Its frame and its nails are in mm: the frame is centred on the base view, and the nails are in mm
// from the centre of the frame, y up, as the nails of a support are from its centre.
internal sealed partial class ImageStage : UserControl
{
    // The side of the frame when none is shown, in mm: the default width of an image (10 cm).
    private const double DefaultFrameMm = 100;

    private readonly MmRulers _rulers;
    private readonly Brush _outlineBrush = DrawingStyle.Brush(DrawingStyle.ImageColor);
    private readonly StageView _view = new StageView();
    private readonly PendingWheelZoom _pendingWheel = new PendingWheelZoom();
    private bool _wheelScheduled;

    // The frame of the image in mm (zero while none is shown), and the anchored nails in mm from the centre of the frame.
    private (double Width, double Height) _frameMm;
    private IReadOnlyList<Native.LoomoraNail> _nails = Array.Empty<Native.LoomoraNail>();

    // The view options of the stage, on at start: the frame is drawn, the nails are drawn, and each nail is drawn at least 5 px across.
    private bool _showArea = true;
    private bool _showNails = true;
    private bool _enlargeNails = true;

    public ImageStage()
    {
        InitializeComponent();
        _rulers = new MmRulers(RulerTop, RulerLeft, RulerTicksPath, RulerLabels);
        FrameBorder.BorderBrush = _outlineBrush;
        FrameBorder.BorderThickness = new Thickness(DrawingStyle.ImageThickness);
        NailsPath.Fill = DrawingStyle.Brush(DrawingStyle.NailColor);
        Stage.WheelTurned = TurnWheel;
        _view.Changed += (sender, e) => Render();
        ViewTools.ZoomInRequested += (sender, e) => _view.ZoomAt(StageMiddle(), StageView.StepFactor);
        ViewTools.ZoomOutRequested += (sender, e) => _view.ZoomAt(StageMiddle(), 1 / StageView.StepFactor);
        ViewTools.ResetRequested += (sender, e) => _view.Reset();
    }

    // The pixels per mm of the base view: the longer side of the frame takes the side of the support stage (JobStage.SupportSidePx),
    // and with no frame shown the side is DefaultFrameMm.
    internal static double BaseScale(double widthMm, double heightMm)
    {
        double side = Math.Max(widthMm, heightMm);
        return JobStage.SupportSidePx / (side > 0 ? side : DefaultFrameMm);
    }

    // The radius of a nail's dot in mm at `scale` px per mm: its real radius, or with EnlargeNails the radius of JobStage.EnlargedRadiusMm.
    internal double DrawnRadiusMm(double diameterMm, double scale) =>
        _enlargeNails ? JobStage.EnlargedRadiusMm(diameterMm, scale) : diameterMm / 2;

    // True while a picture is shown.
    internal bool HasPicture => PreviewImage.Source != null;

    // The fill of the nail dots: the nail colour of DrawingStyle.
    internal Brush? NailFill => NailsPath.Fill;

    // The outline of the frame is drawn when the frame is set and Show image area is on.
    internal static bool OutlineShown(bool framed, bool showArea) => framed && showArea;

    // The picture is drawn with the frame, whatever Show image area is.
    internal static bool PictureShown(bool framed) => framed;

    // Show image area: the outline of the frame is drawn when true. The picture is drawn either way.
    internal bool ShowArea
    {
        get => _showArea;
        set
        {
            _showArea = value;
            Render();
        }
    }

    // Show nails: the anchored nails are drawn when true.
    internal bool ShowNails
    {
        get => _showNails;
        set
        {
            _showNails = value;
            Render();
        }
    }

    // Enlarge nails: each nail is drawn at least 5 px across, at any zoom. Off, each nail is drawn at its real diameter.
    internal bool EnlargeNails
    {
        get => _enlargeNails;
        set
        {
            _enlargeNails = value;
            Render();
        }
    }

    // Shows the picture of the image as customised, or none (null). The picture fills the frame set by SetFrame.
    internal void SetPicture(ImageSource? picture) => PreviewImage.Source = picture;

    // Sets the frame of the image in mm: its box, centred on the stage. A zero frame hides it.
    internal void SetFrame(double widthMm, double heightMm)
    {
        _frameMm = (widthMm, heightMm);
        Render();
    }

    // Sets the anchored nails in mm from the centre of the frame, y up. An empty list draws none.
    internal void SetNails(IReadOnlyList<Native.LoomoraNail> nails)
    {
        _nails = nails;
        Render();
    }

    // Places the frame, the picture and the nails at the view, and the rulers and the zoom strip with them.
    private void Render()
    {
        _view.SetBase(BaseScale(_frameMm.Width, _frameMm.Height), Stage.ActualWidth / 2, Stage.ActualHeight / 2);
        double scale = _view.Scale;
        double centreX = _view.CentreX;
        double centreY = _view.CentreY;
        bool framed = _frameMm.Width > 0 && _frameMm.Height > 0;
        FrameBorder.Visibility = PictureShown(framed) ? Visibility.Visible : Visibility.Collapsed;
        // A null brush paints no outline and keeps the border inset, so the picture keeps its size.
        FrameBorder.BorderBrush = OutlineShown(framed, _showArea) ? _outlineBrush : null;
        if (framed)
        {
            double width = _frameMm.Width * scale;
            double height = _frameMm.Height * scale;
            FrameBorder.Width = width;
            FrameBorder.Height = height;
            Canvas.SetLeft(FrameBorder, centreX - width / 2);
            Canvas.SetTop(FrameBorder, centreY - height / 2);
        }
        NailLayerScale.ScaleX = scale;
        NailLayerScale.ScaleY = -scale;
        NailLayerMove.X = centreX;
        NailLayerMove.Y = centreY;
        NailsPath.Data = NailsGeometry(scale);
        NailLayer.Visibility = _showNails && _nails.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        _rulers.Render(Stage.ActualWidth, Stage.ActualHeight, centreX, centreY, scale);
        ViewTools.Show(_view.Zoom);
        ViewTools.PlaceTopRight(Stage.ActualWidth);
    }

    // The nail dots in mm, each with the radius DrawnRadiusMm gives at `scale`. The geometry follows the zoom, so with EnlargeNails
    // a thin nail stays visible.
    private Geometry NailsGeometry(double scale)
    {
        var dots = new GeometryGroup();
        foreach (Native.LoomoraNail nail in _nails)
        {
            double radius = DrawnRadiusMm(nail.Diameter, scale);
            dots.Children.Add(new EllipseGeometry { Center = new Point(nail.X, nail.Y), RadiusX = radius, RadiusY = radius });
        }
        return dots;
    }

    // The middle of the stage: the point the zoom buttons zoom around.
    private Point StageMiddle() => new Point(Stage.ActualWidth / 2, Stage.ActualHeight / 2);

    // The stage keeps its drawings inside its box, as the support stage does.
    private void Stage_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        Stage.Clip = new RectangleGeometry { Rect = new Rect(0, 0, Stage.ActualWidth, Stage.ActualHeight) };
        Render();
    }

    // A press with the left or the middle button starts a drag of the view, kept by the stage until the release.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        PointerPoint point = e.GetCurrentPoint(Stage);
        if (!point.Properties.IsLeftButtonPressed && !point.Properties.IsMiddleButtonPressed)
            return;
        _view.BeginPan(point.Position);
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    // A drag moves the view by the distance the pointer has moved.
    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_view.IsPanning)
            return;
        _view.PanTo(e.GetCurrentPoint(Stage).Position);
        e.Handled = true;
    }

    // The release ends the drag and gives the pointer back.
    private void Stage_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        _view.EndPan();
        Stage.ReleasePointerCaptures();
    }

    // A lost capture ends the drag too.
    private void Stage_PointerCaptureLost(object sender, PointerRoutedEventArgs e) => _view.EndPan();

    // A wheel turn zooms the view around the pointer.
    private void Stage_PointerWheelChanged(object sender, PointerRoutedEventArgs e)
    {
        PointerPoint wheel = e.GetCurrentPoint(Stage);
        e.Handled = TurnWheel(wheel.Properties.MouseWheelDelta, wheel.Position);
    }

    // Adds a turn of the wheel (120 for one notch) at the pixel `p` of the stage to the pending turns, and queues their zoom: the turns
    // that arrive before it runs make one zoom. False for a turn of 0.
    private bool TurnWheel(int delta, Point p)
    {
        if (delta == 0)
            return false;
        _pendingWheel.Add(delta, (p.X, p.Y));
        if (!_wheelScheduled)
        {
            _wheelScheduled = true;
            DispatcherQueue.TryEnqueue(ApplyWheelZoom);
        }
        return true;
    }

    // Applies the pending turns as one zoom around the pointer of the last turn.
    private void ApplyWheelZoom()
    {
        _wheelScheduled = false;
        if (_pendingWheel.Take(out int delta, out (double X, double Y) anchor))
            _view.ZoomWheel(delta, new Point(anchor.X, anchor.Y));
    }
}
