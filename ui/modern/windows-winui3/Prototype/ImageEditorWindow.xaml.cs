using System;
using Loomora.WinUI.Services;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal enum ImageEditorMode
{
    // Minimal edit before the picture joins the project.
    Import,

    // Fit to a support and adjustments of one computation.
    Job,
}

public sealed partial class ImageEditorWindow : Window
{
    // The smallest side of the import frame, in px, and the distance from an edge where a press grabs it.
    private const double MinFrame = 40;
    private const double Grip = 10;

    private readonly ImageEditorMode _mode;
    private readonly SupportRow? _support;
    private readonly Action<ImageEdit> _apply;
    private ImageEdit _edit;

    // True while the controls are set from an edit, so that their events do not change it (also while XAML loads).
    private bool _loading = true;

    // The pointer on the import stage: a drag moves the picture, or resizes the frame by the edges it grabbed.
    private bool _dragging;
    private bool _resizing;
    private bool _grabLeft;
    private bool _grabRight;
    private bool _grabTop;
    private bool _grabBottom;
    private Point _dragStart;
    private ImageEdit _dragEdit = ImageEdit.None;

    // The cursor shape last set on the stage, so that the cursor object is created only when it changes.
    private InputSystemCursorShape _cursorShape = InputSystemCursorShape.Arrow;
    private bool _cursorSet;

    internal ImageEditorWindow(ImageEditorMode mode, string imageName, SupportRow? support, ImageEdit start,
        Action<ImageEdit> apply)
    {
        InitializeComponent();
        _mode = mode;
        _support = support;
        _apply = apply;
        _edit = start;

        bool job = mode == ImageEditorMode.Job;
        Title = (job ? "Edit for this job: " : "Edit before import: ") + imageName;
        PrimaryButton.Content = job ? "Apply to this job" : "Add to project";
        FitPanel.Visibility = job ? Visibility.Visible : Visibility.Collapsed;
        AppWindow.Resize(new Windows.Graphics.SizeInt32(1040, 680));

        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
        LoadControls(_edit);
        Render();
    }

    private void LoadControls(ImageEdit edit)
    {
        _loading = true;
        RotationSlider.Value = edit.Rotation;
        ZoomSlider.Value = edit.Zoom;
        FlipHorizontalToggle.IsChecked = edit.FlipHorizontal;
        FlipVerticalToggle.IsChecked = edit.FlipVertical;
        FitRadios.SelectedIndex = edit.Fit == "Circular" ? 0 : 1;
        Pickers.Select(CentringBox, edit.Centring);
        BrightnessSlider.Value = edit.Brightness;
        ContrastSlider.Value = edit.Contrast;
        GammaSlider.Value = edit.Gamma;
        BlurSlider.Value = edit.Blur;
        ThresholdSlider.Value = edit.Threshold;
        GrayscaleCheck.IsChecked = edit.Grayscale;
        InvertCheck.IsChecked = edit.Invert;
        _loading = false;
    }

    private void Change(Func<ImageEdit, ImageEdit> change)
    {
        if (_loading)
            return;
        Apply(change(_edit));
    }

    private void Apply(ImageEdit next)
    {
        _edit = next;
        Render();
    }

    // Places the picture and the frame on the stage. The picture moves under the fixed frame; the adjustments are not
    // previewed (no picture is loaded). The stage centre is the origin of the frame and of the picture's move.
    private void Render()
    {
        double cx = Stage.ActualWidth / 2;
        double cy = Stage.ActualHeight / 2;

        double zoom = _edit.Zoom / 100.0;
        PictureScale.ScaleX = _edit.FlipHorizontal ? -zoom : zoom;
        PictureScale.ScaleY = _edit.FlipVertical ? -zoom : zoom;
        PictureRotate.Angle = _edit.Rotation;
        PictureMove.X = _edit.PanX;
        PictureMove.Y = _edit.PanY;
        Canvas.SetLeft(Picture, cx - Picture.Width / 2);
        Canvas.SetTop(Picture, cy - Picture.Height / 2);

        bool job = _mode == ImageEditorMode.Job;
        double left;
        double top;
        double width;
        double height;
        if (job && _support != null)
        {
            // The support's longer side is 280 px on screen; the frame takes its proportions, centred.
            double scale = 280.0 / Math.Max(_support.WidthMm, _support.HeightMm);
            width = _support.WidthMm * scale;
            height = _support.HeightMm * scale;
            left = -width / 2;
            top = -height / 2;
            CropFrame.CornerRadius = _edit.Fit == "Circular"
                ? new CornerRadius(Math.Min(width, height) / 2)
                : new CornerRadius(0);
            StageCaption.Text = "Support: " + _support.Name + ", " + _support.WidthMm + " × " + _support.HeightMm + " mm";
        }
        else
        {
            left = _edit.FrameLeft;
            top = _edit.FrameTop;
            width = _edit.FrameWidth;
            height = _edit.FrameHeight;
            CropFrame.CornerRadius = new CornerRadius(0);
            StageCaption.Text = "Drag an edge of the blue frame to resize it. Drag the picture to move it under the frame.";
        }

        CropFrame.Width = width;
        CropFrame.Height = height;
        Canvas.SetLeft(CropFrame, cx + left);
        Canvas.SetTop(CropFrame, cy + top);
        PlaceGrips(cx + left, cy + top, width, height, !job);
    }

    // The eight grips of the frame: corners and middles of the edges. Drawn only, for an import frame.
    private void PlaceGrips(double x, double y, double width, double height, bool visible)
    {
        Border[] grips = { GripTopLeft, GripTop, GripTopRight, GripLeft, GripRight, GripBottomLeft, GripBottom, GripBottomRight };
        Point[] centres =
        {
            new Point(x, y), new Point(x + width / 2, y), new Point(x + width, y),
            new Point(x, y + height / 2), new Point(x + width, y + height / 2),
            new Point(x, y + height), new Point(x + width / 2, y + height), new Point(x + width, y + height),
        };
        for (int i = 0; i < grips.Length; i++)
        {
            grips[i].Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
            Canvas.SetLeft(grips[i], centres[i].X - grips[i].Width / 2);
            Canvas.SetTop(grips[i], centres[i].Y - grips[i].Height / 2);
        }
    }

    private void Stage_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        Render();
    }

    // The edges of the import frame the pointer is on, within the grip distance (only along the frame's own span).
    private void EdgesAt(Point p, out bool left, out bool right, out bool top, out bool bottom)
    {
        double cx = Stage.ActualWidth / 2;
        double cy = Stage.ActualHeight / 2;
        double frameLeft = cx + _edit.FrameLeft;
        double frameRight = frameLeft + _edit.FrameWidth;
        double frameTop = cy + _edit.FrameTop;
        double frameBottom = frameTop + _edit.FrameHeight;
        bool withinX = p.X >= frameLeft - Grip && p.X <= frameRight + Grip;
        bool withinY = p.Y >= frameTop - Grip && p.Y <= frameBottom + Grip;
        left = withinY && Math.Abs(p.X - frameLeft) <= Grip;
        right = withinY && Math.Abs(p.X - frameRight) <= Grip;
        top = withinX && Math.Abs(p.Y - frameTop) <= Grip;
        bottom = withinX && Math.Abs(p.Y - frameBottom) <= Grip;
    }

    // A press on an edge of the frame resizes it; a press anywhere else on the stage moves the picture.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (_mode != ImageEditorMode.Import)
            return;
        Point p = e.GetCurrentPoint(Stage).Position;
        EdgesAt(p, out _grabLeft, out _grabRight, out _grabTop, out _grabBottom);
        _resizing = _grabLeft || _grabRight || _grabTop || _grabBottom;
        _dragStart = p;
        _dragEdit = _edit;
        _dragging = true;
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (_mode != ImageEditorMode.Import)
            return;
        Point p = e.GetCurrentPoint(Stage).Position;
        if (!_dragging)
        {
            EdgesAt(p, out bool left, out bool right, out bool top, out bool bottom);
            SetCursor(CursorFor(left, right, top, bottom));
            return;
        }

        double dx = p.X - _dragStart.X;
        double dy = p.Y - _dragStart.Y;
        ImageEdit start = _dragEdit;
        SetCursor(CursorFor(_grabLeft, _grabRight, _grabTop, _grabBottom));
        if (_resizing)
        {
            double frameLeft = start.FrameLeft;
            double frameTop = start.FrameTop;
            double frameWidth = start.FrameWidth;
            double frameHeight = start.FrameHeight;
            if (_grabLeft)
            {
                double newLeft = Math.Min(frameLeft + dx, frameLeft + frameWidth - MinFrame);
                frameWidth = frameLeft + frameWidth - newLeft;
                frameLeft = newLeft;
            }
            if (_grabRight)
                frameWidth = Math.Max(MinFrame, frameWidth + dx);
            if (_grabTop)
            {
                double newTop = Math.Min(frameTop + dy, frameTop + frameHeight - MinFrame);
                frameHeight = frameTop + frameHeight - newTop;
                frameTop = newTop;
            }
            if (_grabBottom)
                frameHeight = Math.Max(MinFrame, frameHeight + dy);
            Apply(start with { FrameLeft = frameLeft, FrameTop = frameTop, FrameWidth = frameWidth, FrameHeight = frameHeight });
        }
        else
        {
            Apply(start with { PanX = start.PanX + dx, PanY = start.PanY + dy });
        }
        e.Handled = true;
    }

    // The resize cursor for the edges the pointer is on: a corner gets a diagonal one, an edge a straight one.
    private static InputSystemCursorShape CursorFor(bool left, bool right, bool top, bool bottom)
    {
        if ((left && top) || (right && bottom))
            return InputSystemCursorShape.SizeNorthwestSoutheast;
        if ((right && top) || (left && bottom))
            return InputSystemCursorShape.SizeNortheastSouthwest;
        if (left || right)
            return InputSystemCursorShape.SizeWestEast;
        if (top || bottom)
            return InputSystemCursorShape.SizeNorthSouth;
        return InputSystemCursorShape.Arrow;
    }

    // Sets the stage cursor only when its shape changes.
    private void SetCursor(InputSystemCursorShape shape)
    {
        if (_cursorSet && shape == _cursorShape)
            return;
        _cursorShape = shape;
        _cursorSet = true;
        Stage.StageCursor = InputSystemCursor.Create(shape);
    }

    private void Stage_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
    }

    private void Stage_PointerCaptureLost(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
    }

    private void EndDrag()
    {
        _dragging = false;
        _resizing = false;
        Stage.ReleasePointerCaptures();
    }

    // Keeps the angle in -180 to +180 degrees.
    private static double WrapAngle(double degrees)
    {
        return ((degrees + 180) % 360 + 360) % 360 - 180;
    }

    private void RotateLeft_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with { Rotation = WrapAngle(edit.Rotation - 90) });
    }

    private void RotateRight_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with { Rotation = WrapAngle(edit.Rotation + 90) });
    }

    private void Rotation_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        Change(edit => edit with { Rotation = e.NewValue });
    }

    private void Flip_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with
        {
            FlipHorizontal = FlipHorizontalToggle.IsChecked == true,
            FlipVertical = FlipVerticalToggle.IsChecked == true,
        });
    }

    private void Zoom_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        Change(edit => edit with { Zoom = e.NewValue });
    }

    private void Fit_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Change(edit => edit with { Fit = FitRadios.SelectedIndex == 0 ? "Circular" : "Rectangular" });
    }

    private void Centring_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        string centring = (CentringBox.SelectedItem as ComboBoxItem)?.Content as string ?? string.Empty;
        Change(edit => edit with { Centring = centring });
    }

    private void Adjustment_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        Change(edit => edit with
        {
            Brightness = BrightnessSlider.Value,
            Contrast = ContrastSlider.Value,
            Gamma = GammaSlider.Value,
            Blur = BlurSlider.Value,
            Threshold = ThresholdSlider.Value,
        });
    }

    private void Adjustment_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with
        {
            Grayscale = GrayscaleCheck.IsChecked == true,
            Invert = InvertCheck.IsChecked == true,
        });
    }

    private void Reset_Click(object sender, RoutedEventArgs e)
    {
        _edit = ImageEdit.None;
        LoadControls(_edit);
        Render();
    }

    private void Primary_Click(object sender, RoutedEventArgs e)
    {
        _apply(_edit);
        Close();
    }

    private void Cancel_Click(object sender, RoutedEventArgs e)
    {
        Close();
    }
}
