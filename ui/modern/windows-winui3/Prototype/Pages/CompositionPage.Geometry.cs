// The picture of the composition (FR-013 to FR-015, T037 controls of the rail, T038 adjustments, T039 conversions). The rail's
// geometry controls read and set the stage's Geometry (the stage's fractions of the picture as shown); the adjustments are
// kept here and saved with the composition. The stored geometry is the picture after its rotation (data-model.md): the
// conversion between the two is in ScaleOf, ToStored and ToStage, and nowhere else.
using System;
using System.Globalization;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Data;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class CompositionPage
{
    // The adjustments of a new composition: the neutral values of the ranges of data-model.md (threshold off).
    private static readonly StageAdjustments NeutralAdjustments = new StageAdjustments(0, 0, 1, 0, null, false, false);

    // The invert mode saved with the composition as it was read (the page does not change it; the stage has no such value).
    private string _invertMode = "auto";

    // The size of the picture, in percent: from 5 % to 2000 % (the inverse of 5, so that 100 % is at the middle of the slider).
    // The Size slider moves on a logarithmic scale: its value is the log10 of the size, so each step is the same ratio.
    private const double MinSizePercent = 5;
    private const double MaxSizePercent = 2000;
    private const double SizeStepLog10 = 0.01; // about 2.3 % of the size per step

    private static double SizeToSlider(double percent) => Math.Log10(percent);

    private static double SliderToSize(double value) => Math.Pow(10, value);

    // The ranges of the sliders (data-model.md): the maximum is set first, so that a minimum above the default maximum is valid.
    private void SetRanges()
    {
        SetRange(RotationSlider, 0, 360, 1);
        SetRange(ZoomSlider, SizeToSlider(MinSizePercent), SizeToSlider(MaxSizePercent), SizeStepLog10);
        // The tooltip of the thumb shows the size in percent, not its logarithm.
        ZoomSlider.ThumbToolTipValueConverter = new SizePercentConverter();
        SetRange(BrightnessSlider, -100, 100, 1);
        SetRange(ContrastSlider, -100, 100, 1);
        SetRange(GammaSlider, 0.1, 3, 0.1);
        SetRange(BlurSlider, 0, 10, 0.1);
        SetRange(ThresholdSlider, 0, 255, 1);
    }

    private static void SetRange(Slider slider, double min, double max, double step)
    {
        slider.Maximum = max;
        slider.Minimum = min;
        slider.StepFrequency = step;
    }

    // Sets the enabled state of the picture controls: the geometry and the adjustments need a picture (FR-013, FR-015).
    private void ApplyPictureState(bool picture)
    {
        Enable(RotateLeftButton, picture, ChooseImageFirst);
        Enable(RotateRightButton, picture, ChooseImageFirst);
        Enable(RotationSlider, picture, ChooseImageFirst);
        Enable(MirrorCheck, picture, ChooseImageFirst);
        Enable(MirrorVerticalCheck, picture, ChooseImageFirst);
        Enable(ZoomSlider, picture, ChooseImageFirst);
        Enable(ImageXBox, picture, ChooseImageFirst);
        Enable(ImageYBox, picture, ChooseImageFirst);
        Enable(CentringBox, picture, ChooseImageFirst);
        Enable(BrightnessSlider, picture, ChooseImageFirst);
        Enable(ContrastSlider, picture, ChooseImageFirst);
        Enable(GammaSlider, picture, ChooseImageFirst);
        Enable(BlurSlider, picture, ChooseImageFirst);
        Enable(ThresholdSlider, picture, ChooseImageFirst);
        Enable(GrayscaleCheck, picture, ChooseImageFirst);
        Enable(InvertCheck, picture, ChooseImageFirst);
    }

    // ---- the geometry of the rail (stage <-> controls) ----

    // Shows the geometry of the stage in the rail's controls (no event).
    private void ShowGeometry()
    {
        if (Stage.Geometry is CompositionGeometry geometry)
            SetGeometryControls(geometry);
    }

    private void SetGeometryControls(CompositionGeometry geometry)
    {
        Quietly(() =>
        {
            RotationSlider.Value = geometry.Rotation;
            ZoomSlider.Value = SizeToSlider(geometry.ZoomPercent);
            MirrorCheck.IsChecked = geometry.FlipHorizontal;
            MirrorVerticalCheck.IsChecked = geometry.FlipVertical;
            SelectTag(CentringBox, geometry.Centring);
            (double offsetX, double offsetY) = Stage.PictureOffsetMm;
            ImageXBox.Value = offsetX;
            ImageYBox.Value = offsetY;
        });
    }

    // Applies a change of the geometry to the stage, which loads it into its own controls and redraws the picture.
    private void ChangeGeometry(Func<CompositionGeometry, CompositionGeometry> change)
    {
        if (_loading || Stage.Geometry is not CompositionGeometry current)
            return;
        Stage.Geometry = change(current);
        ShowGeometry();
        ApplyState();
    }

    // The stage moved the picture or the crop frame, or the stage's own controls changed: the rail follows.
    private void Stage_GeometryChanged(object? sender, EventArgs e) => ShowGeometry();

    // A typed position of the picture (mm, from the centre of its crop frame): the stage moves the picture and redraws it.
    private void ImageX_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => MovePicture(true, args.NewValue);

    private void ImageY_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => MovePicture(false, args.NewValue);

    private void MovePicture(bool horizontal, double value)
    {
        if (_loading || !double.IsFinite(value))
            return;
        (double x, double y) = Stage.PictureOffsetMm;
        Stage.PictureOffsetMm = horizontal ? (value, y) : (x, value);
    }

    private void RotateLeft_Click(object sender, RoutedEventArgs e) =>
        ChangeGeometry(geometry => geometry with { Rotation = Wrap(geometry.Rotation - 90) });

    private void RotateRight_Click(object sender, RoutedEventArgs e) =>
        ChangeGeometry(geometry => geometry with { Rotation = Wrap(geometry.Rotation + 90) });

    private void RotationSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e) =>
        ChangeGeometry(geometry => geometry with { Rotation = Wrap(e.NewValue) });

    private void Mirror_Click(object sender, RoutedEventArgs e) =>
        ChangeGeometry(geometry => geometry with
        {
            FlipHorizontal = MirrorCheck.IsChecked == true,
            FlipVertical = MirrorVerticalCheck.IsChecked == true,
        });

    // The size of the picture: the stage scales the picture around the crop frame, which keeps its place (JobStage.SetZoom).
    // The slider holds the log10 of the size (SizeToSlider).
    private void ZoomSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        Stage.SetZoom(SliderToSize(e.NewValue));
        ShowGeometry();
        ApplyState();
    }

    // The thumb tooltip of the Size slider: the size in percent, from the logarithm the slider holds.
    private sealed class SizePercentConverter : IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language) =>
            SliderToSize((double)value).ToString("0", CultureInfo.InvariantCulture) + " %";

        public object ConvertBack(object value, Type targetType, object parameter, string language) =>
            throw new NotSupportedException();
    }

    private void CentringBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ChosenTag(CentringBox) is not string centring)
            return;
        ChangeGeometry(geometry => geometry with { Centring = centring });
    }

    // A rotation in [0, 360).
    private static double Wrap(double degrees) => ((degrees % 360) + 360) % 360;

    // The tag of the chosen item of a combo box (the closed-list token of the composition), or null when none is chosen.
    private static string? ChosenTag(ComboBox box) => (box.SelectedItem as ComboBoxItem)?.Tag as string;

    // Selects the item whose tag is `tag`, without an event.
    private static void SelectTag(ComboBox box, string tag)
    {
        foreach (object item in box.Items)
        {
            if (item is ComboBoxItem entry && (entry.Tag as string) == tag)
            {
                box.SelectedItem = entry;
                return;
            }
        }
    }

    // ---- the adjustments (T038, FR-014) ----

    // The panel writes the stage's Adjustments value: the sliders and checks are read into it, and the stage's preview and
    // AdjustmentsChanged follow. The threshold step turns on when its slider is moved (data-model.md: the key is written only
    // while the step is on); until then the stage keeps it null.
    private void Adjustment_ValueChanged(object sender, RangeBaseValueChangedEventArgs e) =>
        ChangeAdjustments(adjustments => adjustments with
        {
            Brightness = BrightnessSlider.Value,
            Contrast = ContrastSlider.Value,
            Gamma = GammaSlider.Value,
            Blur = BlurSlider.Value,
        });

    private void Adjustment_Click(object sender, RoutedEventArgs e) =>
        ChangeAdjustments(adjustments => adjustments with
        {
            Grayscale = GrayscaleCheck.IsChecked == true,
            Invert = InvertCheck.IsChecked == true,
        });

    private void Threshold_ValueChanged(object sender, RangeBaseValueChangedEventArgs e) =>
        ChangeAdjustments(adjustments => adjustments with { Threshold = (int)Math.Round(ThresholdSlider.Value) });

    // Applies a change of the adjustments to the stage (the events of the controls change nothing while the page loads).
    private void ChangeAdjustments(Func<StageAdjustments, StageAdjustments> change)
    {
        if (_loading)
            return;
        Stage.Adjustments = change(Stage.Adjustments);
        ApplyState();
    }

    // The stage's adjustments changed (by the panel, or by a composition shown): the panel shows them.
    private void Stage_AdjustmentsChanged(object? sender, EventArgs e)
    {
        ShowAdjustments();
        ApplyState();
    }

    // The adjustments as the composition stores them (the ranges are the sliders' own, data-model.md).
    private CompositionAdjustments CurrentAdjustments()
    {
        StageAdjustments adjustments = Stage.Adjustments;
        return new CompositionAdjustments(adjustments.Brightness, adjustments.Contrast, adjustments.Gamma, adjustments.Blur,
            adjustments.Threshold, adjustments.Grayscale, adjustments.Invert, _invertMode);
    }

    // Shows the stage's adjustments in the sliders and checks (no event).
    private void ShowAdjustments()
    {
        StageAdjustments adjustments = Stage.Adjustments;
        Quietly(() =>
        {
            BrightnessSlider.Value = adjustments.Brightness;
            ContrastSlider.Value = adjustments.Contrast;
            GammaSlider.Value = adjustments.Gamma;
            BlurSlider.Value = adjustments.Blur;
            ThresholdSlider.Value = adjustments.Threshold ?? 128;
            GrayscaleCheck.IsChecked = adjustments.Grayscale;
            InvertCheck.IsChecked = adjustments.Invert;
        });
    }

    // Starts the adjustments of a choice: a new composition has the neutral ones, a reopened composition its own (and its invert
    // mode). The stage's preview follows through its event.
    private void StartAdjustments(CompositionAdjustments? stored)
    {
        Stage.Adjustments = stored == null ? NeutralAdjustments : ToStageAdjustments(stored);
        _invertMode = stored?.InvertMode ?? "auto";
        ShowAdjustments();
    }

    internal static StageAdjustments ToStageAdjustments(CompositionAdjustments stored) => new StageAdjustments(
        stored.Brightness, stored.Contrast, stored.Gamma, stored.Blur, stored.Threshold, stored.Grayscale, stored.Invert);

    // ---- the conversions between the stage's fractions and the stored ones (T039) ----

    // The factors between the stage's fractions and the fractions of the picture after its rotation, for a picture of
    // width x height pixels after the rotation. The stage measures the picture in its box (ImageEditPipeline.BoxWidth x
    // BoxHeight, times the zoom), where the picture is fitted: when its proportions differ from the box, the fitted size
    // is smaller than the box along one side. The factor is the box over the fitted size.
    private static (double X, double Y) ScaleOf(int width, int height)
    {
        if (width <= 0 || height <= 0)
            return (1, 1);
        double fitWidth = Math.Min(ImageEditPipeline.BoxWidth, ImageEditPipeline.BoxHeight * width / (double)height);
        double fitHeight = Math.Min(ImageEditPipeline.BoxHeight, ImageEditPipeline.BoxWidth * height / (double)width);
        return (ImageEditPipeline.BoxWidth / fitWidth, ImageEditPipeline.BoxHeight / fitHeight);
    }

    // The stage's geometry as the composition stores it: the crop and the pan as fractions of the picture after the rotation.
    // The crop may extend beyond the picture (its uncovered part is transparent and gives no nail); the other members as they are.
    internal static Loomora.WinUI.Session.CompositionGeometry ToStored(CompositionGeometry stage, (int Width, int Height) canvas)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height);
        double left = 0.5 + (stage.CropX - 0.5) * kx;
        double top = 0.5 + (stage.CropY - 0.5) * ky;
        double width = stage.CropWidth * kx;
        double height = stage.CropHeight * ky;
        return new Loomora.WinUI.Session.CompositionGeometry(
            stage.Rotation, stage.FlipHorizontal, stage.FlipVertical, stage.ZoomPercent,
            new CompositionPoint(stage.PanX * kx, stage.PanY * ky),
            new CompositionCrop(left, top, width, height), stage.Fit, stage.Centring);
    }

    // The inverse of ToStored: the stored geometry as the stage's fractions, to load a reopened composition.
    internal static CompositionGeometry ToStage(Loomora.WinUI.Session.CompositionGeometry stored, (int Width, int Height) canvas)
    {
        (double kx, double ky) = ScaleOf(canvas.Width, canvas.Height);
        return new CompositionGeometry(
            stored.Rotation, stored.FlipHorizontal, stored.FlipVertical, stored.Zoom,
            stored.Pan.X / kx, stored.Pan.Y / ky,
            0.5 + (stored.Crop.Left - 0.5) / kx, 0.5 + (stored.Crop.Top - 0.5) / ky,
            stored.Crop.Width / kx, stored.Crop.Height / ky,
            stored.Fit, stored.Centring);
    }

    // The size of the picture after its rotation, before any crop, read from the picture's pixels. Null when the picture cannot
    // be read (the status says why): a picture not saved yet, for instance.
    private async System.Threading.Tasks.Task<(int Width, int Height)?> CanvasOfAsync(uint image, double rotation)
    {
        try
        {
            return await CompositionStage.CanvasOfAsync(Session, image, rotation);
        }
        catch (PictureException error)
        {
            _status = error.Message;
            return null;
        }
    }
}
