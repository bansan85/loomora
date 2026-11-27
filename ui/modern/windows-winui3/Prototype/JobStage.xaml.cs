using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Foundation;
using Windows.Storage.Streams;
using Windows.System;
using Windows.UI.Core;

namespace Loomora.WinUI.Prototype;

// The stage of a job, hosted by ImageEditorWindow in the job mode: the picture processed by the backend under the frame
// of the support's shape, with the rotation, zoom, fit and adjustments of one computation (the import mode stays in
// ImageEditorWindow).
public sealed partial class JobStage : UserControl
{
    // The edit of the job, as the controls set it.
    private ImageEdit _edit = ImageEdit.None;

    // The support of the job (the frame and the crop of the preview), and the picture the stage works on (null: no
    // picture, the edit is only applied). The picture is null until it is decoded.
    private SupportRow? _support;
    private ImageEditInput? _input;
    private DecodedPicture? _picture;

    // The number of the last preview asked for: a result that arrives after a newer one is dropped.
    private int _previewVersion;

    // True while the controls are set from an edit, so that their events do not change it (also while XAML loads).
    private bool _loading = true;

    // The composition layer (LayoutMode only): the support outline and the nails of the layout, in mm from the centre of
    // the support, and the layout offset in mm. The Compute path never reads them.
    private bool _layoutMode;
    private SupportOutlineMm? _outline;
    private IReadOnlyList<LayoutNailMm> _nails = Array.Empty<LayoutNailMm>();
    private double _mmScale = SupportSidePx / DefaultSupportMm;
    private (double X, double Y) _offset;

    // The drag in progress, and what it needs to end or to be cancelled: the pointer and the offset at the press (in mm),
    // and the last offset the check accepted.
    private StageDrag _drag = StageDrag.None;
    private (double X, double Y) _dragPointer;
    private (double X, double Y) _dragOffset;
    private (double X, double Y) _lastValid;

    // The longer side of the support on the stage, in px (the same scale as the frame of the job).
    private const double SupportSidePx = 280;

    // The size of a support whose outline has no extent, in mm.
    private const double DefaultSupportMm = 200;

    // Above this number of nails the layout is checked on release only, not on each move (research D6).
    private const int CheckPerMoveLimit = 20000;

    // The most nails drawn; the hit tests use all of them.
    private const int DrawnNailLimit = 4000;

    // The distance from a nail or from the layout outline where a press grabs it, in px.
    private const double GrabPx = 6;

    private enum StageDrag
    {
        None,
        Layout,
    }

    public JobStage()
    {
        InitializeComponent();
        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
    }

    // True on the Composition tab: the stage draws the layout (its support outline, nails and outline at the offset) and
    // accepts its drag. False is the Compute path: the stage is unchanged and raises none of the layout events.
    public bool LayoutMode
    {
        get => _layoutMode;
        set
        {
            if (_layoutMode == value)
                return;
            if (!value)
                CancelDrag();
            _layoutMode = value;
            StageFocus.IsTabStop = value;
            if (value)
            {
                AutomationProperties.SetAutomationId(StageFocus, "composition.stage");
                ShowReadout(LayoutText());
            }
            Render();
        }
    }

    // Checks a layout position before it is accepted: the page calls loomora_composition_fit_check with the offset in mm
    // (the stage passes x and y, in mm from the centre of the support). Without a check, a move is accepted.
    public Func<double, double, CompositionFitAnswer>? FitCheck { get; set; }

    // Raised with the refusal message when a layout move is refused; the layout keeps its last valid position.
    public event EventHandler<string>? MoveRefused;

    // Raised once when a layout drag ends with a new offset, and on each keyboard nudge that is accepted.
    public event EventHandler<(double X, double Y)>? LayoutOffsetCommitted;

    // The layout offset in mm from the centre of the support. The setter only moves the drawing: it does not check the
    // position and raises no event (the page checks the typed values itself).
    public (double X, double Y) LayoutOffsetMm
    {
        get => _offset;
        set
        {
            _offset = value;
            ApplyLayoutOffset();
        }
    }

    // Sets the shapes of the layout: the support outline (solid), and the nails (pins) and the layout outline (dashed)
    // at the current offset. The nails are in mm from the centre of the support.
    public void SetLayoutShapes(SupportOutlineMm outline, IReadOnlyList<LayoutNailMm> nails)
    {
        _outline = outline;
        _nails = nails;
        _mmScale = SupportSidePx / SupportSideMm(outline);
        RenderLayout();
    }

    // The edit of the job, as the controls set it.
    internal ImageEdit Edit => _edit;

    // Shows the job: the frame of the support, the controls set from the edit, and the picture of the input when there
    // is one. Without an input, the stage shows the settings and only applies them.
    internal void Start(SupportRow? support, ImageEdit start, ImageEditInput? input)
    {
        _support = support;
        _input = input;
        _edit = start;
        LoadControls(_edit);
        Render();
        if (input != null)
            LoadPicture(input);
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
        ThresholdSlider.Value = edit.Threshold ?? 128;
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
        bool processed = Processing(next) != Processing(_edit);
        _edit = next;
        Render();
        if (processed)
            RefreshPreview();
    }

    // The settings that change the picture the preview shows. The zoom, the pan and the frame belong to the stage:
    // they move the picture on the stage without a new preview.
    private static ImageEdit Processing(ImageEdit edit) => edit with
    {
        Zoom = 100, PanX = 0, PanY = 0, FrameLeft = 0, FrameTop = 0, FrameWidth = 0, FrameHeight = 0,
        Centring = string.Empty,
    };

    // Decodes the picture of the input, then shows it with the current settings.
    private async void LoadPicture(ImageEditInput input)
    {
        try
        {
            _picture = await ImageEditPipeline.LoadSourceAsync(input);
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
            return;
        }
        RefreshPreview();
    }

    // Shows the picture processed with the current settings (ImageEditPipeline.PreviewAsync, on a worker thread).
    private async void RefreshPreview()
    {
        if (_picture == null)
            return;
        int version = ++_previewVersion;
        ImageEdit edit = _edit;
        try
        {
            RgbaImage processed = await ImageEditPipeline.PreviewAsync(_picture.Image, edit, _support);
            byte[] png = await Pictures.MakeThumbnailPngAsync(processed, ImageEditPipeline.PreviewMaxSide);
            if (version != _previewVersion)
                return;
            PreviewImage.Source = await ToBitmapAsync(png);
            PreviewIcon.Visibility = Visibility.Collapsed;
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
        }
    }

    private static async Task<BitmapImage> ToBitmapAsync(byte[] png)
    {
        using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
        await stream.WriteAsync(png.AsBuffer());
        stream.Seek(0);
        BitmapImage bitmap = new BitmapImage();
        await bitmap.SetSourceAsync(stream);
        return bitmap;
    }

    private void ShowMessage(string message)
    {
        StageCaption.Text = message;
    }

    // Places the picture and the frame on the stage. The picture moves under the fixed frame. The rotation and the
    // mirror are in the picture itself (the preview is the processed picture), so the stage only zooms and moves it.
    // The stage centre is the origin of the frame and of the picture's move.
    private void Render()
    {
        double cx = Stage.ActualWidth / 2;
        double cy = Stage.ActualHeight / 2;

        double zoom = _edit.Zoom / 100.0;
        PictureScale.ScaleX = zoom;
        PictureScale.ScaleY = zoom;
        PictureRotate.Angle = 0;
        PictureMove.X = _edit.PanX;
        PictureMove.Y = _edit.PanY;
        Canvas.SetLeft(Picture, cx - Picture.Width / 2);
        Canvas.SetTop(Picture, cy - Picture.Height / 2);

        double left;
        double top;
        double width;
        double height;
        if (_support != null)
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
        RenderLayout();
    }

    private double CentreX => Stage.ActualWidth / 2;

    private double CentreY => Stage.ActualHeight / 2;

    // A point in mm from the centre of the support, in the stage's pixels, and back.
    private Point ToStage(double x, double y) => new Point(CentreX + x * _mmScale, CentreY + y * _mmScale);

    private (double X, double Y) ToMm(Point p) => ((p.X - CentreX) / _mmScale, (p.Y - CentreY) / _mmScale);

    // The side of the support in mm: the longer side of the extent of its outline, or the default when it has none.
    private static double SupportSideMm(SupportOutlineMm outline)
    {
        if (outline.Points.Count == 0)
            return DefaultSupportMm;
        double minX = double.MaxValue;
        double maxX = double.MinValue;
        double minY = double.MaxValue;
        double maxY = double.MinValue;
        foreach ((double x, double y) in outline.Points)
        {
            minX = Math.Min(minX, x);
            maxX = Math.Max(maxX, x);
            minY = Math.Min(minY, y);
            maxY = Math.Max(maxY, y);
        }
        double side = Math.Max(maxX - minX, maxY - minY);
        return side > 0 ? side : DefaultSupportMm;
    }

    // Draws the composition layer. Nothing is drawn outside LayoutMode. The geometry is built at the stage's size; the
    // offset of the layout is a translation (ApplyLayoutOffset), so a drag does not rebuild the nails.
    private void RenderLayout()
    {
        Visibility visibility = _layoutMode ? Visibility.Visible : Visibility.Collapsed;
        SupportPath.Visibility = visibility;
        LayoutOutlinePath.Visibility = visibility;
        NailsPath.Visibility = visibility;
        ReadoutText.Visibility = visibility;
        if (!_layoutMode)
            return;
        Canvas.SetLeft(ReadoutText, 20);
        Canvas.SetTop(ReadoutText, Stage.ActualHeight - 56);
        SupportPath.Data = OutlineGeometry();
        LayoutOutlinePath.Data = OutlineGeometry();
        NailsPath.Data = NailsGeometry();
        ApplyLayoutOffset();
    }

    // Moves the nails and the layout outline to the offset, in the stage's pixels, and shows the layout position.
    private void ApplyLayoutOffset()
    {
        double x = _offset.X * _mmScale;
        double y = _offset.Y * _mmScale;
        LayoutOutlineMove.X = x;
        LayoutOutlineMove.Y = y;
        NailsMove.X = x;
        NailsMove.Y = y;
        ShowReadout(LayoutText());
    }

    private string LayoutText() => "Layout x " + Millimetres(_offset.X) + " mm, y " + Millimetres(_offset.Y) + " mm";

    private static string Millimetres(double value) => value.ToString("0.0", CultureInfo.InvariantCulture);

    // Shows the readout text and gives it to the stage as its automation name. Only on the Composition tab.
    private void ShowReadout(string text)
    {
        if (!_layoutMode || ReadoutText.Text == text)
            return;
        ReadoutText.Text = text;
        AutomationProperties.SetName(StageFocus, text);
    }

    // The readout under the pointer: the nail under it ("Nail 14, x 12.0 mm, y -4.5 mm", its position on the support), or else
    // the pointer's position on the support.
    private void ShowPointer(Point p)
    {
        (double x, double y) = ToMm(p);
        int index = NailAt(x, y);
        if (index < 0)
        {
            ShowReadout("Pointer x " + Millimetres(x) + " mm, y " + Millimetres(y) + " mm");
            return;
        }
        LayoutNailMm nail = _nails[index];
        ShowReadout("Nail " + nail.Id.ToString(CultureInfo.InvariantCulture) + ", x " + Millimetres(nail.X + _offset.X)
            + " mm, y " + Millimetres(nail.Y + _offset.Y) + " mm");
    }

    // The support outline as a closed polyline, or null when it has fewer than three points.
    private Geometry? OutlineGeometry()
    {
        if (_outline == null || _outline.Points.Count < 3)
            return null;
        IReadOnlyList<(double X, double Y)> points = _outline.Points;
        var figure = new PathFigure { StartPoint = ToStage(points[0].X, points[0].Y), IsClosed = true, IsFilled = false };
        for (int i = 1; i < points.Count; i++)
            figure.Segments.Add(new LineSegment { Point = ToStage(points[i].X, points[i].Y) });
        return new PathGeometry { Figures = new PathFigureCollection { figure } };
    }

    // The nails as dots of their diameter (at least 1.5 px). Above DrawnNailLimit nails, every nth one is drawn.
    private Geometry NailsGeometry()
    {
        var group = new GeometryGroup();
        int stride = (_nails.Count + DrawnNailLimit - 1) / DrawnNailLimit;
        for (int i = 0; i < _nails.Count; i += Math.Max(1, stride))
        {
            LayoutNailMm nail = _nails[i];
            double radius = Math.Max(1.5, nail.DiameterMm / 2 * _mmScale);
            group.Children.Add(new EllipseGeometry { Center = ToStage(nail.X, nail.Y), RadiusX = radius, RadiusY = radius });
        }
        return group;
    }

    // The index of the nail under a point (mm), the nearest one within reach, or -1. A nail's position includes the offset.
    private int NailAt(double x, double y)
    {
        int found = -1;
        double best = double.MaxValue;
        double reach = GrabPx / _mmScale;
        for (int i = 0; i < _nails.Count; i++)
        {
            LayoutNailMm nail = _nails[i];
            double dx = x - (nail.X + _offset.X);
            double dy = y - (nail.Y + _offset.Y);
            double limit = Math.Max(reach, nail.DiameterMm / 2);
            double distance = dx * dx + dy * dy;
            if (distance <= limit * limit && distance < best)
            {
                best = distance;
                found = i;
            }
        }
        return found;
    }

    // True when a point (mm) is on the layout outline, within the grab distance.
    private bool NearLayoutOutline(double x, double y)
    {
        if (_outline == null || _outline.Points.Count < 3)
            return false;
        IReadOnlyList<(double X, double Y)> points = _outline.Points;
        double reach = GrabPx / _mmScale;
        for (int i = 0; i < points.Count; i++)
        {
            (double ax, double ay) = points[i];
            (double bx, double by) = points[(i + 1) % points.Count];
            if (DistanceToSegment(x, y, ax + _offset.X, ay + _offset.Y, bx + _offset.X, by + _offset.Y) <= reach)
                return true;
        }
        return false;
    }

    // The distance from a point to a segment, in the units of the input.
    private static double DistanceToSegment(double px, double py, double ax, double ay, double bx, double by)
    {
        double dx = bx - ax;
        double dy = by - ay;
        double lengthSquared = dx * dx + dy * dy;
        double t = lengthSquared == 0 ? 0 : Math.Clamp(((px - ax) * dx + (py - ay) * dy) / lengthSquared, 0, 1);
        double ex = ax + t * dx - px;
        double ey = ay + t * dy - py;
        return Math.Sqrt(ex * ex + ey * ey);
    }

    // A press on a nail or on the layout outline starts the layout drag; the drag is only on the Composition tab.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        (double x, double y) = ToMm(e.GetCurrentPoint(Stage).Position);
        if (NailAt(x, y) < 0 && !NearLayoutOutline(x, y))
            return;
        _drag = StageDrag.Layout;
        _dragPointer = (x, y);
        _dragOffset = _offset;
        _lastValid = _offset;
        StageFocus.Focus(FocusState.Pointer);
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    // Without a drag the pointer shows its readout. The layout follows the pointer: up to CheckPerMoveLimit nails every move
    // is checked; above it, the position is checked on release (EndDrag).
    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        Point pointer = e.GetCurrentPoint(Stage).Position;
        if (_drag == StageDrag.None)
        {
            ShowPointer(pointer);
            return;
        }
        if (_drag != StageDrag.Layout)
            return;
        (double x, double y) = ToMm(pointer);
        (double X, double Y) candidate = (_dragOffset.X + x - _dragPointer.X, _dragOffset.Y + y - _dragPointer.Y);
        if (_nails.Count > CheckPerMoveLimit)
        {
            _offset = candidate;
            ApplyLayoutOffset();
        }
        else
        {
            TryMove(candidate);
        }
        e.Handled = true;
    }

    private void Stage_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
    }

    private void Stage_PointerCaptureLost(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
    }

    // Ends the drag in progress. A layout above the check limit is checked now; a refusal puts it back on its last valid
    // position. The committed event is raised once, when the offset has changed.
    private void EndDrag()
    {
        StageDrag drag = _drag;
        _drag = StageDrag.None;
        Stage.ReleasePointerCaptures();
        if (drag != StageDrag.Layout)
            return;
        if (_nails.Count > CheckPerMoveLimit && _offset != _lastValid && !TryMove(_offset))
        {
            _offset = _lastValid;
            ApplyLayoutOffset();
        }
        if (_offset != _dragOffset)
            LayoutOffsetCommitted?.Invoke(this, _offset);
    }

    // Cancels the drag in progress: the layout goes back to where the drag started, and no event is raised.
    private void CancelDrag()
    {
        if (_drag == StageDrag.Layout)
        {
            _offset = _dragOffset;
            ApplyLayoutOffset();
        }
        _drag = StageDrag.None;
        Stage.ReleasePointerCaptures();
    }

    // Accepts a layout position when the check accepts it (or there is no check). A refusal raises MoveRefused and keeps the
    // last valid position.
    private bool TryMove((double X, double Y) candidate)
    {
        if (FitCheck != null)
        {
            CompositionFitAnswer answer = FitCheck(candidate.X, candidate.Y);
            if (!answer.Fits)
            {
                MoveRefused?.Invoke(this, string.IsNullOrEmpty(answer.Message) ? "Move refused." : answer.Message);
                return false;
            }
        }
        _offset = candidate;
        _lastValid = candidate;
        ApplyLayoutOffset();
        return true;
    }

    // The keys of the layout (LayoutMode): an arrow moves the layout by 0.1 mm, with Shift by 1 mm; Escape cancels the
    // drag in progress.
    private void StageFocus_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        if (e.Key == VirtualKey.Escape)
        {
            if (_drag == StageDrag.None)
                return;
            CancelDrag();
            e.Handled = true;
            return;
        }
        (double dx, double dy) = e.Key switch
        {
            VirtualKey.Left => (-1.0, 0.0),
            VirtualKey.Right => (1.0, 0.0),
            VirtualKey.Up => (0.0, -1.0),
            VirtualKey.Down => (0.0, 1.0),
            _ => (0.0, 0.0),
        };
        if (dx == 0 && dy == 0)
            return;
        e.Handled = true;
        if (_drag != StageDrag.None || (_outline == null && _nails.Count == 0))
            return;
        double step = IsShiftDown() ? 1.0 : 0.1;
        // The offset is kept to 0.001 mm, so that repeated steps do not drift.
        (double X, double Y) candidate = (Math.Round(_offset.X + dx * step, 3), Math.Round(_offset.Y + dy * step, 3));
        if (TryMove(candidate))
            LayoutOffsetCommitted?.Invoke(this, _offset);
    }

    private static bool IsShiftDown()
    {
        return InputKeyboardSource.GetKeyStateForCurrentThread(VirtualKey.Shift).HasFlag(CoreVirtualKeyStates.Down);
    }

    // Keeps the angle in -180 to +180 degrees.
    private static double WrapAngle(double degrees)
    {
        return ((degrees + 180) % 360 + 360) % 360 - 180;
    }

    private void Stage_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        Render();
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
        });
    }

    // The threshold step is on once its slider has been moved: the schema has no on/off member for it (ADR 0025).
    private void Threshold_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        Change(edit => edit with { Threshold = ThresholdSlider.Value });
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
        RefreshPreview();
    }

    // Stores the adjustments of the job when the picture is stored in the project (ImageEditPipeline.StoreAdjustmentsAsync).
    // Without a picture in the project, nothing is stored. False keeps the stage shown with the reason.
    internal async Task<bool> StoreAsync()
    {
        if (_input == null || _input.Session == null || _input.ImageId == null)
            return true;
        ProjectSession session = _input.Session;
        uint id = _input.ImageId.Value;
        SessionResult result;
        try
        {
            result = await ImageEditPipeline.StoreAdjustmentsAsync(session, id, _edit);
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
            return false;
        }
        catch (System.Text.Json.JsonException)
        {
            ShowMessage("The adjustments of this project could not be read: the project file is not valid JSON.");
            return false;
        }
        if (result.Succeeded)
            return true;
        if (!result.Cancelled)
            ShowMessage(result.Reason);
        return false;
    }
}
