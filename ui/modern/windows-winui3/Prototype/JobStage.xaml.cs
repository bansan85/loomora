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

// The adjustments of the picture on the Composition tab, with the keys and ranges of images.<id>.adjustments (ADR 0025): brightness
// and contrast -100 to 100, gamma 0.1 to 3, blur 0 to 10, threshold 0 to 255 (null while its step is off), grayscale and invert.
public sealed record StageAdjustments(double Brightness, double Contrast, double Gamma, double Blur, int? Threshold,
    bool Grayscale, bool Invert);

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

    // The canvas of the picture under its rotation, as CompositionTargetAsync measures it: the size of the picture after the
    // rotation, before any crop, the same size the page's conversion measures. Kept with its picture and rotation (DisplayedSizeOf).
    private (RgbaImage Source, double Rotation, int Width, int Height)? _canvas;

    // True while a new whole picture waits for its picture to be decoded (FrameWholePictureAsync). StartEdit sets it, a stored
    // geometry given by the page (Geometry) cancels it.
    private bool _wholePending;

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

    // What the arrow keys move: the layout (the default), or the picture or the crop frame after a press on it.
    private StageDrag _nudgeTarget = StageDrag.Layout;
    private (double X, double Y) _dragPointer;
    private (double X, double Y) _dragOffset;
    private (double X, double Y) _lastValid;

    // The pointer and the edit at the press of a picture or a crop drag, and the edges the press grabbed (crop).
    private Point _dragStart;
    private ImageEdit _dragEdit = ImageEdit.None;
    private bool _grabLeft;
    private bool _grabRight;
    private bool _grabTop;
    private bool _grabBottom;

    // The cursor shape last set on the stage, so that the cursor object is created only when it changes.
    private InputSystemCursorShape _cursorShape = InputSystemCursorShape.Arrow;
    private bool _cursorSet;

    // The rulers: the height of the top ruler and the width of the left one, in px. The ruler marks are rebuilt only when
    // the stage's size or the scale changes (the key below).
    private const double RulerTopPx = 22;
    private const double RulerLeftPx = 40;
    private const double MinMarkSpacingPx = 2;
    private (double Width, double Height, double Scale) _rulerKey = (-1, -1, -1);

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

    // The distance from an edge or a corner of the crop frame where a press grabs it, and the smallest side of the crop, in px.
    private const double CropGripPx = 10;
    private const double MinCropPx = 16;

    // The drawn grips of the crop frame: a square of twice this half side (8 px).
    private const double GripHalfPx = 4;

    // The zoom of one wheel notch or one + or - key, in percent (the slider's step).
    private const double ZoomStepPercent = 5;

    // An arrow key moves the picture or the crop frame by 1 stage px, or by 10 px with Shift.
    private const double PictureNudgePx = 1;
    private const double PictureNudgeShiftPx = 10;

    // The + and - keys of the main keyboard (VK_OEM_PLUS, VK_OEM_MINUS): WinUI's VirtualKey has no name for them.
    private const VirtualKey OemPlusKey = (VirtualKey)0xBB;
    private const VirtualKey OemMinusKey = (VirtualKey)0xBD;

    private enum StageDrag
    {
        None,
        Layout,
        Picture,
        Crop,
    }

    public JobStage()
    {
        InitializeComponent();
        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
        SetBoardColour(null);
    }

    // The colour of the board on the Composition tab: the support's colour as "#RRGGBB", or null for the neutral board. The
    // page gives it with the support; it has no effect outside LayoutMode.
    public void SetBoardColour(string? hex)
    {
        BoardPath.Fill = StageGraphics.BoardBrush(hex);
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
            if (!value && _cursorSet)
            {
                _cursorSet = false;
                Stage.StageCursor = null;
            }
            _layoutMode = value;
            StageFocus.IsTabStop = value;
            // The page's rail carries the controls of this one on the Composition tab: this rail is collapsed there.
            RailScroll.Visibility = value ? Visibility.Collapsed : Visibility.Visible;
            RailColumn.Width = value ? new GridLength(0) : new GridLength(320);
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

    // Raised on each change of the picture's geometry on the Composition tab: by the controls, by a drag of the picture or the
    // crop frame, and by a reset. The adjustments are not part of the geometry.
    public event EventHandler? GeometryChanged;

    // The geometry of the picture on the Composition tab. The getter gives the values as fractions of the picture as shown.
    // The setter loads them into the controls without raising events; a value that is not finite is ignored.
    public CompositionGeometry? Geometry
    {
        get => GeometryOf(_edit);
        set
        {
            if (value == null || !AllFinite(value))
                return;
            // A stored geometry replaces the whole picture of a new composition (see _wholePending).
            _wholePending = false;
            CompositionGeometry g = value;
            double zoom = Math.Clamp(g.ZoomPercent, 50, 200);
            double shownWidth = Picture.Width * zoom / 100;
            double shownHeight = Picture.Height * zoom / 100;
            double panX = g.PanX * shownWidth;
            double panY = g.PanY * shownHeight;
            // The composition is rectangular: the stored fit is not read, the picture is always rectangular (see Apply).
            SetEdit(_edit with
            {
                Rotation = WrapAngle(g.Rotation),
                FlipHorizontal = g.FlipHorizontal,
                FlipVertical = g.FlipVertical,
                Zoom = zoom,
                PanX = panX,
                PanY = panY,
                FrameLeft = (g.CropX - 0.5) * shownWidth + panX,
                FrameTop = (g.CropY - 0.5) * shownHeight + panY,
                FrameWidth = g.CropWidth * shownWidth,
                FrameHeight = g.CropHeight * shownHeight,
                Fit = "Rectangular",
                Centring = CentringText(g.Centring),
            });
        }
    }

    // The adjustments of the picture on the Composition tab. The getter gives the values of the edit. The setter applies them:
    // the preview follows, and AdjustmentsChanged is raised. A value that is not finite is ignored; nothing is clamped (the
    // backend refuses a value out of range on save).
    public StageAdjustments Adjustments
    {
        get => AdjustmentsOf(_edit);
        set
        {
            if (!AllFinite(value))
                return;
            Apply(_edit with
            {
                Brightness = value.Brightness,
                Contrast = value.Contrast,
                Gamma = value.Gamma,
                Blur = value.Blur,
                Threshold = value.Threshold,
                Grayscale = value.Grayscale,
                Invert = value.Invert,
            });
        }
    }

    // Raised on the Composition tab when the adjustments change: by the setter, or by a change of the edit.
    public event EventHandler? AdjustmentsChanged;

    // The conversion of the stage's geometry to the stored one of a composition, given the size of the picture after its
    // rotation. The page gives it (CompositionPage.ToStored, the only conversion); the stage draws the composition picture
    // from it on the Composition tab.
    internal Func<CompositionGeometry, (int Width, int Height), Loomora.WinUI.Session.CompositionGeometry>? StoredOf { get; set; }

    // The edit of the job, as the controls set it.
    internal ImageEdit Edit => _edit;

    // Shows the job: the frame of the support, the controls set from the edit, and the picture of the input when there
    // is one. Without an input, the stage shows the settings and only applies them.
    internal void Start(SupportRow? support, ImageEdit start, ImageEditInput? input)
    {
        _support = support;
        _input = input;
        _edit = StartEdit(start);
        LoadControls(_edit);
        Render();
        if (input != null)
            LoadPicture(input);
    }

    // The edit a choice starts with: on the Composition tab a new composition has the whole picture (see WholePicture), the
    // Compute path keeps the edit it is given. Until the picture is decoded the whole picture is framed on the box; then its
    // displayed size is taken (FrameWholePictureAsync).
    private ImageEdit StartEdit(ImageEdit start)
    {
        _wholePending = _layoutMode;
        return _layoutMode ? WholePicture(start, (Picture.Width, Picture.Height)) : start;
    }

    // The whole picture as the crop: the frame is the displayed picture (shown: its size after the fit in the box, centred on the
    // box, as the composition stores it: CropX 0, CropY 0, CropWidth 1, CropHeight 1), at zoom 100 %, with no turn and no mirror,
    // a rectangular fit centred on the subject. The adjustments are those of start.
    private static ImageEdit WholePicture(ImageEdit start, (double Width, double Height) shown) => start with
    {
        Rotation = 0,
        FlipHorizontal = false,
        FlipVertical = false,
        Zoom = 100,
        PanX = 0,
        PanY = 0,
        FrameLeft = -shown.Width / 2,
        FrameTop = -shown.Height / 2,
        FrameWidth = shown.Width,
        FrameHeight = shown.Height,
        Fit = "Rectangular",
        Centring = "Centre on the subject",
    };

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
        // The Composition tab has no fit control: its picture is always rectangular.
        if (_layoutMode)
            next = next with { Fit = "Rectangular" };
        bool processed = NeedsPreview(next);
        ImageEdit before = _edit;
        _edit = next;
        Render();
        // The geometry event comes first (the rail follows it), then the composition target is rebuilt from the new geometry.
        RaiseLayoutChanges(before);
        if (processed)
            RefreshPreview();
    }

    // The events of the composition, on the Composition tab only: the geometry and the adjustments, when the change of the edit
    // altered them. The Compute path raises none.
    private void RaiseLayoutChanges(ImageEdit before)
    {
        if (!_layoutMode)
            return;
        if (GeometryOf(before) != GeometryOf(_edit))
            GeometryChanged?.Invoke(this, EventArgs.Empty);
        if (AdjustmentsOf(before) != AdjustmentsOf(_edit))
            AdjustmentsChanged?.Invoke(this, EventArgs.Empty);
    }

    // Replaces the edit and shows it: the controls are loaded without raising their events, and the preview is asked again
    // only when the processing changed.
    private void SetEdit(ImageEdit next)
    {
        bool processed = NeedsPreview(next);
        _edit = next;
        LoadControls(next);
        Render();
        if (processed)
            RefreshPreview();
    }

    // The geometry of an edit, as fractions of the picture as shown (its size times the zoom). The pan and the crop are measured
    // from the centre of the picture, the crop from its top left corner.
    private CompositionGeometry GeometryOf(ImageEdit edit)
    {
        double zoom = edit.Zoom / 100;
        double shownWidth = Picture.Width * zoom;
        double shownHeight = Picture.Height * zoom;
        return new CompositionGeometry(
            ((edit.Rotation % 360) + 360) % 360,
            edit.FlipHorizontal,
            edit.FlipVertical,
            edit.Zoom,
            edit.PanX / shownWidth,
            edit.PanY / shownHeight,
            0.5 + (edit.FrameLeft - edit.PanX) / shownWidth,
            0.5 + (edit.FrameTop - edit.PanY) / shownHeight,
            edit.FrameWidth / shownWidth,
            edit.FrameHeight / shownHeight,
            "rectangular",
            CentringKey(edit.Centring));
    }

    // The composition's target of the picture under an edit (Composition tab): the geometry as the page stores it (StoredOf),
    // and the adjustments of the edit, through ImageEditPipeline.BuildTargetAsync. Null when the page gives no conversion.
    private async Task<RgbaImage?> CompositionTargetAsync(RgbaImage picture, ImageEdit edit)
    {
        Func<CompositionGeometry, (int Width, int Height), Loomora.WinUI.Session.CompositionGeometry>? storedOf = StoredOf;
        if (storedOf == null)
            return null;
        CompositionGeometry geometry = GeometryOf(edit);
        (int width, int height) = await ImageOperations.CanvasSizeAsync(picture, 0, geometry.Rotation);
        _canvas = (picture, geometry.Rotation, width, height);
        return await ImageEditPipeline.BuildTargetAsync(picture, storedOf(geometry, (width, height)), CompositionAdjustmentsOf(edit));
    }

    // The adjustments of an edit, as the Adjustments value gives them.
    private static StageAdjustments AdjustmentsOf(ImageEdit edit) =>
        new StageAdjustments(edit.Brightness, edit.Contrast, edit.Gamma, edit.Blur,
            edit.Threshold == null ? null : (int?)Math.Round(edit.Threshold.Value), edit.Grayscale, edit.Invert);

    // The adjustments of an edit as the composition's target takes them. The invert mode is the page's: the target does not read it.
    private static Loomora.WinUI.Session.CompositionAdjustments CompositionAdjustmentsOf(ImageEdit edit)
    {
        StageAdjustments a = AdjustmentsOf(edit);
        return new Loomora.WinUI.Session.CompositionAdjustments(a.Brightness, a.Contrast, a.Gamma, a.Blur, a.Threshold,
            a.Grayscale, a.Invert, "auto");
    }

    private static bool AllFinite(StageAdjustments a) =>
        double.IsFinite(a.Brightness) && double.IsFinite(a.Contrast) && double.IsFinite(a.Gamma) && double.IsFinite(a.Blur);

    private static bool AllFinite(CompositionGeometry g) =>
        double.IsFinite(g.Rotation) && double.IsFinite(g.ZoomPercent) && double.IsFinite(g.PanX) && double.IsFinite(g.PanY)
        && double.IsFinite(g.CropX) && double.IsFinite(g.CropY) && double.IsFinite(g.CropWidth) && double.IsFinite(g.CropHeight);

    private static string CentringKey(string centring) => centring switch
    {
        "Centre on the frame" => "frame",
        "Manual" => "manual",
        _ => "subject",
    };

    private static string CentringText(string key) => key switch
    {
        "frame" => "Centre on the frame",
        "manual" => "Manual",
        _ => "Centre on the subject",
    };

    // The settings that change the picture the preview shows. The zoom, the pan and the frame belong to the stage:
    // they move the picture on the stage without a new preview.
    private static ImageEdit Processing(ImageEdit edit) => edit with
    {
        Zoom = 100, PanX = 0, PanY = 0, FrameLeft = 0, FrameTop = 0, FrameWidth = 0, FrameHeight = 0,
        Centring = string.Empty,
    };

    // Whether a change of the edit needs a new preview: a change of the processing, and on the Composition tab any change of
    // the geometry, since the composition's picture is the crop (a move or a zoom changes it).
    private bool NeedsPreview(ImageEdit next) =>
        Processing(next) != Processing(_edit) || (_layoutMode && GeometryOf(next) != GeometryOf(_edit));

    // Decodes the picture of the input, then shows it with the current settings. A new whole picture is framed on it first.
    private async void LoadPicture(ImageEditInput input)
    {
        DecodedPicture picture;
        try
        {
            picture = await ImageEditPipeline.LoadSourceAsync(input);
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
            return;
        }
        _picture = picture;
        if (_wholePending)
            await FrameWholePictureAsync(picture);
        RefreshPreview();
    }

    // The frame of a new whole picture takes the displayed size of the picture, known now that it is decoded (the whole picture
    // has rotation 0, so its canvas is the picture itself). A stored geometry given meanwhile, or a newer picture, cancels it.
    private async Task FrameWholePictureAsync(DecodedPicture picture)
    {
        try
        {
            (int width, int height) = await ImageOperations.CanvasSizeAsync(picture.Image, 0, 0);
            if (!_layoutMode || !_wholePending || !ReferenceEquals(picture, _picture))
                return;
            _wholePending = false;
            Apply(WholePicture(_edit, FittedSize(width, height)));
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
        }
    }

    // Shows the picture processed with the current settings. On the Composition tab two pictures are shown: the source
    // picture, the whole picture with the same settings and no crop (under the frame and outside it), and the composition's
    // target (CompositionTargetAsync), the picture that Compute nails and Compute path use, drawn in the crop frame. In the
    // Compute path it is the job preview (ImageEditPipeline.PreviewAsync). All run on a worker thread.
    private async void RefreshPreview()
    {
        if (_picture == null)
            return;
        RgbaImage picture = _picture.Image;
        int version = ++_previewVersion;
        ImageEdit edit = _edit;
        try
        {
            RgbaImage? processed = _layoutMode
                ? await CompositionTargetAsync(picture, edit)
                : await ImageEditPipeline.PreviewAsync(picture, edit, _support);
            if (processed == null)
                return;
            byte[] png = await Pictures.MakeThumbnailPngAsync(processed, ImageEditPipeline.PreviewMaxSide);
            if (_layoutMode)
            {
                // The source picture: the whole picture with the same settings, without the crop.
                RgbaImage source = await ImageEditPipeline.PreviewAsync(picture, edit, null);
                byte[] sourcePng = await Pictures.MakeThumbnailPngAsync(source, ImageEditPipeline.PreviewMaxSide);
                if (version != _previewVersion)
                    return;
                PreviewImage.Source = await ToBitmapAsync(sourcePng);
                TargetImage.Source = await ToBitmapAsync(png);
                PreviewIcon.Visibility = Visibility.Collapsed;
            }
            else
            {
                if (version != _previewVersion)
                    return;
                PreviewImage.Source = await ToBitmapAsync(png);
                PreviewIcon.Visibility = Visibility.Collapsed;
            }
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
        TargetImage.Visibility = _layoutMode ? Visibility.Visible : Visibility.Collapsed;

        double left;
        double top;
        double width;
        double height;
        if (_support != null && !_layoutMode)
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
            CropFrame.CornerRadius = new CornerRadius(_layoutMode && _edit.Fit == "Circular" ? width / 2 : 0);
            StageCaption.Text = "Drag an edge of the blue frame to resize it. Drag the picture to move it under the frame.";
        }

        CropFrame.Width = width;
        CropFrame.Height = height;
        Canvas.SetLeft(CropFrame, cx + left);
        Canvas.SetTop(CropFrame, cy + top);
        // The composition picture fills the crop frame (LayoutMode).
        TargetImage.Width = width;
        TargetImage.Height = height;
        Canvas.SetLeft(TargetImage, cx + left);
        Canvas.SetTop(TargetImage, cy + top);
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
        BoardPath.Visibility = visibility;
        DimPath.Visibility = visibility;
        GripsPath.Visibility = visibility;
        RulerTop.Visibility = visibility;
        RulerLeft.Visibility = visibility;
        RulerTicksPath.Visibility = visibility;
        RulerLabels.Visibility = visibility;
        SupportPath.Visibility = visibility;
        LayoutOutlinePath.Visibility = visibility;
        NailsPath.Visibility = visibility;
        ReadoutText.Visibility = visibility;
        // The caption and the readout keep clear of the rulers on the Composition tab.
        StageCaption.Margin = _layoutMode ? new Thickness(RulerLeftPx + 8, RulerTopPx + 8, 20, 20) : new Thickness(20);
        if (!_layoutMode)
            return;
        Canvas.SetLeft(ReadoutText, RulerLeftPx + 8);
        Canvas.SetTop(ReadoutText, Stage.ActualHeight - 56);
        BoardPath.Data = OutlineGeometry(filled: true);
        SupportPath.Data = OutlineGeometry();
        LayoutOutlinePath.Data = OutlineGeometry();
        NailsPath.Data = NailsGeometry();
        DimPath.Data = StageGraphics.DimOutside(Stage.ActualWidth, Stage.ActualHeight,
            new Rect(CentreX + _edit.FrameLeft, CentreY + _edit.FrameTop, _edit.FrameWidth, _edit.FrameHeight),
            _edit.Fit == "Circular");
        GripsPath.Data = CropGripsGeometry();
        RenderRulers();
        ApplyLayoutOffset();
    }

    // The grips of the crop frame: a square of GripHalfPx on each corner and on the middle of each edge, on the frame's line.
    private Geometry CropGripsGeometry()
    {
        double left = CentreX + _edit.FrameLeft;
        double top = CentreY + _edit.FrameTop;
        double right = left + _edit.FrameWidth;
        double bottom = top + _edit.FrameHeight;
        double middleX = (left + right) / 2;
        double middleY = (top + bottom) / 2;
        Point[] centres =
        {
            new Point(left, top), new Point(middleX, top), new Point(right, top),
            new Point(left, middleY), new Point(right, middleY),
            new Point(left, bottom), new Point(middleX, bottom), new Point(right, bottom),
        };
        var group = new GeometryGroup();
        foreach (Point c in centres)
            group.Children.Add(new RectangleGeometry
            {
                Rect = new Rect(c.X - GripHalfPx, c.Y - GripHalfPx, 2 * GripHalfPx, 2 * GripHalfPx),
            });
        return group;
    }

    // The millimetre rulers: the top ruler and the left one, marked every 10 mm from the centre of the support (0 mm), with a
    // label every 50 mm. The marks are rebuilt only when the stage's size or the scale changes.
    private void RenderRulers()
    {
        double width = Stage.ActualWidth;
        double height = Stage.ActualHeight;
        if ((width, height, _mmScale) == _rulerKey)
            return;
        _rulerKey = (width, height, _mmScale);
        RulerTop.Width = width;
        RulerTop.Height = RulerTopPx;
        RulerLeft.Width = RulerLeftPx;
        RulerLeft.Height = height;
        RulerLabels.Children.Clear();
        var ticks = new GeometryGroup();
        // The marks are drawn while they are at least MinMarkSpacingPx apart (a huge support would give a dense, useless ruler).
        if (10 * _mmScale >= MinMarkSpacingPx)
        {
            // The visible marks, as multiples of 10 mm (k times 10 mm), from the first one at or after each edge of the stage.
            for (int k = (int)Math.Ceiling(-CentreX / _mmScale / 10); k * 10 * _mmScale <= width - CentreX; k++)
            {
                double x = CentreX + k * 10 * _mmScale;
                AddMark(ticks, k, new Point(x, RulerTopPx - (k % 5 == 0 ? 10 : 5)), new Point(x, RulerTopPx), x + 3, 3);
            }
            for (int k = (int)Math.Ceiling(-CentreY / _mmScale / 10); k * 10 * _mmScale <= height - CentreY; k++)
            {
                double y = CentreY + k * 10 * _mmScale;
                AddMark(ticks, k, new Point(RulerLeftPx - (k % 5 == 0 ? 10 : 5), y), new Point(RulerLeftPx, y), 3, y - 2);
            }
        }
        RulerTicksPath.Data = ticks;
    }

    // Adds one mark: its tick, and for a mark every 50 mm (k a multiple of 5) its label at (left, top).
    private void AddMark(GeometryGroup ticks, int k, Point from, Point to, double left, double top)
    {
        ticks.Children.Add(new LineGeometry { StartPoint = from, EndPoint = to });
        if (k % 5 != 0)
            return;
        var label = new TextBlock { Text = (k * 10).ToString(CultureInfo.InvariantCulture), FontSize = 12 };
        Canvas.SetLeft(label, left);
        Canvas.SetTop(label, top);
        RulerLabels.Children.Add(label);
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
    private Geometry? OutlineGeometry(bool filled = false)
    {
        if (_outline == null || _outline.Points.Count < 3)
            return null;
        IReadOnlyList<(double X, double Y)> points = _outline.Points;
        var figure = new PathFigure { StartPoint = ToStage(points[0].X, points[0].Y), IsClosed = true, IsFilled = filled };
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

    // On the Composition tab a press starts a drag: on a nail or on the layout outline, the layout; else on an edge or a corner of
    // the crop frame, the frame; elsewhere, the picture. The Compute path has no pointer edit.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        Point p = e.GetCurrentPoint(Stage).Position;
        (double x, double y) = ToMm(p);
        if (NailAt(x, y) >= 0 || NearLayoutOutline(x, y))
        {
            _drag = StageDrag.Layout;
            _dragPointer = (x, y);
            _dragOffset = _offset;
            _lastValid = _offset;
        }
        else
        {
            EdgesAt(p, out _grabLeft, out _grabRight, out _grabTop, out _grabBottom);
            _drag = _grabLeft || _grabRight || _grabTop || _grabBottom ? StageDrag.Crop : StageDrag.Picture;
            _dragStart = p;
            _dragEdit = _edit;
        }
        // The arrow keys then move the element pressed.
        _nudgeTarget = _drag;
        StageFocus.Focus(FocusState.Pointer);
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    // Without a drag the pointer shows its readout and its cursor. A drag follows the pointer.
    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        Point pointer = e.GetCurrentPoint(Stage).Position;
        if (_drag == StageDrag.None)
        {
            ShowPointer(pointer);
            SetCursor(HoverCursor(pointer));
            return;
        }
        if (_drag == StageDrag.Layout)
            MoveLayout(pointer);
        else if (_drag == StageDrag.Picture)
            MovePicture(pointer);
        else
            MoveCrop(pointer);
        e.Handled = true;
    }

    // The layout follows the pointer: up to CheckPerMoveLimit nails every move is checked; above it, the position is checked
    // on release (EndDrag).
    private void MoveLayout(Point pointer)
    {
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
    }

    // The picture moves under the frame by the pointer's move.
    private void MovePicture(Point pointer)
    {
        Apply(_dragEdit with
        {
            PanX = _dragEdit.PanX + pointer.X - _dragStart.X,
            PanY = _dragEdit.PanY + pointer.Y - _dragStart.Y,
        });
    }

    // The frame follows the edges and the corners the press grabbed. It stays inside the picture and at least MinCropPx on each
    // side: a grabbed edge stops at the picture's edge, or at the minimum size. A circular frame keeps its sides equal: the
    // side follows the edge dragged (the larger of the two for a corner), and the edges that are not dragged stay where they
    // were; the side stops where the frame would leave the picture.
    private void MoveCrop(Point pointer)
    {
        double dx = pointer.X - _dragStart.X;
        double dy = pointer.Y - _dragStart.Y;
        ImageEdit start = _dragEdit;
        (double picLeft, double picTop, double picRight, double picBottom) = PictureBounds(start);
        double left = start.FrameLeft;
        double top = start.FrameTop;
        double right = start.FrameLeft + start.FrameWidth;
        double bottom = start.FrameTop + start.FrameHeight;
        if (_grabLeft)
            left = Math.Min(Math.Max(left + dx, picLeft), right - MinCropPx);
        if (_grabRight)
            right = Math.Max(Math.Min(right + dx, picRight), left + MinCropPx);
        if (_grabTop)
            top = Math.Min(Math.Max(top + dy, picTop), bottom - MinCropPx);
        if (_grabBottom)
            bottom = Math.Max(Math.Min(bottom + dy, picBottom), top + MinCropPx);
        double width = right - left;
        double height = bottom - top;
        if (start.Fit == "Circular")
        {
            bool horizontal = _grabLeft || _grabRight;
            bool vertical = _grabTop || _grabBottom;
            double side = horizontal && vertical ? Math.Max(width, height) : horizontal ? width : height;
            // The room in the picture from the fixed edge of each direction: the left edge is fixed when the right one is dragged.
            double roomX = _grabLeft ? right - picLeft : picRight - left;
            double roomY = _grabTop ? bottom - picTop : picBottom - top;
            side = Math.Max(MinCropPx, Math.Min(side, Math.Min(roomX, roomY)));
            if (_grabLeft)
                left = right - side;
            if (_grabTop)
                top = bottom - side;
            width = side;
            height = side;
        }
        Apply(start with { FrameLeft = left, FrameTop = top, FrameWidth = width, FrameHeight = height });
    }

    // The edges of the crop frame the pointer is on, within the grip distance (only along the frame's own span).
    private void EdgesAt(Point p, out bool left, out bool right, out bool top, out bool bottom)
    {
        double frameLeft = CentreX + _edit.FrameLeft;
        double frameRight = frameLeft + _edit.FrameWidth;
        double frameTop = CentreY + _edit.FrameTop;
        double frameBottom = frameTop + _edit.FrameHeight;
        bool withinX = p.X >= frameLeft - CropGripPx && p.X <= frameRight + CropGripPx;
        bool withinY = p.Y >= frameTop - CropGripPx && p.Y <= frameBottom + CropGripPx;
        left = withinY && Math.Abs(p.X - frameLeft) <= CropGripPx;
        right = withinY && Math.Abs(p.X - frameRight) <= CropGripPx;
        top = withinX && Math.Abs(p.Y - frameTop) <= CropGripPx;
        bottom = withinX && Math.Abs(p.Y - frameBottom) <= CropGripPx;
    }

    // The cursor over the stage: a move over the layout, a resize over an edge or a corner of the frame, else the arrow.
    private InputSystemCursorShape HoverCursor(Point p)
    {
        (double x, double y) = ToMm(p);
        if (NailAt(x, y) >= 0 || NearLayoutOutline(x, y))
            return InputSystemCursorShape.SizeAll;
        EdgesAt(p, out bool left, out bool right, out bool top, out bool bottom);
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

    // A wheel notch zooms the picture (LayoutMode, not during a drag): the zoom changes by ZoomStepPercent, as additive steps.
    private void Stage_PointerWheelChanged(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode || _drag != StageDrag.None)
            return;
        int delta = e.GetCurrentPoint(Stage).Properties.MouseWheelDelta;
        if (delta == 0)
            return;
        StepZoom(Math.Sign(delta) * ZoomStepPercent);
        e.Handled = true;
    }

    // Changes the zoom by a step. On the Composition tab SetZoom applies it (the rail's slider is hidden there and is not kept in
    // step with the edit). The Compute path's slider keeps the value within its range and its change event applies it.
    private void StepZoom(double step)
    {
        if (_layoutMode)
        {
            SetZoom(_edit.Zoom + step);
            return;
        }
        ZoomSlider.Value = Math.Clamp(_edit.Zoom + step, ZoomSlider.Minimum, ZoomSlider.Maximum);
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
        else if ((_drag == StageDrag.Picture || _drag == StageDrag.Crop) && _edit != _dragEdit)
        {
            // The edit goes back to its value at the press; the geometry it had during the drag is reported again.
            _edit = _dragEdit;
            Render();
            GeometryChanged?.Invoke(this, EventArgs.Empty);
            RefreshPreview();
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
        // + and - zoom the picture, as the wheel does; a drag in progress keeps its zoom.
        if (e.Key is VirtualKey.Add or OemPlusKey or VirtualKey.Subtract or OemMinusKey)
        {
            e.Handled = true;
            if (_drag == StageDrag.None)
                StepZoom(e.Key is VirtualKey.Add or OemPlusKey ? ZoomStepPercent : -ZoomStepPercent);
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
        if (_drag != StageDrag.None)
            return;
        bool shift = IsShiftDown();
        if (_nudgeTarget == StageDrag.Picture)
        {
            double px = shift ? PictureNudgeShiftPx : PictureNudgePx;
            Apply(_edit with { PanX = _edit.PanX + dx * px, PanY = _edit.PanY + dy * px });
            return;
        }
        if (_nudgeTarget == StageDrag.Crop)
        {
            double px = shift ? PictureNudgeShiftPx : PictureNudgePx;
            Apply(KeepFrameInPicture(_edit with { FrameLeft = _edit.FrameLeft + dx * px, FrameTop = _edit.FrameTop + dy * px }));
            return;
        }
        if (_outline == null && _nails.Count == 0)
            return;
        double step = shift ? 1.0 : 0.1;
        // The offset is kept to 0.001 mm, so that repeated steps do not drift.
        (double X, double Y) candidate = (Math.Round(_offset.X + dx * step, 3), Math.Round(_offset.Y + dy * step, 3));
        if (TryMove(candidate))
            LayoutOffsetCommitted?.Invoke(this, _offset);
    }

    // The rectangle the picture takes in the box once fitted (Stretch Uniform, centred on the box: no offset from its centre), for a
    // picture of width x height pixels. CompositionPage's ScaleOf takes the same fit for the conversion of the stored fractions.
    private static (double Width, double Height) FittedSize(int width, int height)
    {
        double fitWidth = Math.Min(ImageEditPipeline.BoxWidth, ImageEditPipeline.BoxHeight * width / (double)height);
        double fitHeight = Math.Min(ImageEditPipeline.BoxHeight, ImageEditPipeline.BoxWidth * height / (double)width);
        return (fitWidth, fitHeight);
    }

    // The displayed size of the picture under the rotation of an edit, from the canvas measured for this picture and this rotation.
    // Null while that canvas is not known: no picture decoded yet, or a rotation not previewed yet.
    private (double Width, double Height)? DisplayedSizeOf(ImageEdit edit)
    {
        DecodedPicture? picture = _picture;
        if (_canvas is not { } canvas || picture == null || !ReferenceEquals(canvas.Source, picture.Image)
            || canvas.Rotation != GeometryOf(edit).Rotation || canvas.Width <= 0 || canvas.Height <= 0)
            return null;
        return FittedSize(canvas.Width, canvas.Height);
    }

    // The picture's bounds in the stage's coordinates from its centre, for an edit: the displayed picture (DisplayedSizeOf) scaled by
    // the zoom and moved by the pan (the placement of Render). Unbounded while the displayed size is not known.
    private (double Left, double Top, double Right, double Bottom) PictureBounds(ImageEdit edit)
    {
        if (DisplayedSizeOf(edit) is not { } shown)
            return (double.NegativeInfinity, double.NegativeInfinity, double.PositiveInfinity, double.PositiveInfinity);
        double halfWidth = shown.Width * edit.Zoom / 200;
        double halfHeight = shown.Height * edit.Zoom / 200;
        return (edit.PanX - halfWidth, edit.PanY - halfHeight, edit.PanX + halfWidth, edit.PanY + halfHeight);
    }

    // The crop frame kept inside the picture: a frame moved past an edge of the picture stops at that edge.
    private ImageEdit KeepFrameInPicture(ImageEdit edit)
    {
        (double left, double top, double right, double bottom) = PictureBounds(edit);
        return edit with
        {
            FrameLeft = Math.Min(Math.Max(edit.FrameLeft, left), right - edit.FrameWidth),
            FrameTop = Math.Min(Math.Max(edit.FrameTop, top), bottom - edit.FrameHeight),
        };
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

    // The zoom slider of the rail: on the Composition tab the picture scales around the crop frame (ZoomAroundFrame).
    private void Zoom_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        Change(edit => _layoutMode ? ZoomAroundFrame(edit, e.NewValue) : edit with { Zoom = e.NewValue });
    }

    // Sets the zoom of the composition (the page's Size slider; LayoutMode only): the picture scales around the crop frame.
    public void SetZoom(double percent)
    {
        if (!_layoutMode)
            return;
        Change(edit => ZoomAroundFrame(edit, Math.Clamp(percent, 50, 200)));
    }

    // The zoom on the Composition tab: the picture scales around the centre of the crop frame, and the frame keeps its place on
    // the stage. The pan moves by the same factor, so the point of the picture under the frame's centre stays there; the crop
    // the composition stores is then the same point of the picture at the new zoom. The frame is not resized.
    private static ImageEdit ZoomAroundFrame(ImageEdit edit, double percent)
    {
        double ratio = percent / edit.Zoom;
        double centreX = edit.FrameLeft + edit.FrameWidth / 2;
        double centreY = edit.FrameTop + edit.FrameHeight / 2;
        return edit with
        {
            Zoom = percent,
            PanX = centreX - ratio * (centreX - edit.PanX),
            PanY = centreY - ratio * (centreY - edit.PanY),
        };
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
        ImageEdit before = _edit;
        _edit = StartEdit(ImageEdit.None);
        LoadControls(_edit);
        Render();
        RaiseLayoutChanges(before);
        RefreshPreview();
        DecodedPicture? picture = _picture;
        if (_wholePending && picture != null)
            _ = FrameWholePictureAsync(picture);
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
