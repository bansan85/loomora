using System;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Storage.Streams;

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

    public JobStage()
    {
        InitializeComponent();
        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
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
    }

    private void Stage_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        Render();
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
