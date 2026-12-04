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

// The stage of a job, hosted by the Composition and Compute pages: the picture processed by the backend under the frame
// of the support's shape, with the rotation, zoom, fit and adjustments of one computation.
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

    // The high-resolution view of the Compute path (Stage_Tapped): shown or not, and the number of the last one made for it.
    private bool _detailOn;
    private int _detailVersion;
    // The longest side of the high-resolution view in px: a larger canvas is held to it, with its proportions.
    private const uint DetailMaxSide = 4096;

    // True while the controls are set from an edit, so that their events do not change it (also while XAML loads).
    private bool _loading = true;

    // The composition layer (LayoutMode only): the support outline and the nails of the layout, in mm from the centre of
    // the support, and the layout offset in mm. The Compute path never reads them.
    private bool _layoutMode;
    private SupportOutlineMm? _outline;
    // The shape of the layout (its zone), in mm from the centre of the support: null when none is shown.
    private SupportOutlineMm? _zone;
    private IReadOnlyList<LayoutNailMm> _nails = Array.Empty<LayoutNailMm>();
    // The message of the last refused move, so that a refusal repeated on each move is reported once.
    private string? _refusal;
    private double _mmScale = SupportSidePx / DefaultSupportMm;
    // The extent of the support in mm (width, height), read with the layout's outline (SetLayoutShapes).
    private (double Width, double Height) _supportMm = (DefaultSupportMm, DefaultSupportMm);
    private (double X, double Y) _offset;

    // The drag in progress, and what it needs to end or to be cancelled: the pointer and the offset at the press (in mm),
    // and the last offset the check accepted.
    private StageDrag _drag = StageDrag.None;

    // What the arrow keys move: the layout (the default), or the picture (also after a press on one of its handles).
    private StageDrag _nudgeTarget = StageDrag.Layout;
    private (double X, double Y) _dragPointer;
    private (double X, double Y) _dragOffset;
    private (double X, double Y) _lastValid;

    // The pointer and the edit at the press of a picture or a scale drag, and the edges of the picture outline the press grabbed.
    private Point _dragStart;
    private ImageEdit _dragEdit = ImageEdit.None;
    private bool _grabLeft;
    private bool _grabRight;
    private bool _grabTop;
    private bool _grabBottom;

    // The cursor shape last set on the stage, so that the cursor object is created only when it changes.
    private InputSystemCursorShape _cursorShape = InputSystemCursorShape.Arrow;
    private bool _cursorSet;

    // The millimetre rulers of the Composition tab (LayoutMode).
    private readonly MmRulers _rulers;

    // The zoom and the pan of the scene on the Composition tab (LayoutMode): the wheel zooms around the pointer, a drag of the empty
    // stage moves the view, the strip's buttons zoom and reset it. Every drawing (support, nails, picture, rulers) is placed with its
    // scale and its centre. The base view has _mmScale px per mm, centred on the stage; the view is the base one outside LayoutMode.
    private readonly StageView _view = new StageView();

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

    // The zoom of one + or - key, in percent (the slider's step), on the Compute path.
    private const double ZoomStepPercent = 5;

    // The size of one + or - key on the Composition tab: a ratio, so that the step is the same at any size
    // (logarithmic, as the Size slider). 1.05 is about 5 % at 100 %.
    private const double SizeRatioPerStep = 1.05;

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
        Scale,
        View,
    }

    public JobStage()
    {
        InitializeComponent();
        _rulers = new MmRulers(RulerTop, RulerLeft, RulerTicksPath, RulerLabels);
        _view.Changed += (sender, e) => Render();
        ViewTools.ZoomInRequested += (sender, e) => _view.ZoomAt(StageMiddle(), StageView.StepFactor);
        ViewTools.ZoomOutRequested += (sender, e) => _view.ZoomAt(StageMiddle(), 1 / StageView.StepFactor);
        ViewTools.ResetRequested += (sender, e) => _view.Reset();
        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
        ApplyDrawingStyle();
        SetSupportColour(null);
    }

    // Fills the support with its colour: the frame's background, "#rrggbb"; white when the text is not one (the core's default).
    // The fill is drawn behind the picture, on the Composition tab and the Compute path (LayoutMode).
    public void SetSupportColour(string? hex)
    {
        Windows.UI.Color colour = ColourOf(hex) ?? Windows.UI.Color.FromArgb(255, 0xFF, 0xFF, 0xFF);
        SupportFill.Fill = new SolidColorBrush(colour);
    }

    // The lines and colours of the drawings, from DrawingStyle, the same on every page. The support keeps the accent colour of
    // the theme (set in the XAML); the crop frame of the Compute path is the support, so it has the same line.
    private void ApplyDrawingStyle()
    {
        SupportPath.StrokeThickness = DrawingStyle.SupportThickness;
        CropFrame.BorderThickness = new Thickness(DrawingStyle.SupportThickness);
        ZonePath.Stroke = DrawingStyle.Brush(DrawingStyle.ShapeColor);
        ZonePath.StrokeThickness = DrawingStyle.ShapeThickness;
        ZonePath.StrokeDashArray = DrawingStyle.ShapeDashes();
        NailsPath.Fill = DrawingStyle.Brush(DrawingStyle.NailColor);
        PictureOutline.BorderBrush = DrawingStyle.Brush(DrawingStyle.PictureColor);
        PictureOutline.BorderThickness = new Thickness(DrawingStyle.PictureThickness);
        GripsPath.Fill = DrawingStyle.Brush(DrawingStyle.PictureColor);
    }

    // True on the Composition tab: the stage draws the layout (its support outline, nails and outline at the offset) and
    // accepts its drag. False is the Compute path: the stage is unchanged and raises none of the layout events.
    // The automation id of the stage on the Composition tab; the Compute nails preview gives its own.
    public string StageId { get; set; } = "composition.stage";

    // The prefix of the automation ids of the zoom strip ("<prefix>.stage-zoom-text", "<prefix>.zoom-out-button",
    // "<prefix>.zoom-in-button" and "<prefix>.reset-view-button"): the page's own, set before the stage is used.
    public string ViewIdPrefix
    {
        get => ViewTools.IdPrefix;
        set => ViewTools.IdPrefix = value;
    }

    // A read-only stage shows the composition as the Composition tab does, without the handles, the caption, or any edit: it takes
    // no key and no edit by the pointer (the Compute nails and Compute path previews). Its view can still be zoomed and moved.
    public bool ReadOnly
    {
        get => _readOnly;
        set
        {
            _readOnly = value;
            StageFocus.IsTabStop = _layoutMode && !value;
            Render();
        }
    }

    private bool _readOnly;

    // The message of the last failure to show the picture: a read-only stage has no caption of its own, so it shows this.
    private string _message = string.Empty;

    // Removes the picture from the stage: a composition with no picture shows the support and the nails only.
    public void ClearPicture()
    {
        _picture = null;
        _canvas = null;
        _input = null;
        PreviewImage.Source = null;
        TargetImage.Source = null;
        Render();
    }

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
            StageFocus.IsTabStop = value && !_readOnly;
            // The page's rail carries the controls of this one on the Composition tab: this rail is collapsed there.
            RailScroll.Visibility = value ? Visibility.Collapsed : Visibility.Visible;
            RailColumn.Width = value ? new GridLength(0) : new GridLength(320);
            if (value)
            {
                AutomationProperties.SetAutomationId(StageFocus, StageId);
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

    // Sets the shapes of the layout: the support outline (solid) and the nails (dots) at the current offset. The nails are in mm
    // from the centre of the support. The shape of the layout is set by SetLayoutZone.
    public void SetLayoutShapes(SupportOutlineMm outline, IReadOnlyList<LayoutNailMm> nails)
    {
        _outline = outline;
        _nails = nails;
        _mmScale = SupportSidePx / SupportSideMm(outline);
        // Another support starts at the view of the whole support; the same support (its nails changed) keeps the view.
        (double Width, double Height) extent = SupportExtentMm(outline);
        bool anotherSupport = extent != _supportMm;
        _supportMm = extent;
        if (anotherSupport)
            _view.Reset();
        RenderLayout();
    }

    // Sets the shape of the layout (its zone, the area its nails may lie in), in mm from the centre of the support like the nails.
    // It is drawn dashed and moves with the layout offset, as the nails do. Null hides it.
    public void SetLayoutZone(SupportOutlineMm? zone)
    {
        _zone = zone;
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
            double zoom = Math.Clamp(g.ZoomPercent, MinZoomPercent, MaxZoomPercent);
            (double boxWidth, double boxHeight) = PictureBox;
            double shownWidth = boxWidth * zoom / 100;
            double shownHeight = boxHeight * zoom / 100;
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
        _message = string.Empty;
        _support = support;
        _input = input;
        // The decoded picture of the previous input is dropped: until the new one is decoded, no preview is made from the old one.
        if (input != null)
        {
            _picture = null;
            _canvas = null;
        }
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
        return _layoutMode ? WholePicture(start, PictureBox) : start;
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
        (double boxWidth, double boxHeight) = PictureBox;
        double shownWidth = boxWidth * zoom;
        double shownHeight = boxHeight * zoom;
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
            Apply(WholePicture(_edit, FittedSize(width, height, PictureBox)));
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
            // The measured size of the picture places its outline and its handles (OutlineBounds).
            if (_layoutMode)
                Render();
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
        _message = message;
        StageCaption.Text = message;
        StageCaption.Visibility = Visibility.Visible;
    }

    // Places the picture and the frame on the stage. The picture moves under the fixed frame. The rotation and the
    // mirror are in the picture itself (the preview is the processed picture), so the stage only zooms and moves it.
    // The stage centre is the origin of the frame and of the picture's move.
    private void Render()
    {
        SyncView();
        double cx = CentreX;
        double cy = CentreY;
        // The edit and the frame are in px of the base view: the zoom of the view scales every length of them (it is 1 outside
        // LayoutMode).
        double view = _view.Zoom;
        // The box of the picture (PictureBox): its size is the one the geometry is measured in.
        (Picture.Width, Picture.Height) = PictureBox;

        double zoom = _edit.Zoom / 100.0 * view;
        PictureScale.ScaleX = zoom;
        PictureScale.ScaleY = zoom;
        PictureRotate.Angle = 0;
        PictureMove.X = _edit.PanX * view;
        PictureMove.Y = _edit.PanY * view;
        Canvas.SetLeft(Picture, cx - Picture.Width / 2);
        Canvas.SetTop(Picture, cy - Picture.Height / 2);
        // The source picture moves and scales under the frame; the composition target is not drawn over it (no duplicate).
        TargetImage.Visibility = Visibility.Collapsed;
        // On the Composition tab the crop shows by the dim outside it and the composition picture; the outline of the picture shows its size.
        CropFrame.Visibility = _layoutMode ? Visibility.Collapsed : Visibility.Visible;
        StageCaption.Visibility = _readOnly && _message.Length == 0 ? Visibility.Collapsed : Visibility.Visible;

        double left;
        double top;
        double width;
        double height;
        double radius;
        if (_support != null && !_layoutMode)
        {
            // The support's longer side is 280 px on screen; the frame takes its proportions, centred.
            double scale = 280.0 / Math.Max(_support.WidthMm, _support.HeightMm);
            width = _support.WidthMm * scale;
            height = _support.HeightMm * scale;
            left = -width / 2;
            top = -height / 2;
            radius = _edit.Fit == "Circular" ? Math.Min(width, height) / 2 : 0;
            StageCaption.Text = "Support: " + _support.Name + ", " + _support.WidthMm + " × " + _support.HeightMm + " mm";
        }
        else
        {
            left = _edit.FrameLeft;
            top = _edit.FrameTop;
            width = _edit.FrameWidth;
            height = _edit.FrameHeight;
            radius = _layoutMode && _edit.Fit == "Circular" ? width / 2 : 0;
            StageCaption.Text = _readOnly ? _message : "Drag a handle of the picture outline to scale the picture. Drag the picture to move it under the frame.";
        }

        CropFrame.CornerRadius = new CornerRadius(radius * view);
        CropFrame.Width = width * view;
        CropFrame.Height = height * view;
        Canvas.SetLeft(CropFrame, cx + left * view);
        Canvas.SetTop(CropFrame, cy + top * view);
        // The composition picture fills the crop frame (LayoutMode).
        TargetImage.Width = width * view;
        TargetImage.Height = height * view;
        Canvas.SetLeft(TargetImage, cx + left * view);
        Canvas.SetTop(TargetImage, cy + top * view);
        // The high-resolution view (Compute path) replaces the picture once it is made. It covers the support's box on the stage,
        // the area of the job's canvas, at the scale of the strings drawn over it (SupportBoxOnStage).
        // The normal view of the Compute path is the result (ResultShown): the picture is not drawn there, only the high-resolution view.
        bool detailShown = _layoutMode && _detailOn && DetailImage.Source != null;
        Picture.Visibility = detailShown || ResultShown ? Visibility.Collapsed : Visibility.Visible;
        DetailImage.Visibility = detailShown ? Visibility.Visible : Visibility.Collapsed;
        (double boxLeft, double boxTop, double boxWidth, double boxHeight) = SupportBoxOnStage();
        DetailImage.Width = boxWidth;
        DetailImage.Height = boxHeight;
        Canvas.SetLeft(DetailImage, boxLeft);
        Canvas.SetTop(DetailImage, boxTop);
        // The outline of the picture (LayoutMode): its handles scale it, and it is hidden while its size is not known.
        if (OutlineBounds() is { } outline)
        {
            PictureOutline.Visibility = Visibility.Visible;
            PictureOutline.Width = outline.Right - outline.Left;
            PictureOutline.Height = outline.Bottom - outline.Top;
            Canvas.SetLeft(PictureOutline, outline.Left);
            Canvas.SetTop(PictureOutline, outline.Top);
        }
        else
        {
            PictureOutline.Visibility = Visibility.Collapsed;
        }
        RenderLayout();
    }

    // The bounds of the picture outline on the stage, in px, or null when there is none: not on the Compute path, and not while
    // the picture's displayed size is not known (no picture measured for its rotation).
    private (double Left, double Top, double Right, double Bottom)? OutlineBounds()
    {
        if (!_layoutMode || _readOnly)
            return null;
        return PictureStageBounds();
    }

    // The picture's bounds in the stage's pixels: PictureBounds at the view's zoom, from the centre of the stage. Null while the
    // picture's displayed size is not known. The outline (OutlineBounds) and the area that a tap on the Compute path toggles the
    // high-resolution view on (Stage_Tapped) are these bounds.
    private (double Left, double Top, double Right, double Bottom)? PictureStageBounds()
    {
        if (DisplayedSizeOf(_edit) is null)
            return null;
        (double left, double top, double right, double bottom) = PictureBounds(_edit);
        double view = _view.Zoom;
        return (CentreX + left * view, CentreY + top * view, CentreX + right * view, CentreY + bottom * view);
    }

    // The box of the support on the stage, in px: its top left corner and its size. The support's extent in mm is the area the job's
    // canvas covers (ImageEditPipeline.PathCanvas), so the high-resolution view fills this box, at the scale of the strings (ToStage):
    // the support is centred on the centre of the stage, as its outline is.
    private (double Left, double Top, double Width, double Height) SupportBoxOnStage()
    {
        double width = _supportMm.Width * MmScale;
        double height = _supportMm.Height * MmScale;
        return (CentreX - width / 2, CentreY - height / 2, width, height);
    }

    // The pixel of 0 mm (the centre of the support) and the pixels per mm, in the stage as the view shows it now. The base view
    // is centred on the stage at _mmScale px per mm; the edit, the pan and the frame stay in px of the base view.
    private double CentreX => _view.CentreX;

    private double CentreY => _view.CentreY;

    private double MmScale => _view.Scale;

    // Gives the view its base (the size of the stage and the scale of the support) before anything is placed. Raises nothing.
    private void SyncView() => _view.SetBase(_mmScale, Stage.ActualWidth / 2, Stage.ActualHeight / 2);

    // The middle of the stage: the point the buttons of the zoom strip zoom around.
    private Point StageMiddle() => new Point(Stage.ActualWidth / 2, Stage.ActualHeight / 2);

    // A point in mm from the centre of the support, in the stage's pixels, and back. The mm are y up, as the nails and the
    // outlines of the project (the pixels are y down).
    private Point ToStage(double x, double y) => new Point(CentreX + x * MmScale, CentreY - y * MmScale);

    private (double X, double Y) ToMm(Point p) => ((p.X - CentreX) / MmScale, (CentreY - p.Y) / MmScale);

    // The side of the support in mm: the longer side of the extent of its outline, or the default when it has none.
    private static double SupportSideMm(SupportOutlineMm outline)
    {
        (double width, double height) = SupportExtentMm(outline);
        return Math.Max(width, height);
    }

    // The extent of the support in mm (width and height of its outline's box), or the default square when it has none.
    private static (double Width, double Height) SupportExtentMm(SupportOutlineMm outline)
    {
        if (outline.Points.Count == 0)
            return (DefaultSupportMm, DefaultSupportMm);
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
        double width = maxX - minX;
        double height = maxY - minY;
        return width > 0 && height > 0 ? (width, height) : (DefaultSupportMm, DefaultSupportMm);
    }

    // Draws the composition layer. Nothing is drawn outside LayoutMode. The geometry is built at the stage's size; the
    // offset of the layout is a translation (ApplyLayoutOffset), so a drag does not rebuild the nails.
    private void RenderLayout()
    {
        Visibility visibility = _layoutMode ? Visibility.Visible : Visibility.Collapsed;
        GripsPath.Visibility = visibility;
        RulerTop.Visibility = visibility;
        RulerLeft.Visibility = visibility;
        RulerTicksPath.Visibility = visibility;
        RulerLabels.Visibility = visibility;
        SupportFill.Visibility = visibility;
        SupportPath.Visibility = visibility;
        ZonePath.Visibility = visibility;
        NailsPath.Visibility = visibility;
        ReadoutText.Visibility = visibility;
        ViewTools.Visibility = visibility;
        // The caption and the readout keep clear of the rulers on the Composition tab.
        StageCaption.Margin = _layoutMode ? new Thickness(MmRulers.LeftPx + 8, MmRulers.TopPx + 8, 20, 20) : new Thickness(20);
        if (!_layoutMode)
            return;
        SyncView();
        ViewTools.Show(_view.Zoom);
        ViewTools.PlaceTopRight(Stage.ActualWidth);
        // The caption wraps before the zoom strip at the top right.
        StageCaption.MaxWidth = Math.Max(0, Canvas.GetLeft(ViewTools) - StageCaption.Margin.Left - 8);
        Canvas.SetLeft(ReadoutText, MmRulers.LeftPx + 8);
        Canvas.SetTop(ReadoutText, Stage.ActualHeight - 56);
        SupportFill.Data = OutlineGeometry(_outline);
        SupportPath.Data = OutlineGeometry(_outline);
        ZonePath.Data = OutlineGeometry(_zone);
        NailsPath.Data = NailsGeometry();
        GripsPath.Data = OutlineGripsGeometry();
        RenderRulers();
        ApplyLayoutOffset();
        RenderStrings();
    }

    // The handles of the picture outline (OutlineHandles.Grips), or null while the outline is not shown.
    private Geometry? OutlineGripsGeometry() => OutlineBounds() is { } outline ? OutlineHandles.Grips(outline) : null;

    // The millimetre rulers: the top ruler and the left one, marked from the centre of the support (0 mm), every 10 mm at the
    // usual scale, with a label every fifth mark (MmRulers).
    private void RenderRulers() => _rulers.Render(Stage.ActualWidth, Stage.ActualHeight, CentreX, CentreY, MmScale);

    // Moves the nails and the shape of the layout to the offset, in the stage's pixels, and shows the layout position.
    private void ApplyLayoutOffset()
    {
        double x = _offset.X * MmScale;
        double y = -_offset.Y * MmScale; // y up in mm, down in pixels
        NailsMove.X = x;
        NailsMove.Y = y;
        ZoneMove.X = x;
        ZoneMove.Y = y;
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

    // A closed polyline of the stage (the support outline or the layout's shape), in mm from the centre of the support, or null
    // when it has fewer than three points.
    private Geometry? OutlineGeometry(SupportOutlineMm? outline)
    {
        if (outline == null || outline.Points.Count < 3)
            return null;
        IReadOnlyList<(double X, double Y)> points = outline.Points;
        var figure = new PathFigure { StartPoint = ToStage(points[0].X, points[0].Y), IsClosed = true, IsFilled = false };
        for (int i = 1; i < points.Count; i++)
            figure.Segments.Add(new LineSegment { Point = ToStage(points[i].X, points[i].Y) });
        return new PathGeometry { Figures = new PathFigureCollection { figure } };
    }

    // The nails as dots of their diameter (at least 1.5 px). Above DrawnNailLimit nails, every nth one is drawn. The dots are
    // filled with the nail colour of DrawingStyle (NailsPath).
    private Geometry NailsGeometry()
    {
        var group = new GeometryGroup();
        int stride = (_nails.Count + DrawnNailLimit - 1) / DrawnNailLimit;
        for (int i = 0; i < _nails.Count; i += Math.Max(1, stride))
        {
            LayoutNailMm nail = _nails[i];
            double radius = Math.Max(1.5, nail.DiameterMm / 2 * MmScale);
            group.Children.Add(new EllipseGeometry { Center = ToStage(nail.X, nail.Y), RadiusX = radius, RadiusY = radius });
        }
        return group;
    }

    // The index of the nail under a point (mm), the nearest one within reach, or -1. A nail's position includes the offset.
    private int NailAt(double x, double y)
    {
        int found = -1;
        double best = double.MaxValue;
        double reach = GrabPx / MmScale;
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

    // On the Composition tab a press starts a drag: on a nail, the layout; else on a handle of the picture outline, the scale; on
    // the picture, the picture; on the empty stage, or with the middle button anywhere, the view (as the support editor). A
    // read-only stage only moves its view. The Compute path has no pointer edit.
    private void Stage_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        PointerPoint point = e.GetCurrentPoint(Stage);
        Point p = point.Position;
        StageDrag drag = _readOnly || point.Properties.IsMiddleButtonPressed ? StageDrag.View : DragAt(p);
        BeginDrag(drag, p);
        // The arrow keys then move the element pressed; a drag of the view leaves them on the last one.
        if (drag != StageDrag.View)
            _nudgeTarget = drag;
        if (!_readOnly)
            StageFocus.Focus(FocusState.Pointer);
        Stage.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    // The drag a press at `p` (left button) starts.
    private StageDrag DragAt(Point p)
    {
        (double x, double y) = ToMm(p);
        if (NailAt(x, y) >= 0)
            return StageDrag.Layout;
        HandlesAt(p, out bool left, out bool right, out bool top, out bool bottom);
        if (left || right || top || bottom)
            return StageDrag.Scale;
        return OnPicture(p) ? StageDrag.Picture : StageDrag.View;
    }

    // Starts `drag` at the pixel `p`: keeps what its move, its end and its cancellation need.
    private void BeginDrag(StageDrag drag, Point p)
    {
        _drag = drag;
        switch (drag)
        {
            case StageDrag.Layout:
                _dragPointer = ToMm(p);
                _dragOffset = _offset;
                _lastValid = _offset;
                break;
            case StageDrag.Picture:
            case StageDrag.Scale:
                HandlesAt(p, out _grabLeft, out _grabRight, out _grabTop, out _grabBottom);
                _dragStart = p;
                _dragEdit = _edit;
                break;
            case StageDrag.View:
                _view.BeginPan(p);
                break;
        }
    }

    // Without a drag the pointer shows its readout and its cursor. A drag follows the pointer.
    private void Stage_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode)
            return;
        Point pointer = e.GetCurrentPoint(Stage).Position;
        if (_drag == StageDrag.View)
        {
            _view.PanTo(pointer);
            if (!_readOnly)
                ShowPointer(pointer);
            e.Handled = true;
            return;
        }
        if (_readOnly)
            return;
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
            MoveScale(pointer);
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

    // The picture moves under the frame by the pointer's move (in px of the base view: the view's zoom is divided out).
    private void MovePicture(Point pointer)
    {
        double view = _view.Zoom;
        Apply(_dragEdit with
        {
            PanX = _dragEdit.PanX + (pointer.X - _dragStart.X) / view,
            PanY = _dragEdit.PanY + (pointer.Y - _dragStart.Y) / view,
        });
    }

    // The picture scales with the handle the press grabbed: a corner keeps the opposite corner in place, an edge keeps the middle
    // of the opposite edge. The scale follows the pointer along the grabbed direction (uniform: the stored geometry has one
    // zoom). The crop frame does not move, and the composition picture is rebuilt by Apply.
    private void MoveScale(Point pointer)
    {
        ImageEdit start = _dragEdit;
        (double left, double top, double right, double bottom) = PictureBounds(start);
        double middleX = (left + right) / 2;
        double middleY = (top + bottom) / 2;
        // The grabbed point and the anchor on each axis; an axis that is not grabbed uses the middle of the picture.
        double grabX = _grabLeft ? left : _grabRight ? right : middleX;
        double anchorX = _grabLeft ? right : _grabRight ? left : middleX;
        double grabY = _grabTop ? top : _grabBottom ? bottom : middleY;
        double anchorY = _grabTop ? bottom : _grabBottom ? top : middleY;
        // The scale is the pointer's distance from the anchor over the grabbed point's distance, along the grabbed direction.
        double dx = grabX - anchorX;
        double dy = grabY - anchorY;
        double px = (pointer.X - CentreX) / _view.Zoom - anchorX;
        double py = (pointer.Y - CentreY) / _view.Zoom - anchorY;
        double scale = (px * dx + py * dy) / (dx * dx + dy * dy);
        Apply(ZoomWithin(start, start.Zoom * scale, anchorX, anchorY));
    }

    // The handles of the picture outline the pointer is on, within the grip distance (OutlineHandles.At). None while the outline
    // is not shown.
    private void HandlesAt(Point p, out bool left, out bool right, out bool top, out bool bottom)
    {
        OutlineHandles.Grab grab = OutlineBounds() is { } outline ? OutlineHandles.At(outline, p) : default;
        (left, right, top, bottom) = (grab.Left, grab.Right, grab.Top, grab.Bottom);
    }

    // True when the point is on the picture, or within the grab distance of its outline. False without an outline: the picture is
    // not known yet, or there is none.
    private bool OnPicture(Point p)
    {
        if (OutlineBounds() is not { } outline)
            return false;
        return p.X >= outline.Left - GrabPx && p.X <= outline.Right + GrabPx
               && p.Y >= outline.Top - GrabPx && p.Y <= outline.Bottom + GrabPx;
    }

    // True when the pointer is on an edge of the picture outline, within the grab distance. Checked after the handles: an edge
    // that is not a handle moves the picture.
    private bool OnPictureEdge(Point p)
    {
        if (OutlineBounds() is not { } outline)
            return false;
        bool withinX = p.X >= outline.Left - GrabPx && p.X <= outline.Right + GrabPx;
        bool withinY = p.Y >= outline.Top - GrabPx && p.Y <= outline.Bottom + GrabPx;
        return withinX && withinY && (Math.Abs(p.X - outline.Left) <= GrabPx || Math.Abs(p.X - outline.Right) <= GrabPx
                                      || Math.Abs(p.Y - outline.Top) <= GrabPx || Math.Abs(p.Y - outline.Bottom) <= GrabPx);
    }

    // The cursor over the stage: a move over the layout, a resize over a handle of the picture outline, else the arrow.
    private InputSystemCursorShape HoverCursor(Point p)
    {
        (double x, double y) = ToMm(p);
        if (NailAt(x, y) >= 0)
            return InputSystemCursorShape.SizeAll;
        HandlesAt(p, out bool left, out bool right, out bool top, out bool bottom);
        if (OutlineHandles.Cursor(new OutlineHandles.Grab(left, right, top, bottom)) is { } resize)
            return resize;
        if (OnPictureEdge(p))
            return InputSystemCursorShape.SizeAll;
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

    // The wheel zooms the view around the pointer (LayoutMode, not during a drag): the whole scene, rulers included, not the size
    // of the picture, which the handles, the Size slider and the + and - keys set.
    private void Stage_PointerWheelChanged(object sender, PointerRoutedEventArgs e)
    {
        if (!_layoutMode || _drag != StageDrag.None)
            return;
        Point p = e.GetCurrentPoint(Stage).Position;
        e.Handled = _view.TryZoomWheel(e, p);
        if (e.Handled && !_readOnly)
            ShowPointer(p);
    }

    // Changes the size of the picture by one step in a direction (+1 larger, -1 smaller). On the Composition tab the step is a ratio
    // (SizeRatioPerStep) and SetZoom applies it (the rail's slider is hidden there and is not kept in step with the edit). The
    // Compute path's slider keeps the value within its range and its change event applies it, in additive steps.
    private void StepZoom(int direction)
    {
        if (_layoutMode)
        {
            SetZoom(_edit.Zoom * Math.Pow(SizeRatioPerStep, direction));
            return;
        }
        ZoomSlider.Value = Math.Clamp(_edit.Zoom + direction * ZoomStepPercent, ZoomSlider.Minimum, ZoomSlider.Maximum);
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
        _view.EndPan();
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

    // Cancels the drag in progress: the layout goes back to where the drag started, and no event is raised. A drag of the view
    // just ends, the view stays where it is.
    private void CancelDrag()
    {
        if (_drag == StageDrag.Layout)
        {
            _offset = _dragOffset;
            ApplyLayoutOffset();
        }
        else if ((_drag == StageDrag.Picture || _drag == StageDrag.Scale) && _edit != _dragEdit)
        {
            // The edit goes back to its value at the press; the geometry it had during the drag is reported again.
            _edit = _dragEdit;
            Render();
            GeometryChanged?.Invoke(this, EventArgs.Empty);
            RefreshPreview();
        }
        _drag = StageDrag.None;
        _view.EndPan();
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
                // The pointer can stay outside for many moves: the same refusal is raised once, not on each move.
                string message = string.IsNullOrEmpty(answer.Message) ? "Move refused." : answer.Message;
                if (message != _refusal)
                {
                    _refusal = message;
                    MoveRefused?.Invoke(this, message);
                }
                return false;
            }
        }
        _refusal = null;
        _offset = candidate;
        _lastValid = candidate;
        ApplyLayoutOffset();
        return true;
    }

    // The keys of the layout (LayoutMode): an arrow moves the layout by 0.1 mm, with Shift by 1 mm; Escape cancels the
    // drag in progress.
    private void StageFocus_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (!_layoutMode || _readOnly)
            return;
        if (e.Key == VirtualKey.Escape)
        {
            if (_drag == StageDrag.None)
                return;
            CancelDrag();
            e.Handled = true;
            return;
        }
        // + and - change the size of the picture (the wheel zooms the view); a drag in progress keeps its size.
        if (e.Key is VirtualKey.Add or OemPlusKey or VirtualKey.Subtract or OemMinusKey)
        {
            e.Handled = true;
            if (_drag == StageDrag.None)
                StepZoom(e.Key is VirtualKey.Add or OemPlusKey ? 1 : -1);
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
        // After a press on the picture or on one of its handles, the arrow keys move the picture under the frame.
        if (_nudgeTarget is StageDrag.Picture or StageDrag.Scale)
        {
            double px = (shift ? PictureNudgeShiftPx : PictureNudgePx) / _view.Zoom;
            Apply(_edit with { PanX = _edit.PanX + dx * px, PanY = _edit.PanY + dy * px });
            return;
        }
        if (_outline == null && _nails.Count == 0)
            return;
        double step = shift ? 1.0 : 0.1;
        // The offset is kept to 0.001 mm, so that repeated steps do not drift.
        // The arrow Up (dy -1) raises the layout: y is up in mm.
        (double X, double Y) candidate = (Math.Round(_offset.X + dx * step, 3), Math.Round(_offset.Y - dy * step, 3));
        if (TryMove(candidate))
            LayoutOffsetCommitted?.Invoke(this, _offset);
    }

    // The rectangle the picture takes in the box once fitted (Stretch Uniform, centred on the box: no offset from its centre), for a
    // picture of width x height pixels. CompositionPage's ScaleOf takes the same fit for the conversion of the stored fractions.
    private static (double Width, double Height) FittedSize(int width, int height, (double Width, double Height) box)
    {
        double fitWidth = Math.Min(box.Width, box.Height * width / (double)height);
        double fitHeight = Math.Min(box.Height, box.Width * height / (double)width);
        return (fitWidth, fitHeight);
    }

    // The box the picture is fitted in, in stage px. In layout mode it is the support, at the stage's scale: the crop frame is a
    // fraction of the picture, so at zoom 100 % the picture covers the support, and the placement takes its raster over the support
    // (the same length in mm for the nails and for the picture). Outside layout mode it is the fixed box of ImageEditPipeline.
    internal (double Width, double Height) PictureBox => _layoutMode
        ? (_supportMm.Width * _mmScale, _supportMm.Height * _mmScale)
        : (ImageEditPipeline.BoxWidth, ImageEditPipeline.BoxHeight);

    // The displayed size of the picture under the rotation of an edit, from the canvas measured for this picture and this rotation.
    // Null while that canvas is not known: no picture decoded yet, or a rotation not previewed yet.
    private (double Width, double Height)? DisplayedSizeOf(ImageEdit edit)
    {
        DecodedPicture? picture = _picture;
        if (_canvas is not { } canvas || picture == null || !ReferenceEquals(canvas.Source, picture.Image)
            || canvas.Rotation != GeometryOf(edit).Rotation || canvas.Width <= 0 || canvas.Height <= 0)
            return null;
        return FittedSize(canvas.Width, canvas.Height, PictureBox);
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

    // A click on the picture of the Compute path (its area in the stage) shows or hides the high-resolution view. A click elsewhere
    // on the stage does nothing, and so does a click without a path, so the Composition tab is not affected.
    private void Stage_Tapped(object sender, TappedRoutedEventArgs e)
    {
        if (!_layoutMode || _path == null || PictureStageBounds() is not { } bounds)
            return;
        Point pointer = e.GetPosition(Stage);
        if (pointer.X < bounds.Left || pointer.X > bounds.Right || pointer.Y < bounds.Top || pointer.Y > bounds.Bottom)
            return;
        _detailOn = !_detailOn;
        if (_detailOn)
            RefreshDetail();
        else
            DetailImage.Source = null;
        Render();
    }

    // Makes the high-resolution view: the picture the job samples (the composition's target, CompositionTargetAsync, the whole target)
    // resampled to the canvas of the job, one sample per canvas pixel, up or down (SampleGrid), so that it has the job's pixel grid.
    // A newer call, or a hidden view, drops the result.
    private async void RefreshDetail()
    {
        if (!_detailOn || _path == null || _picture == null || StoredOf == null)
            return;
        RgbaImage picture = _picture.Image;
        int version = ++_detailVersion;
        (uint width, uint height) = DetailCanvas();
        try
        {
            RgbaImage? target = await CompositionTargetAsync(picture, _edit);
            if (target == null || version != _detailVersion || !_detailOn)
                return;
            (int gridWidth, int gridHeight) = GridSize(width, height, target);
            RgbaImage grid = await Task.Run(() => SampleGrid(target, gridWidth, gridHeight));
            byte[] png = await Pictures.MakeThumbnailPngAsync(grid, Math.Max(gridWidth, gridHeight));
            if (version != _detailVersion || !_detailOn)
                return;
            AutomationProperties.SetAutomationId(DetailImage, ViewIdPrefix + ".detail-image");
            AutomationProperties.SetName(DetailImage, "High-resolution view, " + gridWidth + " x " + gridHeight + " px");
            DetailImage.Source = await ToBitmapAsync(png);
            Render();
        }
        catch (PictureException e)
        {
            ShowMessage(e.Message);
        }
    }

    // The size of the grid of the high-resolution view in px: the canvas of the job, or the size of the target when no canvas is known,
    // held to DetailMaxSide on its longest side (with its proportions).
    private static (int Width, int Height) GridSize(uint width, uint height, RgbaImage target)
    {
        if (width == 0 || height == 0)
            return (target.Width, target.Height);
        double scale = Math.Min(1.0, DetailMaxSide / (double)Math.Max(width, height));
        return (Math.Max(1, (int)Math.Round(width * scale)), Math.Max(1, (int)Math.Round(height * scale)));
    }

    // The pixels of the source resampled to width x height px: each pixel of the grid takes the source pixel under its centre (nearest),
    // so each sample of the job's grid is one pixel of the picture, enlarged or reduced. RGBA, 4 bytes a pixel.
    private static RgbaImage SampleGrid(RgbaImage source, int width, int height)
    {
        var pixels = new byte[width * height * 4];
        for (int y = 0; y < height; y++)
        {
            int sourceY = (int)((y + 0.5) * source.Height / height);
            for (int x = 0; x < width; x++)
            {
                int sourceX = (int)((x + 0.5) * source.Width / width);
                System.Buffer.BlockCopy(source.Pixels, 4 * (sourceY * source.Width + sourceX), pixels, 4 * (y * width + x), 4);
            }
        }
        return new RgbaImage(pixels, width, height);
    }

    // The canvas of the picture of the Compute path, in pixels: the job's canvas when the job has one (the progress reports it),
    // else the canvas the core makes of the frame's size and the string diameter at the resolution (ImageEditPipeline.PathCanvas).
    private (uint Width, uint Height) DetailCanvas()
    {
        if (_path == null)
            return (0, 0);
        if (_path.Canvas is { } canvas && canvas.Width > 0 && canvas.Height > 0)
            return canvas;
        return ImageEditPipeline.PathCanvas(_supportMm.Width, _supportMm.Height, _path.DiameterMm, _path.Level);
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

    // The zoom slider of the rail: on the Composition tab it sets the zoom as SetZoom does, the clamp included.
    private void Zoom_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_layoutMode)
            SetZoom(e.NewValue);
        else
            Change(edit => edit with { Zoom = e.NewValue });
    }

    // Sets the zoom of the composition (the page's Size slider and the + and - keys; LayoutMode only): the picture scales
    // around the centre of the crop frame. The frame may extend beyond the picture (the uncovered part is transparent).
    public void SetZoom(double percent)
    {
        if (!_layoutMode)
            return;
        Change(edit => ZoomWithin(edit, percent, edit.FrameLeft + edit.FrameWidth / 2, edit.FrameTop + edit.FrameHeight / 2));
    }

    // The zoom on the Composition tab: the picture scales around a point of the stage (px from its centre), which keeps its place.
    // The pan moves by the same factor, so the picture point under that point stays there. The crop frame is not moved.
    private static ImageEdit ZoomAround(ImageEdit edit, double percent, double ax, double ay)
    {
        double ratio = percent / edit.Zoom;
        return edit with
        {
            Zoom = percent,
            PanX = ax - ratio * (ax - edit.PanX),
            PanY = ay - ratio * (ay - edit.PanY),
        };
    }

    // The picture at `percent` (5 to 2000) around the stage point (ax, ay). Every change of the Size goes through here.
    private ImageEdit ZoomWithin(ImageEdit edit, double percent, double ax, double ay) =>
        ZoomAround(edit, Math.Clamp(percent, MinZoomPercent, MaxZoomPercent), ax, ay);

    // The zoom range of the composition picture, in percent (the backend's range of a composition's zoom). 2000 is the
    // inverse of 5, so that 100 is at the middle of the Size slider on its logarithmic scale.
    private const double MinZoomPercent = 5;
    private const double MaxZoomPercent = 2000;

    // The picture's position in mm: its pan from the centre of its crop frame, over the scale of the support (LayoutMode). Setting
    // it moves the picture under the frame, as a drag does.
    public (double X, double Y) PictureOffsetMm
    {
        get => ((_edit.PanX - FrameCentreX) / _mmScale, (_edit.PanY - FrameCentreY) / _mmScale);
        set => Apply(_edit with
        {
            PanX = value.X * _mmScale + FrameCentreX,
            PanY = value.Y * _mmScale + FrameCentreY,
        });
    }

    private double FrameCentreX => _edit.FrameLeft + _edit.FrameWidth / 2;

    private double FrameCentreY => _edit.FrameTop + _edit.FrameHeight / 2;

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
