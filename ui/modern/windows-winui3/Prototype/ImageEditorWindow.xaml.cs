using System;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Foundation;
using Windows.Storage.Streams;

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

    // The picture the window works on, and where it is stored (null: no picture, the edit is only applied). The
    // picture is null until it is decoded.
    private readonly ImageEditInput? _input;
    private DecodedPicture? _picture;

    // The number of the last preview asked for: a result that arrives after a newer one is dropped.
    private int _previewVersion;

    // True while the edit is stored, so that a second click does nothing.
    private bool _storing;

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
        : this(mode, imageName, support, start, apply, null)
    {
    }

    // The input is the picture the window works on: a file, or an image stored in the open project (see
    // ImageEditPipeline). Without one, the window shows the settings and only applies them.
    internal ImageEditorWindow(ImageEditorMode mode, string imageName, SupportRow? support, ImageEdit start,
        Action<ImageEdit> apply, ImageEditInput? input)
    {
        InitializeComponent();
        _mode = mode;
        _support = support;
        _apply = apply;
        _edit = start;
        _input = input;
        // The theme of the shell, and its changes while the window is open (ShellWindow.ApplyTheme).
        RootGrid.RequestedTheme = ShellWindow.Current?.Theme ?? ElementTheme.Default;
        ShellWindow.ThemeChanged += ApplyWindowTheme;
        Closed += (_, _) => ShellWindow.ThemeChanged -= ApplyWindowTheme;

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
        if (input != null)
            LoadPicture(input);
    }

    private void ApplyWindowTheme(ElementTheme theme) => RootGrid.RequestedTheme = theme;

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

    // The support of a job (the crop of the preview); none for an import.
    private SupportRow? JobSupport => _mode == ImageEditorMode.Job ? _support : null;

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
            RgbaImage processed = await ImageEditPipeline.PreviewAsync(_picture.Image, edit, JobSupport);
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

    private async void Primary_Click(object sender, RoutedEventArgs e)
    {
        if (_storing)
            return;
        _storing = true;
        PrimaryButton.IsEnabled = false;
        try
        {
            if (!await StoreAsync())
                return;
            _apply(_edit);
            Close();
        }
        finally
        {
            _storing = false;
            PrimaryButton.IsEnabled = true;
        }
    }

    // Stores the edit when the picture is stored in the project: the target for an import, the adjustments for a job.
    // A file (the page adds it) or no picture stores nothing. False keeps the window open with the reason shown.
    private async Task<bool> StoreAsync()
    {
        if (_input == null || _input.Session == null || _input.ImageId == null)
            return true;
        ProjectSession session = _input.Session;
        uint id = _input.ImageId.Value;
        SessionResult result;
        try
        {
            if (_mode == ImageEditorMode.Job)
            {
                result = await ImageEditPipeline.StoreAdjustmentsAsync(session, id, _edit);
            }
            else if (_picture == null)
            {
                ShowMessage("The picture is not loaded.");
                return false;
            }
            else
            {
                RgbaImage target = await ImageEditPipeline.TargetAsync(_picture.Image, _edit);
                XamlRoot root = Content?.XamlRoot ?? throw new InvalidOperationException("The window has no content.");
                result = await ImageEditPipeline.StoreTargetAsync(root, session, id, target);
            }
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

    private void Cancel_Click(object sender, RoutedEventArgs e)
    {
        Close();
    }
}
