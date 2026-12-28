using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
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

// The adjustments of the image on the String tab, with the keys and ranges of images.<id>.adjustments (ADR 0025): brightness
// and contrast -100 to 100, gamma 0.1 to 3, blur 0 to 100, threshold 0 to 255 (null while its step is off), grayscale and invert.
public sealed record StageAdjustments(double Brightness, double Contrast, double Gamma, double Blur, int? Threshold,
    bool Grayscale, bool Invert);

// What the readout of a layout stage shows while no pointer is over it: the offset of the layout (the String tab and Fixed nails),
// or the size of the support (the Shape sub-tab of the support editor).
internal enum StageReadout
{
    LayoutOffset,
    SupportSize,
}

// How the pointer edits the nailing area of a layout stage (Fixed nails): not at all, or moved by a press inside its box and resized
// by the handles of the box, each edge on its own (Free) or keeping the ratio of the area (KeepRatio, a shape with one size).
internal enum NailingAreaHandles
{
    None,
    Free,
    KeepRatio,
}

// A resize of the nailing area by its handles: the scale of its width and of its height, and its new layout offset in mm.
internal readonly record struct NailingAreaResize(double ScaleX, double ScaleY, (double X, double Y) OffsetMm);

// The stage of a job, hosted by the String and Compute pages: the image processed by the backend under the frame
// of the support's shape, with the rotation, zoom and adjustments of one computation.
public sealed partial class JobStage : UserControl
{
    // The edit of the job, as the controls set it.
    private ImageEdit _edit = ImageEdit.None;

    // The support of the job (the frame and the crop of the preview), and the image the stage works on (null: no
    // image, the edit is only applied). The image is null until it is decoded.
    private SupportRow? _support;
    private ImageEditInput? _input;
    private DecodedImage? _image;

    // The canvas of the image under its rotation, as StringTargetAsync measures it on the preview copy: the size of the
    // image after the rotation, before any crop. Its ratio is the image's, so the fitted size is the image's. Kept with
    // its copy and rotation (DisplayedSizeOf).
    private (RgbaImage Source, double Rotation, int Width, int Height)? _canvas;

    // The copy the previews run on: the image in _image scaled down to MaxSide px on its longer side (spec 012, research R5),
    // with the blur scale of that copy (1 when the image is within MaxSide). Kept for the image in _image only: it is
    // dropped when the image changes, so a slider step blurs the copy and not the full image. Read and written on the UI
    // thread only.
    private PreviewCopy? _previewCopy;
    private sealed record PreviewCopy(int MaxSide, RgbaImage Image, double Scale);

    // True while a new whole image waits to be decoded (FrameWholeImageAsync). StartEdit sets it, a stored
    // geometry given by the page (Geometry) cancels it.
    private bool _wholePending;

    // The preview: one run at a time, and the last request wins (LatestRunner).
    private readonly LatestRunner _preview;

    // The blurred image of the preview, kept while the levels change (BlurCache). Read and written on the UI thread only.
    private readonly BlurCache _blur = new BlurCache();

    // The blurred source image of the String preview, kept while the levels change (BlurCache).
    private readonly BlurCache _blurSource = new BlurCache();

    // True once the job is finished: a click on the drawing of the Compute path then raises PathOpened, and the cursor is a hand there.
    public bool CanOpenPath { get; set; }

    // Raised by a click on the drawing of the Compute path (its image area) when CanOpenPath is set.
    public event EventHandler? PathOpened;

    // True while the controls are set from an edit, so that their events do not change it (also while XAML loads).
    private bool _loading = true;

    // The String layer (LayoutMode only): the support outline and the nails of the layout, in mm from the centre of
    // the support, and the layout offset in mm. The Compute path never reads them.
    private bool _layoutMode;
    // The longest side of the preview copy, in px. The Nails page sets its own (spec 012, research R5).
    private int _previewMaxSide = ImageEditPipeline.PreviewMaxSide;
    private SupportOutlineMm? _outline;
    // The shape of the layout (its nailing area), in mm from the centre of the support: null when none is shown.
    private SupportOutlineMm? _nailingArea;
    // The areas the no-nail zone is cut from, as the page placed them (SetLayoutNoNailArea). Null: the nailing area at the layout offset.
    private IReadOnlyList<SupportOutlineMm>? _noNailArea;
    private IReadOnlyList<LayoutNailMm> _nails = Array.Empty<LayoutNailMm>();
    // The minimum distance of the nails from the outline, in mm (LayoutMinDistanceMm).
    private double _minDistanceMm;
    // The message of the last refused move, so that a refusal repeated on each move is reported once.
    private string? _refusal;
    private double _mmScale = SupportSidePx / DefaultSupportMm;
    // The extent of the support in mm (width, height), read with the layout's outline (SetLayoutShapes).
    private (double Width, double Height) _supportMm = (DefaultSupportMm, DefaultSupportMm);
    private (double X, double Y) _offset;

    // The renders requested inside a batch (BeginUpdate, EndUpdate) are done once, at the end of the outermost batch.
    private int _updateDepth;
    private bool _updatePending;

    // Starts a batch: the setters of the layout (SetLayoutShapes, SetLayoutNailingArea, LayoutMinDistanceMm, LayoutOffsetMm, ReadOnly)
    // do not render until EndUpdate. Batches may nest.
    internal void BeginUpdate() => _updateDepth++;

    // Ends a batch. At the end of the outermost one, the stage renders once if a setter asked for it.
    internal void EndUpdate()
    {
        if (_updateDepth > 0)
            _updateDepth--;
        if (_updateDepth == 0 && _updatePending)
        {
            _updatePending = false;
            Render();
        }
    }

    // Runs render now, or at the end of the batch when one is open. Outside a batch the behaviour is unchanged.
    private void RequestRender(Action render)
    {
        if (_updateDepth > 0)
        {
            _updatePending = true;
            return;
        }
        render();
    }

    // The drag in progress, and what it needs to end or to be cancelled: the pointer and the offset at the press (in mm),
    // and the last offset the check accepted.
    private StageDrag _drag = StageDrag.None;

    // What the arrow keys move: the layout (the default), or the image (also after a press on one of its handles).
    private StageDrag _nudgeTarget = StageDrag.Layout;
    private (double X, double Y) _dragPointer;
    private (double X, double Y) _dragOffset;
    private (double X, double Y) _lastValid;

    // A resize of the nailing area by its handles: the scale of the area drawn while it runs ((1, 1) otherwise), the box of the
    // area at the press (stage px) and the handles the press grabbed.
    private (double X, double Y) _areaScale = (1, 1);
    private (double Left, double Top, double Right, double Bottom) _areaStart;
    private OutlineHandles.Grab _areaGrab;

    // The pointer and the edit at the press of an image or a scale drag, and the edges of the image outline the press grabbed.
    private Point _dragStart;
    private ImageEdit _dragEdit = ImageEdit.None;
    private bool _grabLeft;
    private bool _grabRight;
    private bool _grabTop;
    private bool _grabBottom;

    // The millimetre rulers of the String tab (LayoutMode).
    private readonly MmRulers _rulers;

    // The zoom and the pan of the scene on the String tab (LayoutMode): the wheel zooms around the pointer, a drag of the empty
    // stage moves the view, the strip's buttons zoom and reset it. Every drawing (support, nails, image, rulers) is placed with its
    // scale and its centre. The base view has _mmScale px per mm, centred on the stage; the view is the base one outside LayoutMode.
    private readonly StageView _view = new StageView();

    // The longer side of the support on the stage, in px (the same scale as the frame of the job).
    internal const double SupportSidePx = 280;

    // The size of a support whose outline has no extent, in mm.
    private const double DefaultSupportMm = 200;

    // The smallest side of the box of a nailing area that its handles resize, in px.
    private const double MinAreaSidePx = 8;

    // Above this number of nails the layout is checked on release only, not on each move (research D6).
    private const int CheckPerMoveLimit = 20000;

    // The most nails drawn; the hit tests use all of them.
    private const int DrawnNailLimit = 4000;

    // The smallest diameter, in px, of a nail drawn with EnlargeNails.
    private const double EnlargedNailMinPx = 5;

    // The distance from a nail or from the layout outline where a press grabs it, in px.
    private const double GrabPx = 6;

    // The margin beyond the stage, in px, that the drawn shapes are cut to (ClipWindowMm, RenderAreaHandles).
    private const double ClipMarginPx = 40;

    // The zoom of one + or - key, in percent (the slider's step), on the Compute path.
    private const double ZoomStepPercent = 5;

    // The size of one + or - key on the String tab: a ratio, so that the step is the same at any size
    // (logarithmic, as the Size slider). 1.05 is about 5 % at 100 %.
    private const double SizeRatioPerStep = 1.05;

    // An arrow key moves the image or the crop frame by 1 stage px, or by 10 px with Shift.
    private const double ImageNudgePx = 1;
    private const double ImageNudgeShiftPx = 10;

    // The + and - keys of the main keyboard (VK_OEM_PLUS, VK_OEM_MINUS): WinUI's VirtualKey has no name for them.
    private const VirtualKey OemPlusKey = (VirtualKey)0xBB;
    private const VirtualKey OemMinusKey = (VirtualKey)0xBD;

    private enum StageDrag
    {
        None,
        Layout,
        Image,
        Scale,
        AreaScale,
        View,
    }

    public JobStage()
    {
        InitializeComponent();
        _rulers = new MmRulers(RulerTop, RulerLeft, RulerTicksPath, RulerLabels);
        _preview = new LatestRunner(ShowPreviewAsync);
        Unloaded += (sender, e) => ClearBlurs();
        Stage.WheelTurned = TurnWheel;
        _view.Changed += (sender, e) => Render();
        ViewTools.ZoomInRequested += (sender, e) => _view.ZoomAt(StageMiddle(), StageView.StepFactor);
        ViewTools.ZoomOutRequested += (sender, e) => _view.ZoomAt(StageMiddle(), 1 / StageView.StepFactor);
        ViewTools.ResetRequested += (sender, e) => _view.Reset();
        // Maximum first: the minimum of 50 is above a slider's default maximum of 10.
        ZoomSlider.Maximum = 200;
        ZoomSlider.Minimum = 50;
        ApplyDrawingStyle();
    }

    // Fills the support with its colour: the frame's background, "#rrggbb"; white when the text is not one (the core's default).
    // The outline takes DrawingStyle.SupportOutlineBrush of that colour, so it reads on the fill. The fill is drawn behind the
    // image (LayoutMode only). A page that does not call this draws no fill and the default outline (SupportOutlineDefault).
    public void SetSupportColour(string? hex)
    {
        Windows.UI.Color colour = ColourOf(hex) ?? Windows.UI.Color.FromArgb(255, 0xFF, 0xFF, 0xFF);
        SupportFill.Fill = new SolidColorBrush(colour);
        SupportPath.Stroke = DrawingStyle.SupportOutlineBrush(colour);
    }

    // The lines and colours of the drawings, from DrawingStyle, the same on every page. The support outline keeps the default
    // brush until SetSupportColour gives it the brush of its fill. The crop frame of a job is the support's frame, so it
    // has the same line.
    private void ApplyDrawingStyle()
    {
        SupportPath.Stroke = DrawingStyle.SupportOutlineDefault;
        SupportPath.StrokeThickness = DrawingStyle.SupportThickness;
        CropFrame.BorderBrush = DrawingStyle.SupportOutlineDefault;
        CropFrame.BorderThickness = new Thickness(DrawingStyle.SupportThickness);
        NailingAreaPath.Stroke = DrawingStyle.Brush(DrawingStyle.NailingAreaColor);
        NailingAreaPath.StrokeThickness = DrawingStyle.NailingAreaThickness;
        NailingAreaPath.StrokeDashArray = DrawingStyle.NailingAreaDashes();
        NailsPath.Fill = DrawingStyle.Brush(DrawingStyle.NailColor);
        NoNailZonePath.Fill = DrawingStyle.Brush(DrawingStyle.NoNailZoneColor);
        ImageOutline.BorderBrush = DrawingStyle.Brush(DrawingStyle.ImageColor);
        ImageOutline.BorderThickness = new Thickness(DrawingStyle.ImageThickness);
        GripsPath.Fill = DrawingStyle.Brush(DrawingStyle.ImageColor);
        AreaFramePath.Stroke = DrawingStyle.Brush(DrawingStyle.NailingAreaColor);
        AreaFramePath.StrokeThickness = DrawingStyle.NailingAreaBoxThickness;
        AreaGripsPath.Fill = DrawingStyle.Brush(DrawingStyle.NailingAreaColor);
    }

    // True on the String tab: the stage draws the layout (its support outline, nails and outline at the offset) and
    // accepts its drag. False is the Compute path: the stage is unchanged and raises none of the layout events.
    // The automation id of the stage on the String tab; the Compute nails preview gives its own.
    public string StageId { get; set; } = "string.stage";

    // What the readout shows while no pointer is over the stage, LayoutOffset by default. The page sets it before LayoutMode.
    internal StageReadout Readout { get; set; } = StageReadout.LayoutOffset;

    // The prefix of the automation ids of the zoom strip ("<prefix>.stage-zoom-text", "<prefix>.zoom-out-button",
    // "<prefix>.zoom-in-button" and "<prefix>.reset-view-button"), of the support fill ("<prefix>.support-fill"), of the nailing
    // area ("<prefix>.nailing-area"), of the zone where no nail fits ("<prefix>.no-nail-zone") and of the nails ("<prefix>.nails"):
    // the page's own, set before the stage is used. The image editor keeps the ids of the markup.
    public string ViewIdPrefix
    {
        get => ViewTools.IdPrefix;
        set
        {
            ViewTools.IdPrefix = value;
            if (value.Length > 0)
            {
                AutomationProperties.SetAutomationId(SupportFill, value + ".support-fill");
                AutomationProperties.SetAutomationId(NailingAreaPath, value + ".nailing-area");
                AutomationProperties.SetAutomationId(NoNailZonePath, value + ".no-nail-zone");
                AutomationProperties.SetAutomationId(NailsPath, value + ".nails");
            }
        }
    }

    // A read-only stage shows the String as the String tab does, without the handles, the caption, or any edit: it takes
    // no key and no edit by the pointer (the Compute nails and Compute path previews). Its view can still be zoomed and moved.
    public bool ReadOnly
    {
        get => _readOnly;
        set
        {
            _readOnly = value;
            StageFocus.IsTabStop = _layoutMode && !value;
            RequestRender(Render);
        }
    }

    private bool _readOnly;

    // False keeps the layout (its nails and its nailing area) where the page puts it: a press and the arrow keys then move the image
    // only. The String tab sets it off, since its fixed nails stay with their support (ADR 0046, point 4).
    public bool LayoutMovable { get; set; } = true;

    // The message of the last failure to show the image: a read-only stage has no caption of its own, so it shows this.
    private string _message = string.Empty;

    // Removes the image from the stage: a String with no image shows the support and the nails only.
    public void ClearImage()
    {
        _image = null;
        _previewCopy = null;
        _canvas = null;
        _input = null;
        ClearBlurs();
        PreviewImage.Source = null;
        TargetImage.Source = null;
        PreviewIcon.Visibility = Visibility.Collapsed;
        Render();
    }

    // Drops the kept blurs of the target and of the source.
    private void ClearBlurs()
    {
        _blur.Clear();
        _blurSource.Clear();
    }

    // The longest side of the preview copy, in px (the Nails page uses 512, spec 012, Q15). Other pages keep the default.
    public int PreviewMaxSide
    {
        get => _previewMaxSide;
        set => _previewMaxSide = value;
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
            if (!value)
                Stage.StageCursor = null;
            _layoutMode = value;
            UpdateStageClip();
            StageFocus.IsTabStop = value && !_readOnly;
            // The page's rail carries the controls of this one on the String tab: this rail is collapsed there.
            RailScroll.Visibility = value ? Visibility.Collapsed : Visibility.Visible;
            RailColumn.Width = value ? new GridLength(0) : new GridLength(320);
            if (value)
            {
                AutomationProperties.SetAutomationId(StageFocus, StageId);
                ShowReadout(IdleText());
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
            RequestRender(ApplyLayoutOffset);
        }
    }

    // Sets the shapes of the layout: the support outline (solid) and the nails (dots) at the current offset. The nails are in mm
    // from the centre of the support. The shape of the layout is set by SetLayoutNailingArea. The support is named by its id
    // (null for none): the same id keeps the view, another id starts at the view of the whole support.
    public void SetLayoutShapes(SupportOutlineMm outline, IReadOnlyList<LayoutNailMm> nails, uint? supportId)
    {
        _outline = outline;
        _nails = nails;
        _mmScale = SupportSidePx / SupportSideMm(outline);
        _supportMm = SupportExtentMm(outline);
        _view.ShowSupport(supportId);
        RequestRender(RenderLayout);
    }

    // Sets the shape of the layout (its nailing area, the area its nails may lie in), in mm from the centre of the support like the nails.
    // It is drawn dashed and moves with the layout offset, as the nails do. Null hides it.
    public void SetLayoutNailingArea(SupportOutlineMm? nailingArea)
    {
        _nailingArea = nailingArea;
        RequestRender(RenderLayout);
    }

    // Sets the areas the no-nail zone is cut from, in mm from the centre of the support as the page places them, and the minimum distance
    // of the nails (LayoutMinDistanceMm). The rings of one solid shape are several areas, cut with the even-odd rule. The areas are drawn
    // where they are given, without the layout offset. Null takes the nailing area at the layout offset again.
    public void SetLayoutNoNailArea(IReadOnlyList<SupportOutlineMm>? areas, double minDistanceMm)
    {
        _noNailArea = areas;
        _minDistanceMm = minDistanceMm;
        RequestRender(RenderNoNailZone);
    }

    // Enlarge nails: each nail is drawn at least EnlargedNailMinPx across, at any zoom. Off, each nail is drawn at its real diameter.
    public bool EnlargeNails
    {
        get => _enlargeNails;
        set
        {
            _enlargeNails = value;
            RequestRender(Render);
        }
    }

    private bool _enlargeNails;

    // The radius of a nail drawn with EnlargeNails, in mm at `mmScale` px per mm: its real radius, or the radius of
    // EnlargedNailMinPx across when that is larger. Without a scale, the real radius.
    internal static double EnlargedRadiusMm(double diameterMm, double mmScale) =>
        mmScale > 0 ? Math.Max(diameterMm / 2, EnlargedNailMinPx / 2 / mmScale) : diameterMm / 2;

    // The minimum distance in mm that a nail keeps from the support outline. The part of the nailing area closer than that to the
    // outline is drawn in red (NoNailZonePath), over the area. Zero draws none.
    public double LayoutMinDistanceMm
    {
        get => _minDistanceMm;
        set
        {
            _minDistanceMm = value;
            RequestRender(RenderNoNailZone);
        }
    }

    // How the pointer edits the nailing area (None by default: the String tab). With Free or KeepRatio, and a stage that is not
    // read only, the box of the area shows its handles: a press inside the box moves the area as a press on a nail moves the
    // layout (LayoutOffsetCommitted), and a handle resizes it (NailingAreaResized).
    internal NailingAreaHandles AreaHandles
    {
        get => _areaHandles;
        set
        {
            _areaHandles = value;
            RenderAreaHandles();
        }
    }

    private NailingAreaHandles _areaHandles = NailingAreaHandles.None;

    // Raised once when a drag of a handle of the nailing area ends with another size: the area drawn keeps the new size until the
    // page sets the area again (SetLayoutNailingArea).
    internal event EventHandler<NailingAreaResize>? NailingAreaResized;

    // Raised on each change of the image's geometry on the String tab: by the controls, by a drag of the image or the
    // crop frame, and by a reset. The adjustments are not part of the geometry.
    public event EventHandler? GeometryChanged;

    // The geometry of the image on the String tab. The getter gives the values as fractions of the image as shown.
    // The setter loads them into the controls without raising events; a value that is not finite is ignored.
    public StringGeometry? Geometry
    {
        get => GeometryOf(_edit);
        set
        {
            if (value == null || !AllFinite(value))
                return;
            // A stored geometry replaces the whole image of a new String (see _wholePending).
            _wholePending = false;
            StringGeometry g = value;
            double zoom = Math.Clamp(g.ZoomPercent, MinZoomPercent, MaxZoomPercent);
            (double boxWidth, double boxHeight) = ImageBoxSize;
            double shownWidth = boxWidth * zoom / 100;
            double shownHeight = boxHeight * zoom / 100;
            double panX = g.PanX * shownWidth;
            double panY = g.PanY * shownHeight;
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
            });
        }
    }

    // The adjustments of the image on the String tab. The getter gives the values of the edit. The setter applies them:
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

    // Raised on the String tab when the adjustments change: by the setter, or by a change of the edit.
    public event EventHandler? AdjustmentsChanged;

    // The conversion of the stage's geometry to the stored placement of a String, given the size of the image after its
    // rotation. The page gives it (StringStage.PlacementOf, the only conversion).
    internal Func<StringGeometry, (int Width, int Height), StringPlacement>? StoredOf { get; set; }

    // The edit of the job, as the controls set it.
    internal ImageEdit Edit => _edit;

    // Shows the job: the frame of the support, the controls set from the edit, and the image of the input when there
    // is one. Without an input, the stage shows the settings and only applies them.
    internal void Start(SupportRow? support, ImageEdit start, ImageEditInput? input)
    {
        _message = string.Empty;
        _support = support;
        _input = input;
        // The decoded image of the previous input is dropped: until the new one is decoded, no preview is made from the old one.
        // The icon stands for the image while none is shown yet.
        if (input != null)
        {
            _image = null;
            _previewCopy = null;
            _canvas = null;
            ClearBlurs();
            if (PreviewImage.Source == null)
                PreviewIcon.Visibility = Visibility.Visible;
        }
        _edit = StartEdit(start);
        LoadControls(_edit);
        Render();
        if (input != null)
            LoadImage(input);
    }

    // The edit a choice starts with: on the String tab a new String has the whole image (see WholeImage), the
    // Compute path keeps the edit it is given. Until the image is decoded the whole image is framed on the box; then its
    // displayed size is taken (FrameWholeImageAsync).
    private ImageEdit StartEdit(ImageEdit start)
    {
        _wholePending = _layoutMode;
        return _layoutMode ? WholeImage(start, ImageBoxSize) : start;
    }

    // The whole image as the crop: the frame is the displayed image (shown: its size after the fit in the box, centred on the
    // box, as the String stores it: CropX 0, CropY 0, CropWidth 1, CropHeight 1), at zoom 100 %, with no turn and no mirror.
    // The adjustments are those of start.
    private static ImageEdit WholeImage(ImageEdit start, (double Width, double Height) shown) => start with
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
    };

    private void LoadControls(ImageEdit edit)
    {
        _loading = true;
        RotationSlider.Value = edit.Rotation;
        ZoomSlider.Value = edit.Zoom;
        FlipHorizontalToggle.IsChecked = edit.FlipHorizontal;
        FlipVerticalToggle.IsChecked = edit.FlipVertical;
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
        bool processed = NeedsPreview(next);
        ImageEdit before = _edit;
        _edit = next;
        Render();
        // The geometry event comes first (the rail follows it), then the String target is rebuilt from the new geometry.
        RaiseLayoutChanges(before);
        if (processed)
            RefreshPreview();
    }

    // The events of the String, on the String tab only: the geometry and the adjustments, when the change of the edit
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

    // The geometry of an edit, as fractions of the image as shown (its size times the zoom). The pan and the crop are measured
    // from the centre of the image, the crop from its top left corner.
    private StringGeometry GeometryOf(ImageEdit edit)
    {
        double zoom = edit.Zoom / 100;
        (double boxWidth, double boxHeight) = ImageBoxSize;
        double shownWidth = boxWidth * zoom;
        double shownHeight = boxHeight * zoom;
        return new StringGeometry(
            ((edit.Rotation % 360) + 360) % 360,
            edit.FlipHorizontal,
            edit.FlipVertical,
            edit.Zoom,
            edit.PanX / shownWidth,
            edit.PanY / shownHeight,
            0.5 + (edit.FrameLeft - edit.PanX) / shownWidth,
            0.5 + (edit.FrameTop - edit.PanY) / shownHeight,
            edit.FrameWidth / shownWidth,
            edit.FrameHeight / shownHeight);
    }

    // The target of the image under an edit (the String stage): the geometry and the placement as the page stores them (StoredOf),
    // through ImageEditPipeline.BuildStringPreviewAsync. Null when the page gives no conversion.
    private async Task<RgbaImage?> StringTargetAsync(RgbaImage image, ImageEdit edit, BlurCache? cache)
    {
        Func<StringGeometry, (int Width, int Height), StringPlacement>? storedOf = StoredOf;
        if (storedOf == null)
            return null;
        StringGeometry geometry = GeometryOf(edit);
        (int width, int height) = await ImageOperations.CanvasSizeAsync(image, 0, geometry.Rotation);
        _canvas = (image, geometry.Rotation, width, height);
        return await ImageEditPipeline.BuildStringPreviewAsync(image, edit, StringStage.GeometryOf(geometry),
            storedOf(geometry, (width, height)), cache);
    }

    // The adjustments of an edit, as the Adjustments value gives them.
    private static StageAdjustments AdjustmentsOf(ImageEdit edit) =>
        new StageAdjustments(edit.Brightness, edit.Contrast, edit.Gamma, edit.Blur,
            edit.Threshold == null ? null : (int?)Math.Round(edit.Threshold.Value), edit.Grayscale, edit.Invert);

    private static bool AllFinite(StageAdjustments a) =>
        double.IsFinite(a.Brightness) && double.IsFinite(a.Contrast) && double.IsFinite(a.Gamma) && double.IsFinite(a.Blur);

    private static bool AllFinite(StringGeometry g) =>
        double.IsFinite(g.Rotation) && double.IsFinite(g.ZoomPercent) && double.IsFinite(g.PanX) && double.IsFinite(g.PanY)
        && double.IsFinite(g.CropX) && double.IsFinite(g.CropY) && double.IsFinite(g.CropWidth) && double.IsFinite(g.CropHeight);

    // The settings that change the image the preview shows. The zoom, the pan and the frame belong to the stage:
    // they move the image on the stage without a new preview.
    private static ImageEdit Processing(ImageEdit edit) => edit with
    {
        Zoom = 100, PanX = 0, PanY = 0, FrameLeft = 0, FrameTop = 0, FrameWidth = 0, FrameHeight = 0,
    };

    // Whether a change of the edit needs a new preview: a change of the processing, and on the String tab any change of
    // the geometry, since the String's image is the crop (a move or a zoom changes it).
    private bool NeedsPreview(ImageEdit next) =>
        Processing(next) != Processing(_edit) || (_layoutMode && GeometryOf(next) != GeometryOf(_edit));

    // Decodes the image of the input, then shows it with the current settings. A new whole image is framed on it first.
    private async void LoadImage(ImageEditInput input)
    {
        DecodedImage image;
        try
        {
            image = await ImageEditPipeline.LoadSourceAsync(input);
        }
        catch (ImageException e)
        {
            ShowMessage(e.Message);
            return;
        }
        _image = image;
        _previewCopy = null;
        if (_wholePending)
            await FrameWholeImageAsync(image);
        RefreshPreview();
    }

    // The frame of a new whole image takes the displayed size of the image, known now that it is decoded (the whole image
    // has rotation 0, so its canvas is the image itself). A stored geometry given meanwhile, or a newer image, cancels it.
    private async Task FrameWholeImageAsync(DecodedImage image)
    {
        try
        {
            (int width, int height) = await ImageOperations.CanvasSizeAsync(image.Image, 0, 0);
            if (!_layoutMode || !_wholePending || !ReferenceEquals(image, _image))
                return;
            _wholePending = false;
            Apply(WholeImage(_edit, FittedSize(width, height, ImageBoxSize)));
        }
        catch (ImageException e)
        {
            ShowMessage(e.Message);
        }
    }

    // Asks for a preview of the image with the current settings. One preview runs at a time, and the last request wins
    // (LatestRunner).
    private async void RefreshPreview()
    {
        if (_image == null)
            return;
        await _preview.RequestAsync();
    }

    // Shows the image processed with the current settings. The previews run on the preview copy of the image
    // (PreviewCopyOfAsync), with the blur scaled to the copy (ImageEditPipeline.WithPreviewBlur): a slider step blurs at most
    // PreviewMaxSide px. On the String tab two images are shown: the source image, the whole image with the same
    // settings and no crop (under the frame and outside it), and the String target (StringTargetAsync), the
    // image that Compute nails and Compute path use, drawn in the crop frame. In the Compute path it is the job preview
    // (ImageEditPipeline.PreviewAsync). The blurs of the target and of the source are kept (BlurCache) while the page is
    // loaded. All run on a worker thread.
    private async Task ShowPreviewAsync(LatestRunner run)
    {
        if (_image is not { } decoded)
            return;
        ImageEdit edit = _edit;
        BlurCache? cache = IsLoaded ? _blur : null;
        try
        {
            PreviewCopy copy = await PreviewCopyOfAsync(decoded);
            RgbaImage image = copy.Image;
            ImageEdit previewEdit = ImageEditPipeline.WithPreviewBlur(edit, copy.Scale);
            RgbaImage? processed = _layoutMode
                ? await StringTargetAsync(image, previewEdit, cache)
                : await ImageEditPipeline.PreviewAsync(image, previewEdit, _support, cache);
            // The measured size of the image places its outline and its handles (OutlineBounds).
            if (_layoutMode)
                Render();
            if (processed == null)
                return;
            if (run.Superseded)
                return;
            byte[] png = await Images.MakeThumbnailPngAsync(processed, PreviewMaxSide);
            if (_layoutMode)
            {
                // The source image: the whole image with the same settings, without the crop. Its blur is kept in its own
                // entry (_blurSource), so a levels change re-blurs neither image.
                RgbaImage source = await ImageEditPipeline.PreviewAsync(image, previewEdit, null,
                    IsLoaded ? _blurSource : null);
                byte[] sourcePng = await Images.MakeThumbnailPngAsync(source, PreviewMaxSide);
                if (run.Superseded)
                    return;
                PreviewImage.Source = await ToBitmapAsync(sourcePng);
                TargetImage.Source = await ToBitmapAsync(png);
                PreviewIcon.Visibility = Visibility.Collapsed;
            }
            else
            {
                if (run.Superseded)
                    return;
                PreviewImage.Source = await ToBitmapAsync(png);
                PreviewIcon.Visibility = Visibility.Collapsed;
            }
        }
        catch (ImageException e)
        {
            ShowMessage(e.Message);
        }
    }

    // The preview copy of a decoded image for the current PreviewMaxSide. Made once and kept in _previewCopy, so the next step
    // gets the same copy object (the key of BlurCache). A copy whose image left the stage while it was made is not kept.
    private async Task<PreviewCopy> PreviewCopyOfAsync(DecodedImage decoded)
    {
        int maxSide = _previewMaxSide;
        if (_previewCopy is { } kept && kept.MaxSide == maxSide)
            return kept;
        RgbaImage full = decoded.Image;
        RgbaImage image = await Images.MakeThumbnailAsync(full, maxSide);
        double scale = ImageEditPipeline.PreviewBlurScale(full.Width, full.Height, image.Width, image.Height);
        PreviewCopy copy = new PreviewCopy(maxSide, image, scale);
        if (ReferenceEquals(decoded, _image))
            _previewCopy = copy;
        return copy;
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

    // Places the image and the frame on the stage. The image moves under the fixed frame. The rotation and the
    // mirror are in the image itself (the preview is the processed image), so the stage only zooms and moves it.
    // The stage centre is the origin of the frame and of the image's move.
    private void Render()
    {
        SyncView();
        double cx = CentreX;
        double cy = CentreY;
        // The edit and the frame are in px of the base view: the zoom of the view scales every length of them (it is 1 outside
        // LayoutMode).
        double view = _view.Zoom;
        // The box of the image (ImageBoxSize): its size is the one the geometry is measured in.
        (ImageBorder.Width, ImageBorder.Height) = ImageBoxSize;

        double zoom = _edit.Zoom / 100.0 * view;
        ImageScale.ScaleX = zoom;
        ImageScale.ScaleY = zoom;
        ImageRotate.Angle = 0;
        ImageMove.X = _edit.PanX * view;
        ImageMove.Y = _edit.PanY * view;
        Canvas.SetLeft(ImageBorder, cx - ImageBorder.Width / 2);
        Canvas.SetTop(ImageBorder, cy - ImageBorder.Height / 2);
        // The source image moves and scales under the frame; the String target is not drawn over it (no duplicate).
        TargetImage.Visibility = Visibility.Collapsed;
        // On the String tab the crop shows by the dim outside it and the string image; the outline of the image shows its size.
        CropFrame.Visibility = _layoutMode ? Visibility.Collapsed : Visibility.Visible;
        // The layout shows its message only. The job mode shows its hint even without a message.
        bool hint = !_layoutMode && !_readOnly;
        StageCaption.Visibility = hint || _message.Length > 0 ? Visibility.Visible : Visibility.Collapsed;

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
            StageCaption.Text = "Support: " + _support.Name + ", " + _support.WidthMm + " × " + _support.HeightMm + " mm";
        }
        else
        {
            left = _edit.FrameLeft;
            top = _edit.FrameTop;
            width = _edit.FrameWidth;
            height = _edit.FrameHeight;
            StageCaption.Text = _readOnly || _layoutMode ? _message : "Drag a handle of the image outline to scale the image. Drag the image to move it under the frame.";
        }

        CropFrame.Width = width * view;
        CropFrame.Height = height * view;
        Canvas.SetLeft(CropFrame, cx + left * view);
        Canvas.SetTop(CropFrame, cy + top * view);
        // The string image fills the crop frame (LayoutMode).
        TargetImage.Width = width * view;
        TargetImage.Height = height * view;
        Canvas.SetLeft(TargetImage, cx + left * view);
        Canvas.SetTop(TargetImage, cy + top * view);
        // The outline of the image (LayoutMode): its handles scale it, and it is hidden while its size is not known.
        if (OutlineBounds() is { } outline)
        {
            ImageOutline.Visibility = Visibility.Visible;
            ImageOutline.Width = outline.Right - outline.Left;
            ImageOutline.Height = outline.Bottom - outline.Top;
            Canvas.SetLeft(ImageOutline, outline.Left);
            Canvas.SetTop(ImageOutline, outline.Top);
        }
        else
        {
            ImageOutline.Visibility = Visibility.Collapsed;
        }
        RenderLayout();
    }

    // The bounds of the image outline on the stage, in px, or null when there is none: not on the Compute path, and not while
    // the image's displayed size is not known (no image measured for its rotation).
    private (double Left, double Top, double Right, double Bottom)? OutlineBounds()
    {
        if (!_layoutMode || _readOnly)
            return null;
        return ImageStageBounds();
    }

    // The image's bounds in the stage's pixels: ImageBounds at the view's zoom, from the centre of the stage. Null while the
    // image's displayed size is not known. The outline (OutlineBounds) and the area of the drawing that a click on the Compute path
    // opens the path viewer on (Stage_Tapped) are these bounds.
    private (double Left, double Top, double Right, double Bottom)? ImageStageBounds()
    {
        if (DisplayedSizeOf(_edit) is null)
            return null;
        (double left, double top, double right, double bottom) = ImageBounds(_edit);
        double view = _view.Zoom;
        return (CentreX + left * view, CentreY + top * view, CentreX + right * view, CentreY + bottom * view);
    }

    // The pixel of 0 mm (the centre of the support) and the pixels per mm, in the stage as the view shows it now. The base view
    // is centred on the stage at _mmScale px per mm; the edit, the pan and the frame stay in px of the base view.
    private double CentreX => _view.CentreX;

    private double CentreY => _view.CentreY;

    private double MmScale => _view.Scale;

    // Gives the view its base (the size of the stage and the scale of the support) before anything is placed. Raises nothing.
    private void SyncView() => _view.SetBase(_mmScale, Stage.ActualWidth / 2, Stage.ActualHeight / 2);

    // The layout stays inside the stage: what passes its edge is clipped, as on the Support page preview.
    private void UpdateStageClip() =>
        Stage.Clip = _layoutMode ? new RectangleGeometry { Rect = new Windows.Foundation.Rect(0, 0, Stage.ActualWidth, Stage.ActualHeight) } : null;

    // The middle of the stage: the point the buttons of the zoom strip zoom around.
    private Point StageMiddle() => new Point(Stage.ActualWidth / 2, Stage.ActualHeight / 2);

    // A point in mm from the centre of the support, in the stage's pixels, and back (StageMapping).
    private Point ToStage(double x, double y) =>
        new Point(StageMapping.PixelX(CentreX, x, MmScale), StageMapping.PixelY(CentreY, y, MmScale));

    private (double X, double Y) ToMm(Point p) =>
        (StageMapping.MmX(CentreX, p.X, MmScale), StageMapping.MmY(CentreY, p.Y, MmScale));

    // The side of the support in mm: the longer side of the extent of its outline, or the default when it has none.
    private static double SupportSideMm(SupportOutlineMm outline)
    {
        (double width, double height) = SupportExtentMm(outline);
        return Math.Max(width, height);
    }

    // The extent of the support in mm (width and height of its outline's box), or the default square when it has none.
    internal static (double Width, double Height) SupportExtentMm(SupportOutlineMm outline)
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

    // Draws the string layer. Nothing is drawn outside LayoutMode. The layers are in mm under the view (SyncMmLayers), and the
    // outlines and the nails are cut to the stage (ApplyLayoutOffset).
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
        // A stage with no nailing area or no nails collapses its layer, so that it is not reported as drawn.
        NailingAreaPath.Visibility = _layoutMode && _nailingArea is { Points.Count: >= 3 } ? Visibility.Visible : Visibility.Collapsed;
        NailsPath.Visibility = _layoutMode && _nails.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        ReadoutText.Visibility = visibility;
        ViewTools.Visibility = visibility;
        // The caption and the readout keep clear of the rulers on the String tab.
        StageCaption.Margin = _layoutMode ? new Thickness(MmRulers.LeftPx + 8, MmRulers.TopPx + 8, 20, 20) : new Thickness(20);
        if (!_layoutMode)
        {
            RenderAreaHandles();
            RenderNoNailZone();
            return;
        }
        SyncView();
        SyncMmLayers();
        ViewTools.Show(_view.Zoom);
        ViewTools.PlaceTopRight(Stage.ActualWidth);
        // The caption wraps before the zoom strip at the top right.
        StageCaption.MaxWidth = Math.Max(0, Canvas.GetLeft(ViewTools) - StageCaption.Margin.Left - 8);
        Canvas.SetLeft(ReadoutText, MmRulers.LeftPx + 8);
        Canvas.SetTop(ReadoutText, Stage.ActualHeight - 56);
        GripsPath.Data = OutlineGripsGeometry();
        RenderRulers();
        ApplyLayoutOffset();
        RenderStrings();
    }

    // The handles of the image outline (OutlineHandles.Grips), or null while the outline is not shown.
    private Geometry? OutlineGripsGeometry() => OutlineBounds() is { } outline ? OutlineHandles.Grips(outline) : null;

    // The nailing area as it is drawn, in mm from its origin: the area at the scale of a resize in progress (each point times the
    // scale of its axis), the area itself otherwise. Null when there is none.
    private SupportOutlineMm? DrawnArea()
    {
        if (_nailingArea == null || _areaScale == (1, 1))
            return _nailingArea;
        var points = new List<(double X, double Y)>(_nailingArea.Points.Count);
        foreach ((double x, double y) in _nailingArea.Points)
            points.Add((x * _areaScale.X, y * _areaScale.Y));
        return new SupportOutlineMm(points);
    }

    // The box of the nailing area on the stage, in px (y down), at the layout offset, or null while the pointer cannot edit the area:
    // no handles (AreaHandles None), a read-only stage, or no area with an extent.
    private (double Left, double Top, double Right, double Bottom)? AreaBounds()
    {
        if (!_layoutMode || _readOnly || _areaHandles == NailingAreaHandles.None || AreaExtentMm(DrawnArea()) is not { } extent)
            return null;
        Point topLeft = ToStage(extent.MinX + _offset.X, extent.MaxY + _offset.Y);
        Point bottomRight = ToStage(extent.MaxX + _offset.X, extent.MinY + _offset.Y);
        return (topLeft.X, topLeft.Y, bottomRight.X, bottomRight.Y);
    }

    // The box of an area in mm from its origin (y up), or null when it has fewer than three points or no width or no height.
    private static (double MinX, double MinY, double MaxX, double MaxY)? AreaExtentMm(SupportOutlineMm? area)
    {
        if (area == null || area.Points.Count < 3)
            return null;
        double minX = double.MaxValue;
        double minY = double.MaxValue;
        double maxX = double.MinValue;
        double maxY = double.MinValue;
        foreach ((double x, double y) in area.Points)
        {
            minX = Math.Min(minX, x);
            minY = Math.Min(minY, y);
            maxX = Math.Max(maxX, x);
            maxY = Math.Max(maxY, y);
        }
        return maxX > minX && maxY > minY ? (minX, minY, maxX, maxY) : null;
    }

    // Draws the box of the nailing area and its handles at the offset, or hides them while the pointer cannot edit the area.
    private void RenderAreaHandles()
    {
        if (AreaBounds() is not { } box)
        {
            AreaFramePath.Visibility = Visibility.Collapsed;
            AreaGripsPath.Visibility = Visibility.Collapsed;
            return;
        }
        // The box and its grips are cut to the stage plus the margin, so their size stays bounded at any zoom. The y of the stage
        // grows downwards, so the top edge is the smaller y, which ToRect takes as its bottom argument.
        double left = -ClipMarginPx;
        double top = -ClipMarginPx;
        double right = Stage.ActualWidth + ClipMarginPx;
        double bottom = Stage.ActualHeight + ClipMarginPx;
        var corners = new List<Point> { new(box.Left, box.Top), new(box.Right, box.Top), new(box.Right, box.Bottom), new(box.Left, box.Bottom) };
        List<Point> clipped = StageClip.ToRect(corners, left, top, right, bottom);
        if (clipped.Count < 3)
        {
            AreaFramePath.Visibility = Visibility.Collapsed;
            AreaGripsPath.Visibility = Visibility.Collapsed;
            return;
        }
        var figure = new PathFigure { StartPoint = clipped[0], IsClosed = true, IsFilled = false };
        for (int i = 1; i < clipped.Count; i++)
            figure.Segments.Add(new LineSegment { Point = clipped[i] });
        AreaFramePath.Data = new PathGeometry { Figures = new PathFigureCollection { figure } };
        var grips = new GeometryGroup();
        (double X, double Y)[] centres =
        {
            (box.Left, box.Top), ((box.Left + box.Right) / 2, box.Top), (box.Right, box.Top),
            (box.Left, (box.Top + box.Bottom) / 2), (box.Right, (box.Top + box.Bottom) / 2),
            (box.Left, box.Bottom), ((box.Left + box.Right) / 2, box.Bottom), (box.Right, box.Bottom),
        };
        foreach ((double x, double y) in centres)
            if (x >= left && x <= right && y >= top && y <= bottom)
                grips.Children.Add(new RectangleGeometry { Rect = new Rect(x - OutlineHandles.GripHalfPx, y - OutlineHandles.GripHalfPx, 2 * OutlineHandles.GripHalfPx, 2 * OutlineHandles.GripHalfPx) });
        AreaGripsPath.Data = grips;
        AreaFramePath.Visibility = Visibility.Visible;
        AreaGripsPath.Visibility = Visibility.Visible;
    }

    // Draws the zone where no nail fits (LayoutMinDistanceMm): the area the page placed (SetLayoutNoNailArea), or else the nailing area at
    // the layout offset, inside the support and closer than the minimum distance to its outline. Collapsed while there is no area or the
    // minimum distance is zero.
    private void RenderNoNailZone()
    {
        IReadOnlyList<SupportOutlineMm>? placed = _noNailArea
            ?? (DrawnArea() is { } area ? new[] { NoNailZone.Moved(area, _offset) } : null);
        if (!_layoutMode || _outline is not { } outline || placed is not { } zoneAreas)
        {
            NoNailZonePath.Visibility = Visibility.Collapsed;
            return;
        }
        var zone = new GeometryGroup();
        foreach ((double x, double y, double width, double height) in
                 NoNailZone.Rectangles(outline, zoneAreas, _minDistanceMm, 1 / MmScale, VisibleMm()))
        {
            Point topLeft = ToStage(x, y + height);
            Point bottomRight = ToStage(x + width, y);
            zone.Children.Add(new RectangleGeometry
            {
                Rect = new Rect(topLeft.X, topLeft.Y, bottomRight.X - topLeft.X, bottomRight.Y - topLeft.Y),
            });
        }
        NoNailZonePath.Data = zone;
        NoNailZonePath.Visibility = zone.Children.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // The part of the stage in mm from the centre of the support: left, bottom, right and top. The zone is only drawn there, since
    // what lies outside the stage is clipped, and a zoomed stage would otherwise compute cells it never shows.
    private (double Left, double Bottom, double Right, double Top) VisibleMm()
    {
        (double left, double top) = ToMm(new Point(0, 0));
        (double right, double bottom) = ToMm(new Point(Stage.ActualWidth, Stage.ActualHeight));
        return (left, bottom, right, top);
    }

    // The layout offset (mm) that puts an area, scaled by `scale` about its origin, with the bottom left corner of its box at
    // `boundsMm` (Left, Bottom), given the bottom left corner of the box of the unscaled area from its origin (`areaMin`). Pure.
    internal static (double X, double Y) AreaOffsetAfter((double X, double Y) areaMin, (double X, double Y) scale,
                                                         (double Left, double Bottom) boundsMm) =>
        (boundsMm.Left - areaMin.X * scale.X, boundsMm.Bottom - areaMin.Y * scale.Y);

    // The millimetre rulers: the top ruler and the left one, marked from the centre of the support (0 mm), every 10 mm at the
    // usual scale, with a label every fifth mark (MmRulers).
    private void RenderRulers() => _rulers.Render(Stage.ActualWidth, Stage.ActualHeight, CentreX, CentreY, MmScale);

    // Moves the nails and the shape of the layout to the offset, in mm, with the box of the area and its handles, and shows the
    // readout of Readout. The outlines and the nails are cut to the stage at the offset, so they are built again here.
    private void ApplyLayoutOffset()
    {
        UpdateLayoutGeometry();
        // The offset moves the nails and the shape from the centre: a positive y moves them up.
        NailsMove.X = _offset.X;
        NailsMove.Y = _offset.Y;
        NailingAreaMove.X = _offset.X;
        NailingAreaMove.Y = _offset.Y;
        RenderAreaHandles();
        RenderNoNailZone();
        ShowReadout(IdleText());
    }

    // The readout while no pointer is over the stage: the layout position, or the size of the support (Readout). A support with
    // no outline has no size.
    private string IdleText()
    {
        if (Readout == StageReadout.LayoutOffset)
            return LayoutText();
        return _outline is { Points.Count: >= 3 } ? SupportSizeText(_supportMm) : "No support outline";
    }

    private string LayoutText() => "Layout x " + Millimetres(_offset.X) + " mm, y " + Millimetres(_offset.Y) + " mm";

    // "Support 200.0 × 150.0 mm": the width and the height of the extent of a support outline, in mm, with one decimal.
    internal static string SupportSizeText((double Width, double Height) extentMm) =>
        "Support " + Millimetres(extentMm.Width) + " × " + Millimetres(extentMm.Height) + " mm";

    private static string Millimetres(double value) => value.ToString("0.0", CultureInfo.InvariantCulture);

    // Shows the readout text and gives it to the stage as its automation name. Only on the String tab.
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

    // A closed polygon in mm from the centre of the support, cut to ClipWindowMm for the layer that moves it by layerOffset. Null when
    // fewer than three points remain. Its area is filled, so the support fill covers it. A stroke ignores the fill.
    private Geometry? OutlineGeometry(SupportOutlineMm? outline, (double X, double Y) layerOffset)
    {
        if (outline == null || outline.Points.Count < 3)
            return null;
        var points = new List<Point>(outline.Points.Count);
        foreach ((double x, double y) in outline.Points)
            points.Add(new Point(x, y));
        (double left, double bottom, double right, double top) = ClipWindowMm(layerOffset);
        points = StageClip.ToRect(points, left, bottom, right, top);
        if (points.Count < 3)
            return null;
        // One segment holds the vertices: a LineSegment per vertex makes a XAML object per vertex at each change.
        var rest = new PointCollection();
        for (int i = 1; i < points.Count; i++)
            rest.Add(points[i]);
        var figure = new PathFigure { StartPoint = points[0], IsClosed = true, IsFilled = true };
        figure.Segments.Add(new PolyLineSegment { Points = rest });
        return new PathGeometry { Figures = new PathFigureCollection { figure } };
    }

    // The part of the stage in mm, in the coordinates of a layer moved by `layerOffset`, with a margin of ClipMarginPx. The layers
    // are cut to it, so their size stays bounded at any zoom.
    private (double Left, double Bottom, double Right, double Top) ClipWindowMm((double X, double Y) layerOffset)
    {
        (double left, double bottom, double right, double top) = VisibleMm();
        double margin = ClipMarginPx / MmScale;
        return (left - margin - layerOffset.X, bottom - margin - layerOffset.Y, right + margin - layerOffset.X, top + margin - layerOffset.Y);
    }

    // Builds the layers that are cut to the stage, in mm: the support (it does not move), and the nailing area and the nails at the
    // layout offset. ApplyLayoutOffset calls it, because the cut follows the view and the offset.
    private void UpdateLayoutGeometry()
    {
        SupportFill.Data = OutlineGeometry(_outline, (0.0, 0.0));
        SupportPath.Data = OutlineGeometry(_outline, (0.0, 0.0));
        NailingAreaPath.Data = OutlineGeometry(DrawnArea(), _offset);
        NailsPath.Data = NailsGeometry();
    }

    // Sets the layers that are drawn in mm to the view: the scale (y is flipped, as mm grow upwards) and the pixel of 0 mm. A stroke
    // keeps its width in pixels, so its width is divided by the scale.
    private void SyncMmLayers()
    {
        double scale = MmScale;
        if (!(scale > 0))
            return;
        SetMmLayer(FillLayerScale, FillLayerMove, scale);
        SetMmLayer(LineLayerScale, LineLayerMove, scale);
        SetMmLayer(NailLayerScale, NailLayerMove, scale);
        SupportPath.StrokeThickness = DrawingStyle.SupportThickness / scale;
        NailingAreaPath.StrokeThickness = DrawingStyle.NailingAreaThickness / scale;
    }

    private void SetMmLayer(ScaleTransform layerScale, TranslateTransform layerMove, double scale)
    {
        layerScale.ScaleX = scale;
        layerScale.ScaleY = -scale;
        layerMove.X = CentreX;
        layerMove.Y = CentreY;
    }

    // The radius a nail is drawn with, in mm: its real radius, or with EnlargeNails the one of EnlargedRadiusMm.
    private double DrawnRadiusMm(LayoutNailMm nail) =>
        _enlargeNails ? EnlargedRadiusMm(nail.DiameterMm, MmScale) : nail.DiameterMm / 2;

    // The nails as dots of their drawn radius, in mm. Above DrawnNailLimit nails, every nth one is drawn. A nail whose disc lies outside
    // the window of ClipWindowMm (for the layout offset) is left out. The dots are filled with the nail colour of DrawingStyle (NailsPath).
    // The geometry is built at each view change, so the minimum of EnlargeNails follows the zoom.
    private Geometry NailsGeometry()
    {
        var group = new GeometryGroup();
        int stride = (_nails.Count + DrawnNailLimit - 1) / DrawnNailLimit;
        (double left, double bottom, double right, double top) = ClipWindowMm(_offset);
        for (int i = 0; i < _nails.Count; i += Math.Max(1, stride))
        {
            LayoutNailMm nail = _nails[i];
            double radius = DrawnRadiusMm(nail);
            if (nail.X + radius < left || nail.X - radius > right || nail.Y + radius < bottom || nail.Y - radius > top)
                continue;
            group.Children.Add(new EllipseGeometry { Center = new Point(nail.X, nail.Y), RadiusX = radius, RadiusY = radius });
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
            double limit = Math.Max(reach, DrawnRadiusMm(nail));
            double distance = dx * dx + dy * dy;
            if (distance <= limit * limit && distance < best)
            {
                best = distance;
                found = i;
            }
        }
        return found;
    }

    // On the String tab a press starts a drag: on a nail, the layout; on a handle of the box of the nailing area, its resize;
    // inside that box, the layout; else on a handle of the image outline, the scale; on the image, the image moves; on the empty
    // stage, or with the middle button anywhere, the view (as the support editor). A read-only stage only moves its view. The
    // Compute path has no pointer edit.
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
        if (LayoutMovable && NailAt(x, y) >= 0)
            return StageDrag.Layout;
        if (LayoutMovable && AreaBounds() is { } area)
        {
            if (OutlineHandles.At(area, p).Any)
                return StageDrag.AreaScale;
            if (Within(area, p))
                return StageDrag.Layout;
        }
        HandlesAt(p, out bool left, out bool right, out bool top, out bool bottom);
        if (left || right || top || bottom)
            return StageDrag.Scale;
        return OnImage(p) ? StageDrag.Image : StageDrag.View;
    }

    // True when the point lies inside the bounds.
    private static bool Within((double Left, double Top, double Right, double Bottom) bounds, Point p) =>
        p.X >= bounds.Left && p.X <= bounds.Right && p.Y >= bounds.Top && p.Y <= bounds.Bottom;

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
            case StageDrag.Image:
            case StageDrag.Scale:
                HandlesAt(p, out _grabLeft, out _grabRight, out _grabTop, out _grabBottom);
                _dragStart = p;
                _dragEdit = _edit;
                break;
            case StageDrag.AreaScale:
                _areaStart = AreaBounds()!.Value;
                _areaGrab = OutlineHandles.At(_areaStart, p);
                _dragOffset = _offset;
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
        {
            SetCursor(PathCursor(pointer));
            return;
        }
        if (_drag == StageDrag.None)
        {
            ShowPointer(pointer);
            SetCursor(HoverCursor(pointer));
            return;
        }
        if (_drag == StageDrag.Layout)
            MoveLayout(pointer);
        else if (_drag == StageDrag.Image)
            MoveImage(pointer);
        else if (_drag == StageDrag.AreaScale)
            MoveAreaScale(pointer);
        else
            MoveScale(pointer);
        e.Handled = true;
    }

    // The nailing area follows the handle the press grabbed (OutlineHandles.Resized): the edges it did not grab stay, and a shape
    // with one size keeps its ratio. The area is drawn at its new scale and offset, and the nails move with the offset.
    private void MoveAreaScale(Point pointer)
    {
        if (AreaExtentMm(_nailingArea) is not { } extent)
            return;
        (double Left, double Top, double Right, double Bottom) start = _areaStart;
        (double left, double top, double right, double bottom) = OutlineHandles.Resized(start, _areaGrab, pointer,
            _areaHandles == NailingAreaHandles.KeepRatio, MinAreaSidePx);
        _areaScale = ((right - left) / (start.Right - start.Left), (bottom - top) / (start.Bottom - start.Top));
        (double leftMm, double bottomMm) = ToMm(new Point(left, bottom));
        _offset = AreaOffsetAfter((extent.MinX, extent.MinY), _areaScale, (leftMm, bottomMm));
        ApplyLayoutOffset();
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

    // The image moves under the frame by the pointer's move (in px of the base view: the view's zoom is divided out).
    private void MoveImage(Point pointer)
    {
        double view = _view.Zoom;
        Apply(_dragEdit with
        {
            PanX = _dragEdit.PanX + (pointer.X - _dragStart.X) / view,
            PanY = _dragEdit.PanY + (pointer.Y - _dragStart.Y) / view,
        });
    }

    // The image scales with the handle the press grabbed: a corner keeps the opposite corner in place, an edge keeps the middle
    // of the opposite edge. The scale follows the pointer along the grabbed direction (uniform: the stored geometry has one
    // zoom). The crop frame does not move, and the string image is rebuilt by Apply.
    private void MoveScale(Point pointer)
    {
        ImageEdit start = _dragEdit;
        (double left, double top, double right, double bottom) = ImageBounds(start);
        double middleX = (left + right) / 2;
        double middleY = (top + bottom) / 2;
        // The grabbed point and the anchor on each axis; an axis that is not grabbed uses the middle of the image.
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

    // The handles of the image outline the pointer is on, within the grip distance (OutlineHandles.At). None while the outline
    // is not shown.
    private void HandlesAt(Point p, out bool left, out bool right, out bool top, out bool bottom)
    {
        OutlineHandles.Grab grab = OutlineBounds() is { } outline ? OutlineHandles.At(outline, p) : default;
        (left, right, top, bottom) = (grab.Left, grab.Right, grab.Top, grab.Bottom);
    }

    // True when the point is on the image, or within the grab distance of its outline. False without an outline: the image is
    // not known yet, or there is none.
    private bool OnImage(Point p)
    {
        if (OutlineBounds() is not { } outline)
            return false;
        return p.X >= outline.Left - GrabPx && p.X <= outline.Right + GrabPx
               && p.Y >= outline.Top - GrabPx && p.Y <= outline.Bottom + GrabPx;
    }

    // True when the pointer is on an edge of the image outline, within the grab distance. Checked after the handles: an edge
    // that is not a handle moves the image.
    private bool OnImageEdge(Point p)
    {
        if (OutlineBounds() is not { } outline)
            return false;
        bool withinX = p.X >= outline.Left - GrabPx && p.X <= outline.Right + GrabPx;
        bool withinY = p.Y >= outline.Top - GrabPx && p.Y <= outline.Bottom + GrabPx;
        return withinX && withinY && (Math.Abs(p.X - outline.Left) <= GrabPx || Math.Abs(p.X - outline.Right) <= GrabPx
                                      || Math.Abs(p.Y - outline.Top) <= GrabPx || Math.Abs(p.Y - outline.Bottom) <= GrabPx);
    }

    // The cursor over the stage: a move over the layout or inside the box of the nailing area, a resize over a handle of that box or
    // of the image outline, else the arrow.
    private InputSystemCursorShape HoverCursor(Point p)
    {
        (double x, double y) = ToMm(p);
        if (LayoutMovable && NailAt(x, y) >= 0)
            return InputSystemCursorShape.SizeAll;
        if (LayoutMovable && AreaBounds() is { } area)
        {
            if (OutlineHandles.Cursor(OutlineHandles.At(area, p)) is { } areaResize)
                return areaResize;
            if (Within(area, p))
                return InputSystemCursorShape.SizeAll;
        }
        HandlesAt(p, out bool left, out bool right, out bool top, out bool bottom);
        if (OutlineHandles.Cursor(new OutlineHandles.Grab(left, right, top, bottom)) is { } resize)
            return resize;
        if (OnImageEdge(p))
            return InputSystemCursorShape.SizeAll;
        return InputSystemCursorShape.Arrow;
    }

    // The cursor of each shape, created on first use and kept: a move sets the stage cursor, so one object per shape is enough.
    private readonly Dictionary<InputSystemCursorShape, InputSystemCursor> _stageCursors = new();

    // Sets the stage cursor for the shape under the pointer. Called on each move.
    private void SetCursor(InputSystemCursorShape shape)
    {
        if (!_stageCursors.TryGetValue(shape, out InputSystemCursor? cursor))
        {
            cursor = InputSystemCursor.Create(shape);
            _stageCursors[shape] = cursor;
        }
        Stage.StageCursor = cursor;
    }

    // The wheel zooms the view around the pointer (LayoutMode, not during a drag): the whole scene, rulers included, not the size
    // of the image, which the handles, the Size slider and the + and - keys set.
    private void Stage_PointerWheelChanged(object sender, PointerRoutedEventArgs e)
    {
        PointerPoint wheel = e.GetCurrentPoint(Stage);
        e.Handled = TurnWheel(wheel.Properties.MouseWheelDelta, wheel.Position);
    }

    // Adds a turn of the wheel at the pixel `p` of the stage to the pending turns, and queues their zoom. False when the turn is not
    // taken: not in LayoutMode, a drag in progress, or a turn of 0.
    private bool TurnWheel(int delta, Point p)
    {
        if (!_layoutMode || _drag != StageDrag.None || delta == 0)
            return false;
        _pendingWheel.Add(delta, (p.X, p.Y));
        // The zoom and its render wait for the queue: turns that arrive before then are summed into one zoom.
        if (!_wheelScheduled)
        {
            _wheelScheduled = true;
            DispatcherQueue.TryEnqueue(ApplyWheelZoom);
        }
        return true;
    }

    // The turns of the wheel not applied yet (PendingWheelZoom), and whether ApplyWheelZoom is queued.
    private readonly PendingWheelZoom _pendingWheel = new();
    private bool _wheelScheduled;

    // Applies the turns of the wheel that arrived since the last call: one zoom, so one render, then the readout at the pointer.
    private void ApplyWheelZoom()
    {
        _wheelScheduled = false;
        if (!_pendingWheel.Take(out int delta, out (double X, double Y) anchor))
            return;
        Point p = new Point(anchor.X, anchor.Y);
        _view.ZoomWheel(delta, p);
        if (!_readOnly)
            ShowPointer(p);
    }

    // Changes the size of the image by one step in a direction (+1 larger, -1 smaller). On the String tab the step is a ratio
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
    // position. The committed event is raised once, when the offset has changed. A resize of the nailing area ends with its own
    // event (EndAreaScale).
    private void EndDrag()
    {
        StageDrag drag = _drag;
        _drag = StageDrag.None;
        _view.EndPan();
        Stage.ReleasePointerCaptures();
        if (drag == StageDrag.AreaScale)
            EndAreaScale();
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

    // A resize of the nailing area ends: the area keeps its new size, drawn until the page sets the area again, and
    // NailingAreaResized gives the page the scale and the offset. A resize that changed nothing raises nothing.
    private void EndAreaScale()
    {
        (double X, double Y) scale = _areaScale;
        _nailingArea = DrawnArea();
        _areaScale = (1, 1);
        if (scale == (1, 1) && _offset == _dragOffset)
            return;
        NailingAreaResized?.Invoke(this, new NailingAreaResize(scale.X, scale.Y, _offset));
    }

    // Cancels the drag in progress: the layout goes back to where the drag started, and no event is raised. A drag of the view
    // just ends, the view stays where it is.
    private void CancelDrag()
    {
        if (_drag is StageDrag.Layout or StageDrag.AreaScale)
        {
            _offset = _dragOffset;
            _areaScale = (1, 1);
            ApplyLayoutOffset();
        }
        else if ((_drag == StageDrag.Image || _drag == StageDrag.Scale) && _edit != _dragEdit)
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
        // + and - change the size of the image (the wheel zooms the view); a drag in progress keeps its size.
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
        // After a press on the image or on one of its handles, the arrow keys move the image under the frame.
        if (_nudgeTarget is StageDrag.Image or StageDrag.Scale || !LayoutMovable)
        {
            double px = (shift ? ImageNudgeShiftPx : ImageNudgePx) / _view.Zoom;
            Apply(_edit with { PanX = _edit.PanX + dx * px, PanY = _edit.PanY + dy * px });
            return;
        }
        if (_outline == null && _nails.Count == 0)
            return;
        double step = shift ? 1.0 : 0.1;
        if (TryMove(NudgedOffset(_offset, dx, dy, step)))
            LayoutOffsetCommitted?.Invoke(this, _offset);
    }

    // The layout offset after one arrow key: the arrow moves it by `step` mm in its direction, Right and Up raising x and y (mm,
    // y up). The offset is kept to 0.001 mm, so that repeated steps do not drift.
    internal static (double X, double Y) NudgedOffset((double X, double Y) offset, double dx, double dy, double step) =>
        (Math.Round(offset.X + dx * step, 3), Math.Round(offset.Y - dy * step, 3));

    // The rectangle the image takes in the box once fitted (Stretch Uniform, centred on the box: no offset from its centre), for a
    // image of width x height pixels. StringStage's ScaleOf takes the same fit for the conversion of the stored fractions.
    private static (double Width, double Height) FittedSize(int width, int height, (double Width, double Height) box)
    {
        double fitWidth = Math.Min(box.Width, box.Height * width / (double)height);
        double fitHeight = Math.Min(box.Height, box.Width * height / (double)width);
        return (fitWidth, fitHeight);
    }

    // The box the image is fitted in, in stage px. In layout mode it is the support, at the stage's scale: the crop frame is a
    // fraction of the image, so at zoom 100 % the image covers the support, and the placement takes its raster over the support
    // (the same length in mm for the nails and for the image). Outside layout mode it is the fixed box of ImageEditPipeline.
    internal (double Width, double Height) ImageBoxSize => _layoutMode
        ? (_supportMm.Width * _mmScale, _supportMm.Height * _mmScale)
        : (ImageEditPipeline.BoxWidth, ImageEditPipeline.BoxHeight);

    // The displayed size of the image under the rotation of an edit, from the canvas measured on the preview copy of this image
    // and this rotation. Null while that canvas is not known: no copy made yet, or a rotation not previewed yet.
    private (double Width, double Height)? DisplayedSizeOf(ImageEdit edit)
    {
        if (_canvas is not { } canvas || _previewCopy is not { } copy || !ReferenceEquals(canvas.Source, copy.Image)
            || canvas.Rotation != GeometryOf(edit).Rotation || canvas.Width <= 0 || canvas.Height <= 0)
            return null;
        return FittedSize(canvas.Width, canvas.Height, ImageBoxSize);
    }

    // The image's bounds in the stage's coordinates from its centre, for an edit: the displayed image (DisplayedSizeOf) scaled by
    // the zoom and moved by the pan (the placement of Render). Unbounded while the displayed size is not known.
    private (double Left, double Top, double Right, double Bottom) ImageBounds(ImageEdit edit)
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
        UpdateStageClip();
        Render();
    }

    // A click on the drawing of the Compute path (its area in the stage) raises PathOpened when the job is finished (CanOpenPath).
    // A click elsewhere on the stage does nothing, and so does a click without a path, so the String tab is not affected.
    private void Stage_Tapped(object sender, TappedRoutedEventArgs e) => OpenPathAt(e.GetPosition(Stage));

    // The tap of the UI test runner: a point of the stage given as fractions of its width and height, handled as a click there.
    internal void TapAt(double fractionX, double fractionY) =>
        OpenPathAt(new Point(Stage.ActualWidth * fractionX, Stage.ActualHeight * fractionY));

    private void OpenPathAt(Point p)
    {
        if (CanOpenPath && PathAt(p))
            PathOpened?.Invoke(this, EventArgs.Empty);
    }

    // True when a path is shown and the point is in its image area (ImageStageBounds).
    private bool PathAt(Point p)
    {
        if (!_layoutMode || _path == null || ImageStageBounds() is not { } bounds)
            return false;
        return p.X >= bounds.Left && p.X <= bounds.Right && p.Y >= bounds.Top && p.Y <= bounds.Bottom;
    }

    // The pointing hand over the drawing of a finished job. WinUI has no magnifier shape, so the hand is the clickable cursor.
    private InputSystemCursorShape PathCursor(Point p) =>
        CanOpenPath && PathAt(p) ? InputSystemCursorShape.Hand : InputSystemCursorShape.Arrow;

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

    // The zoom slider of the rail: on the String tab it sets the zoom as SetZoom does, the clamp included.
    private void Zoom_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_layoutMode)
            SetZoom(e.NewValue);
        else
            Change(edit => edit with { Zoom = e.NewValue });
    }

    // Sets the zoom of the string (the page's Size slider and the + and - keys; LayoutMode only): the image scales
    // around the centre of the crop frame. The frame may extend beyond the image (the uncovered part is transparent).
    public void SetZoom(double percent)
    {
        if (!_layoutMode)
            return;
        Change(edit => ZoomWithin(edit, percent, edit.FrameLeft + edit.FrameWidth / 2, edit.FrameTop + edit.FrameHeight / 2));
    }

    // The zoom on the String tab: the image scales around a point of the stage (px from its centre), which keeps its place.
    // The pan moves by the same factor, so the image point under that point stays there. The crop frame is not moved.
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

    // The image at `percent` (5 to 2000) around the stage point (ax, ay). Every change of the Size goes through here.
    private ImageEdit ZoomWithin(ImageEdit edit, double percent, double ax, double ay) =>
        ZoomAround(edit, Math.Clamp(percent, MinZoomPercent, MaxZoomPercent), ax, ay);

    // The zoom range of the string image, in percent (the backend's range of a string's zoom). 2000 is the
    // inverse of 5, so that 100 is at the middle of the Size slider on its logarithmic scale.
    private const double MinZoomPercent = 5;
    private const double MaxZoomPercent = 2000;

    // The image's position in mm, y up: its pan from the centre of its crop frame, over the scale of the support (LayoutMode).
    // Setting it moves the image under the frame, as a drag does.
    public (double X, double Y) ImageOffsetMm
    {
        get => (StageMapping.MmX(FrameCentreX, _edit.PanX, _mmScale), StageMapping.MmY(FrameCentreY, _edit.PanY, _mmScale));
        set => Apply(_edit with
        {
            PanX = StageMapping.PixelX(FrameCentreX, value.X, _mmScale),
            PanY = StageMapping.PixelY(FrameCentreY, value.Y, _mmScale),
        });
    }

    private double FrameCentreX => _edit.FrameLeft + _edit.FrameWidth / 2;

    private double FrameCentreY => _edit.FrameTop + _edit.FrameHeight / 2;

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
        ClearBlurs();
        ImageEdit before = _edit;
        _edit = StartEdit(ImageEdit.None);
        LoadControls(_edit);
        Render();
        RaiseLayoutChanges(before);
        RefreshPreview();
        DecodedImage? image = _image;
        if (_wholePending && image != null)
            _ = FrameWholeImageAsync(image);
    }

    // Stores the adjustments of the job when the image is stored in the project (ImageEditPipeline.StoreAdjustmentsAsync).
    // Without an image in the project, nothing is stored. False keeps the stage shown with the reason.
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
        catch (ImageException e)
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
