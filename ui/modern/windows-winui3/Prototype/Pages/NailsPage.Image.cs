// The Image tab of the Nails page (spec 012, User Story 3, FR-011 to FR-017): the position, the orientation, the rotation, the size
// and the adjustments of the image. Each control changes the image on the stage. The image controls
// are off while No image is chosen, each with its reason as help text. The geometry and the adjustments are read back from the
// stage when the composition is saved (NailsPage.Fills.cs).
using System;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    private const string NoImageReason = "No image is chosen.";
    private const double DefaultSizePercent = 100;
    private const int DefaultThreshold = 128;
    private const double QuarterTurn = 90;

    // The image controls of the tab, in their order.
    private Control[] ImageControls() => new Control[]
    {
        ImageXBox, ImageYBox, RotateLeftButton, RotateRightButton, MirrorHorizontalToggle, MirrorVerticalToggle, RotationSlider,
        SizeSlider, BrightnessSlider, ContrastSlider, GammaSlider, BlurSlider, ThresholdCheck, ThresholdSlider,
        GrayscaleCheck, InvertCheck, ResetEditsButton,
    };

    // The controls of the image follow the chosen image: off with their reason while No image is chosen, and set from the
    // image on the stage otherwise.
    private void ShowImageControls()
    {
        bool hasImage = ChosenImage != null;
        foreach (Control control in ImageControls())
        {
            control.IsEnabled = hasImage;
            AutomationProperties.SetHelpText(control, hasImage ? string.Empty : NoImageReason);
        }
        ThresholdSlider.IsEnabled = hasImage && _threshold != null;
        Quietly(() =>
        {
            CompositionGeometry? geometry = hasImage ? Stage.Geometry : null;
            StageAdjustments? adjustments = hasImage ? Stage.Adjustments : null;
            (double x, double y) = hasImage ? Stage.ImageOffsetMm : (0.0, 0.0);
            // Three decimals, as the page writes a millimetre (Mm): the stage's float error must not show in the box.
            ImageXBox.Value = Math.Round(x, 3);
            ImageYBox.Value = Math.Round(y, 3);
            RotationSlider.Value = geometry == null ? 0 : NormalizedDegrees(geometry.Rotation);
            SizeSlider.Value = geometry?.ZoomPercent ?? DefaultSizePercent;
            MirrorHorizontalToggle.IsChecked = geometry?.FlipHorizontal ?? false;
            MirrorVerticalToggle.IsChecked = geometry?.FlipVertical ?? false;
            BrightnessSlider.Value = adjustments?.Brightness ?? 0;
            ContrastSlider.Value = adjustments?.Contrast ?? 0;
            GammaSlider.Value = adjustments?.Gamma ?? 1;
            BlurSlider.Value = adjustments?.Blur ?? 0;
            ThresholdCheck.IsChecked = _threshold != null;
            ThresholdSlider.Value = _threshold ?? DefaultThreshold;
            GrayscaleCheck.IsChecked = adjustments?.Grayscale ?? false;
            InvertCheck.IsChecked = adjustments?.Invert ?? false;
        });
    }

    // Opening one image group closes the others, so the list stays short.
    private void ImageGroup_Expanding(Expander sender, ExpanderExpandingEventArgs args)
    {
        foreach (Expander group in new[] { PositionSection, OrientationSection, ToneSection, FiltersSection })
        {
            if (group != sender)
                group.IsExpanded = false;
        }
    }

    // The degrees of a rotation in (-180, 180], as the Rotation slider shows them.
    private static double NormalizedDegrees(double degrees)
    {
        double turned = ((degrees % 360) + 360) % 360;
        return turned > 180 ? turned - 360 : turned;
    }

    // The image's position in millimetres from the centre of the crop frame.
    private void Image_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading || double.IsNaN(ImageXBox.Value) || double.IsNaN(ImageYBox.Value))
            return;
        Stage.ImageOffsetMm = (ImageXBox.Value, ImageYBox.Value);
        Changed();
    }

    private void Rotation_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        SetRotation(e.NewValue);
        Changed();
    }

    private void RotateLeft_Click(object sender, RoutedEventArgs e)
    {
        if (Stage.Geometry is CompositionGeometry geometry)
            SetRotation(NormalizedDegrees(geometry.Rotation) - QuarterTurn);
        Changed();
    }

    private void RotateRight_Click(object sender, RoutedEventArgs e)
    {
        if (Stage.Geometry is CompositionGeometry geometry)
            SetRotation(NormalizedDegrees(geometry.Rotation) + QuarterTurn);
        Changed();
    }

    // Turns the image to `degrees` on the stage, and shows the value on the slider.
    private void SetRotation(double degrees)
    {
        if (Stage.Geometry is not CompositionGeometry geometry)
            return;
        Stage.Geometry = geometry with { Rotation = degrees };
        Quietly(() => RotationSlider.Value = NormalizedDegrees(degrees));
    }

    // The size of the image: the stage scales it around the centre of the crop frame (the crop and the zoom of one edit).
    private void Size_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        Stage.SetZoom(e.NewValue);
        Changed();
    }

    // Mirror horizontal and mirror vertical are toggles.
    private void Mirror_Click(object sender, RoutedEventArgs e)
    {
        if (_loading || Stage.Geometry is not CompositionGeometry geometry)
            return;
        Stage.Geometry = ReferenceEquals(sender, MirrorHorizontalToggle)
            ? geometry with { FlipHorizontal = MirrorHorizontalToggle.IsChecked == true }
            : geometry with { FlipVertical = MirrorVerticalToggle.IsChecked == true };
        Changed();
    }

    private void Adjustment_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        ApplyAdjustments();
        Changed();
    }

    // The threshold while its check is on: the slider value rounded to a whole number, null (off) otherwise.
    internal static int? ThresholdOf(bool enabled, double slider) => enabled ? (int)Math.Round(slider) : null;

    // The check turns the threshold on at the value of the slider, or off. The slider is enabled while the threshold is on.
    private void Threshold_Click(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        _threshold = ThresholdOf(ThresholdCheck.IsChecked == true, ThresholdSlider.Value);
        ThresholdSlider.IsEnabled = ChosenImage != null && _threshold != null;
        ApplyAdjustments();
        Changed();
    }

    // Moving the slider sets the threshold only while its check is on. An unchecked slider keeps its value for the next check.
    private void Threshold_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        int? threshold = ThresholdOf(ThresholdCheck.IsChecked == true, e.NewValue);
        if (threshold == null)
            return;
        _threshold = threshold;
        ApplyAdjustments();
        Changed();
    }

    private void Adjustment_Click(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        ApplyAdjustments();
        Changed();
    }

    // The adjustments of the controls, drawn on the stage at each change. The threshold is off until its check is on.
    private void ApplyAdjustments() => Stage.Adjustments = new StageAdjustments(
        BrightnessSlider.Value, ContrastSlider.Value, GammaSlider.Value, BlurSlider.Value, _threshold,
        GrayscaleCheck.IsChecked == true, InvertCheck.IsChecked == true);

    // Reset all edits: the position, the orientation, the rotation, the size and the adjustments return to their defaults.
    private void ResetEdits_Click(object sender, RoutedEventArgs e)
    {
        if (Stage.Geometry is CompositionGeometry geometry)
        {
            Stage.Geometry = geometry with { Rotation = 0, FlipHorizontal = false, FlipVertical = false, ZoomPercent = DefaultSizePercent };
            Stage.ImageOffsetMm = (0, 0);
        }
        _threshold = null;
        Quietly(() =>
        {
            BrightnessSlider.Value = 0;
            ContrastSlider.Value = 0;
            GammaSlider.Value = 1;
            BlurSlider.Value = 0;
            GrayscaleCheck.IsChecked = false;
            InvertCheck.IsChecked = false;
        });
        ApplyAdjustments();
        ShowImageControls();
        Changed();
    }

    // The stage changed the geometry by a drag: the controls show the new values.
    private void Stage_GeometryChanged(object? sender, EventArgs e)
    {
        if (_loading)
            return;
        ShowImageControls();
        Changed();
    }
}
