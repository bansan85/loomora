using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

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
    private readonly ImageEditorMode _mode;
    private readonly SupportRow? _support;
    private readonly Action<ImageEdit> _apply;
    private ImageEdit _edit;

    // True while the controls are set from an edit, so that their events do not change it (also while XAML loads).
    private bool _loading = true;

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
        CropRadios.Visibility = job ? Visibility.Collapsed : Visibility.Visible;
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
        ZoomSlider.Value = edit.Zoom;
        FlipHorizontalToggle.IsChecked = edit.FlipHorizontal;
        FlipVerticalToggle.IsChecked = edit.FlipVertical;
        CropRadios.SelectedIndex = edit.Crop == "Square" ? 1 : 0;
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
        _edit = change(_edit);
        Render();
    }

    // Moves the picture under the fixed frame. Adjustments are not previewed: no picture is loaded.
    private void Render()
    {
        double zoom = _edit.Zoom / 100.0;
        PictureScale.ScaleX = _edit.FlipHorizontal ? -zoom : zoom;
        PictureScale.ScaleY = _edit.FlipVertical ? -zoom : zoom;
        PictureRotate.Angle = _edit.QuarterTurns * 90;

        if (_mode == ImageEditorMode.Job && _support != null)
        {
            // The support's longer side is 280 px on screen; the frame takes its proportions.
            double scale = 280.0 / Math.Max(_support.WidthMm, _support.HeightMm);
            CropFrame.Width = _support.WidthMm * scale;
            CropFrame.Height = _support.HeightMm * scale;
            CropFrame.CornerRadius = _edit.Fit == "Circular"
                ? new CornerRadius(Math.Min(CropFrame.Width, CropFrame.Height) / 2)
                : new CornerRadius(0);
            StageCaption.Text = "Support: " + _support.Name + ", " + _support.WidthMm + " × " + _support.HeightMm + " mm";
        }
        else
        {
            bool square = _edit.Crop == "Square";
            CropFrame.Width = square ? 240 : 300;
            CropFrame.Height = square ? 240 : 200;
            CropFrame.CornerRadius = new CornerRadius(0);
            StageCaption.Text = square ? "Square crop" : "Free crop";
        }
    }

    private void RotateLeft_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with { QuarterTurns = (edit.QuarterTurns + 3) % 4 });
    }

    private void RotateRight_Click(object sender, RoutedEventArgs e)
    {
        Change(edit => edit with { QuarterTurns = (edit.QuarterTurns + 1) % 4 });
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

    private void Crop_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Change(edit => edit with { Crop = CropRadios.SelectedIndex == 1 ? "Square" : "Free" });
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
