// The Customisation sub-tab of the image editor (spec 014 FR-011, FR-012, FR-015, User Story 4): the orientation (rotation
// and mirrors), the tone (brightness, contrast, gamma) and the filters (blur, threshold, grayscale, invert). Each group is
// collapsed at first. The preview shows the image as customised, on a copy of at most PreviewMaxSide px, and follows each
// change. ResetEdits gives the reset values, and the controls then show them. A slider follows its drag in the preview and
// stores its value when the pointer is released or a key is lifted. The other controls store at once (SaveCustomisationAsync).
using System;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ImagesPage
{
    // The longest side of the preview copy, in px (spec 012 research R5).
    private const int PreviewMaxSide = 512;

    // The threshold a threshold slider starts at (spec 012 FR-015).
    private const int DefaultThreshold = 128;

    // The turn of one Rotate button, in degrees.
    private const double QuarterTurn = 90;

    // The geometry and the adjustments of the image as the editor holds them: loaded when the editor opens, stored when it
    // is left.
    private ImageGeometry _geometry = new ImageGeometry(0, false, false);
    private ImageAdjustments _adjustments = new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto");

    // The copy of the image the preview runs on, with the factor that scales its blur to the copy, and the image it is of.
    private sealed record PreviewSource(RgbaImage Copy, double BlurScale, uint Id);

    // The copy of the stored image, kept while the editor is open. Null until the preview needs it.
    private PreviewSource? _previewSource;

    // The number of the last preview request: an answer that a newer request overtook is dropped.
    private int _previewTicket;

    // The image the stage shows (PreviewStage) and the id of the image it is of. Null while the stage is empty.
    // Read and written on the UI thread only.
    private uint? _stageImageId;

    // The pixel size of the image as customised, which frames it on the stage (ShowStageFrame). Null while the stage is empty.
    private (int Width, int Height)? _stagePixels;

    // The controls of the Customisation tab. The threshold slider follows its check, so it is set apart.
    private Control[] CustomisationControls() => new Control[]
    {
        RotationSlider, RotateLeftButton, RotateRightButton, MirrorHorizontalToggle, MirrorVerticalToggle,
        BrightnessSlider, ContrastSlider, GammaSlider, BlurSlider, ThresholdCheck, GrayscaleCheck, InvertCheck, ResetEditsButton,
    };

    // Opening one group closes the others, so the list stays short.
    private void ImageGroup_Expanding(Expander sender, ExpanderExpandingEventArgs args)
    {
        foreach (Expander group in new[] { OrientationSection, ToneSection, FiltersSection })
        {
            if (group != sender)
                group.IsExpanded = false;
        }
    }

    private async void RotateLeft_Click(object sender, RoutedEventArgs e) => await Rotate(-QuarterTurn);

    private async void RotateRight_Click(object sender, RoutedEventArgs e) => await Rotate(QuarterTurn);

    // Turns the image by `degrees` and stores the turn. The slider shows the turn in [-180, 180].
    private Task Rotate(double degrees)
    {
        Quietly(() => RotationSlider.Value = NormalizedDegrees(RotationSlider.Value + degrees));
        return CustomisationCommittedAsync();
    }

    // The turn in [-180, 180] degrees, as the Rotation slider shows it and the core keeps it. A turn in the range is kept as typed,
    // and another turn is wrapped into it.
    internal static double NormalizedDegrees(double degrees) =>
        degrees is >= -180 and <= 180 ? degrees : ((degrees + 180) % 360 + 360) % 360 - 180;

    // A slider follows its drag in the preview. Its value is stored on release (WireSliders).
    private void Customisation_ValueChanged(object sender, RangeBaseValueChangedEventArgs e) => CustomisationChanged();

    // A toggle or a check box: the change is stored at once.
    private async void Customisation_Click(object sender, RoutedEventArgs e) => await CustomisationCommittedAsync();

    // The sliders store their value when the pointer is released or a key is lifted. A slider handles both events, so they are
    // wired with handledEventsToo.
    private void WireSliders()
    {
        foreach (Slider slider in new[] { RotationSlider, BrightnessSlider, ContrastSlider, GammaSlider, BlurSlider, ThresholdSlider })
        {
            slider.AddHandler(UIElement.PointerReleasedEvent, new PointerEventHandler(Slider_PointerReleased), true);
            slider.AddHandler(UIElement.KeyUpEvent, new KeyEventHandler(Slider_KeyUp), true);
        }
    }

    private async void Slider_PointerReleased(object sender, PointerRoutedEventArgs e) => await CustomisationCommittedAsync();

    private async void Slider_KeyUp(object sender, KeyRoutedEventArgs e) => await CustomisationCommittedAsync();

    // A control changed: the geometry and the adjustments follow the controls, and the preview follows them.
    private void CustomisationChanged()
    {
        if (_quiet || _edited == null)
            return;
        _geometry = new ImageGeometry(RotationSlider.Value, MirrorHorizontalToggle.IsChecked == true,
                                      MirrorVerticalToggle.IsChecked == true);
        _adjustments = _adjustments with
        {
            Brightness = BrightnessSlider.Value,
            Contrast = ContrastSlider.Value,
            Gamma = GammaOf(GammaSlider.Value),
            Blur = BlurSlider.Value,
            Threshold = ThresholdOf(ThresholdCheck.IsChecked == true, ThresholdSlider.Value),
            Grayscale = GrayscaleCheck.IsChecked == true,
            Invert = InvertCheck.IsChecked == true,
        };
        ApplyEditorState();
        RefreshPreview();
    }

    // A change that is final (a toggle, a rotation, a release): the controls are read, then stored.
    private Task CustomisationCommittedAsync()
    {
        CustomisationChanged();
        return CommitCustomisationAsync();
    }

    private Task CommitCustomisationAsync() =>
        CommitAsync(edited => SaveCustomisationAsync(edited.Facts.Id, "Edit of \"" + edited.Facts.Name + "\""));

    // The threshold while its check is on: the slider value rounded to a whole number (Math.Round rounds a half to the even
    // neighbour), null (off) otherwise.
    internal static int? ThresholdOf(bool enabled, double slider) => enabled ? (int)Math.Round(slider) : null;

    // The gamma stored from the slider, rounded to one decimal: a step of 0.1 can leave a binary rounding error, such as
    // 1.0000000000000002. Math.Round rounds a half away from zero.
    internal static double GammaOf(double slider) => Math.Round(slider, 1, MidpointRounding.AwayFromZero);

    // The values of Reset all edits: the rotation, the mirrors, the tones and the filters return to their defaults. The
    // other values are kept as they are.
    internal static (ImageGeometry Geometry, ImageAdjustments Adjustments) ResetEdits(ImageGeometry geometry,
                                                                                    ImageAdjustments adjustments) =>
        (geometry with { RotationDeg = 0, FlipHorizontal = false, FlipVertical = false },
         adjustments with
         {
             Brightness = 0, Contrast = 0, Gamma = 1, Blur = 0, Threshold = null, Grayscale = false, Invert = false,
             InvertMode = "auto",
         });

    private async void ResetEdits_Click(object sender, RoutedEventArgs e)
    {
        (_geometry, _adjustments) = ResetEdits(_geometry, _adjustments);
        ShowCustomisation();
        ApplyEditorState();
        RefreshPreview();
        await CommitCustomisationAsync();
    }

    // The controls of the Customisation tab show the geometry and the adjustments of the editor.
    private void ShowCustomisation()
    {
        Quietly(() =>
        {
            RotationSlider.Value = NormalizedDegrees(_geometry.RotationDeg);
            MirrorHorizontalToggle.IsChecked = _geometry.FlipHorizontal;
            MirrorVerticalToggle.IsChecked = _geometry.FlipVertical;
            BrightnessSlider.Value = _adjustments.Brightness;
            ContrastSlider.Value = _adjustments.Contrast;
            GammaSlider.Value = _adjustments.Gamma;
            BlurSlider.Value = _adjustments.Blur;
            ThresholdCheck.IsChecked = _adjustments.Threshold != null;
            ThresholdSlider.Value = _adjustments.Threshold ?? DefaultThreshold;
            GrayscaleCheck.IsChecked = _adjustments.Grayscale;
            InvertCheck.IsChecked = _adjustments.Invert;
        });
    }

    // Stores the geometry and the adjustments when they differ from the stored ones. True when they are stored, or unchanged.
    private async Task<bool> SaveCustomisationAsync(uint id, string operation)
    {
        if (JobsEntry.ImageGeometryOf(Session, id) != _geometry)
        {
            (SessionResult result, string? problem) = await JobsEntry.SetImageGeometryAsync(Session, id, _geometry);
            if (!result.Succeeded)
                return Refused(result, problem, operation, result.Unchanged, "Try again.");
        }
        if (JobsEntry.ImageAdjustmentsOf(Session, id) != _adjustments)
        {
            (SessionResult result, string? problem) = await JobsEntry.SetImageAdjustmentsAsync(Session, id, _adjustments);
            if (!result.Succeeded)
                return Refused(result, problem, operation, result.Unchanged, "Try again.");
        }
        return true;
    }

    // ---- the preview ----

    // Shows the image as customised, its height in the width label, and the anchored nails of it when their sub-tab is shown. A
    // request that a newer one overtakes shows nothing.
    private void RefreshPreview()
    {
        _ = UpdatePreviewAsync();
        _ = ShowHeightAsync();
        RefreshAnchoredPreview();
    }

    // The one place that sets the stage image, with the id of the image it is of and its pixel size. (null, null, null) empties the stage.
    private void SetStageImage(uint? id, Microsoft.UI.Xaml.Media.ImageSource? source, (int Width, int Height)? pixels)
    {
        _stageImageId = id;
        _stagePixels = pixels;
        PreviewStage.SetPicture(source);
        ShowStageFrame();
    }

    // Frames the image on the stage at the width in cm, with the height that follows the pixel ratio of the image as customised. With no
    // image, the stage has no frame.
    private void ShowStageFrame()
    {
        (double widthMm, double heightMm) = _stagePixels is { } pixels
            ? PreviewFrameMm(WidthCmBox.Value, pixels.Width, pixels.Height)
            : (0.0, 0.0);
        PreviewStage.SetFrame(widthMm, heightMm);
    }

    private async Task UpdatePreviewAsync()
    {
        if (_edited is not { } edited)
            return;
        int ticket = ++_previewTicket;
        // An image of another id leaves the stage now, not when the new one is decoded.
        if (_stageImageId != edited.Facts.Id)
            SetStageImage(null, null, null);
        ImageGeometry geometry = _geometry;
        ImageAdjustments adjustments = _adjustments;
        try
        {
            PreviewSource source = await PreviewSourceAsync(edited.Facts.Id);
            RgbaImage shown = await CustomisedAsync(source, geometry, adjustments);
            byte[] png = await Images.EncodePngAsync(shown);
            // The picture is decoded before it replaces the one on the stage, which keeps the previous picture until then.
            var picture = await PngSource.DecodeAsync(png);
            if (ticket == _previewTicket && IsEditing(edited))
                SetStageImage(edited.Facts.Id, picture, (shown.Width, shown.Height));
        }
        catch (ImageException ex)
        {
            Notice.Error("Preview of \"" + edited.Facts.Name + "\"", ex.Message, NothingChanged, "Choose another image.");
        }
    }

    // The source of the preview: the stored image, decoded once per image and cleared when a replacement is stored.
    private async Task<PreviewSource> PreviewSourceAsync(uint id)
    {
        if (_previewSource is { } kept && kept.Id == id)
            return kept;
        DecodedImage full = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, Session, id));
        PreviewSource source = await CopyOfAsync(full.Image, id);
        _previewSource = source;
        return source;
    }

    // A copy of the image of at most PreviewMaxSide px. Its blur is scaled to the copy, as the job preview scales it.
    private static async Task<PreviewSource> CopyOfAsync(RgbaImage full, uint id)
    {
        RgbaImage copy = await Images.MakeThumbnailAsync(full, PreviewMaxSide);
        double scale = Math.Max(copy.Width, copy.Height) / (double)Math.Max(full.Width, full.Height);
        return new PreviewSource(copy, scale, id);
    }

    // The flags of the mirrors of a geometry (ImageOperations.FlipHorizontal, FlipVertical).
    private static uint FlipsOf(ImageGeometry geometry) =>
        (geometry.FlipHorizontal ? ImageOperations.FlipHorizontal : 0u) | (geometry.FlipVertical ? ImageOperations.FlipVertical : 0u);

    // The image as the settings make it: turned and mirrored over the whole canvas (loomora_image_crop_rotate), then adjusted
    // (loomora_image_adjust).
    private static async Task<RgbaImage> CustomisedAsync(PreviewSource source, ImageGeometry geometry, ImageAdjustments adjustments)
    {
        RgbaImage turned = await ImageOperations.CropRotateAsync(source.Copy, FlipsOf(geometry), geometry.RotationDeg, 0, 0, 0, 0);
        uint levels = (adjustments.Grayscale ? ImageOperations.Grayscale : 0u)
                      | (adjustments.Threshold != null ? ImageOperations.Threshold : 0u)
                      | (adjustments.Invert ? ImageOperations.Invert : 0u);
        return await ImageOperations.AdjustAsync(turned, adjustments.Brightness, adjustments.Contrast, adjustments.Gamma,
                                                 adjustments.Blur * source.BlurScale, adjustments.Threshold ?? DefaultThreshold, levels);
    }
}
