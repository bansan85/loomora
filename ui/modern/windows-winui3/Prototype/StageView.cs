using System;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The view of a drawing stage (the support editor, and any stage drawn on MmRulers): a zoom and a pan applied to the base view
// that fits the drawing in the stage. The drawing stays where it is in millimeters; the stage reads Scale, CenterX and CenterY
// to place it, and gives them to the rulers, which then move and scale with it.
//
// The stage calls SetBase each time it is drawn (the base view follows the size of the stage and of the drawing), then draws
// with Scale, CenterX and CenterY. The wheel zooms around the pointer, a drag moves the view, and Reset goes back to the base
// view at the default zoom, with no pan. The view raises Changed after each change the person makes; the stage then draws again.
// Thread affinity: the UI thread.
internal sealed class StageView
{
    // The zoom is relative to the base view (1 = the drawing fits the stage), within these limits.
    internal const double MinZoom = 0.25;
    internal const double MaxZoom = 200;

    // One wheel notch (120 units of MouseWheelDelta), or one press of a zoom button, multiplies the zoom by this factor.
    internal const double StepFactor = 1.25;
    private const double WheelNotch = 120;

    private readonly double _defaultZoom;
    private double _zoom;
    private double _panX;
    private double _panY;
    private double _baseScale = 1;
    private double _baseCenterX;
    private double _baseCenterY;

    // The support the view shows, or null for none.
    private uint? _supportId;

    private bool _panning;
    private Point _panStart;
    private double _panStartX;
    private double _panStartY;

    // The view opens at `defaultZoom` (1 fits the drawing in the stage), and Reset goes back to it.
    internal StageView(double defaultZoom = 1)
    {
        if (defaultZoom < MinZoom || defaultZoom > MaxZoom)
            throw new ArgumentOutOfRangeException(nameof(defaultZoom));
        _defaultZoom = defaultZoom;
        _zoom = defaultZoom;
    }

    // Raised after the zoom or the pan changed, by the wheel, a drag, a zoom step or Reset.
    internal event EventHandler? Changed;

    // The zoom relative to the base view: 1 fits the drawing in the stage.
    internal double Zoom => _zoom;

    // The pixels per mm, and the pixel of 0 mm, in the stage as it is now.
    internal double Scale => _baseScale * _zoom;
    internal double CenterX => _baseCenterX + _panX;
    internal double CenterY => _baseCenterY + _panY;

    // True from the press that starts a drag of the view to its release.
    internal bool IsPanning => _panning;

    // Sets the base view: its pixels per mm (positive) and the pixel of 0 mm. The zoom and the pan are kept, so that a change of
    // the size of the stage or of the drawing does not lose the view. Raises nothing: the caller is drawing.
    internal void SetBase(double scale, double centerX, double centerY)
    {
        _baseScale = scale;
        _baseCenterX = centerX;
        _baseCenterY = centerY;
    }

    // Multiplies the zoom by `factor` (limited to MinZoom..MaxZoom), keeping the point of the drawing under `anchor` (a pixel of
    // the stage) where it is.
    internal void ZoomAt(Point anchor, double factor)
    {
        double zoom = Math.Clamp(_zoom * factor, MinZoom, MaxZoom);
        if (zoom == _zoom)
            return;
        double ratio = zoom / _zoom;
        _panX = anchor.X - _baseCenterX - (anchor.X - CenterX) * ratio;
        _panY = anchor.Y - _baseCenterY - (anchor.Y - CenterY) * ratio;
        _zoom = zoom;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // True when any part of a shape with the bounds `shape` (px) lies inside `frame` (px).
    // A shape that only touches an edge of the frame is not inside it.
    internal static bool IsVisible(Rect shape, Rect frame) =>
        shape.Left < frame.Right && frame.Left < shape.Right && shape.Top < frame.Bottom && frame.Top < shape.Bottom;

    // Goes back to the default zoom, with no pan.
    internal void Reset()
    {
        if (_zoom == _defaultZoom && _panX == 0 && _panY == 0)
            return;
        _zoom = _defaultZoom;
        _panX = 0;
        _panY = 0;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Shows the support `supportId` (null for none). Another id goes back to the default zoom with no pan. The same id keeps the
    // zoom and the pan.
    internal void ShowSupport(uint? supportId)
    {
        if (supportId == _supportId)
            return;
        _supportId = supportId;
        Reset();
    }

    // Zooms around the anchor for a sum of wheel turns (120 for one notch): the zoom grows when the wheel is pushed away. Does
    // nothing for a sum of 0.
    internal void ZoomWheel(int delta, Point anchor)
    {
        if (delta != 0)
            ZoomAt(anchor, Math.Pow(StepFactor, delta / WheelNotch));
    }

    // Starts a drag of the view at the pixel `start`.
    internal void BeginPan(Point start)
    {
        _panning = true;
        _panStart = start;
        _panStartX = _panX;
        _panStartY = _panY;
    }

    // Moves the view so that the point of the drawing that was under the pixel `start` is under `current`. Does nothing when no
    // drag is in progress.
    internal void PanTo(Point current)
    {
        if (!_panning)
            return;
        _panX = _panStartX + current.X - _panStart.X;
        _panY = _panStartY + current.Y - _panStart.Y;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    internal void EndPan() => _panning = false;
}
