// The Compute nails page (spec 004, T086, spec 007 iteration 6), bound to the project. Its input is a composition
// (FR-022): the support, the nail layout, the image and the offset of the nails come from it. The composition chosen and
// the parameters of the chosen placement are saved in compute.json (compute_nails, ADR 0025, 0026, 0028 and 0033: the computed
// name, the number of nails, the black and white threshold and the seed too) through Session/JobsEntry.cs, so that they survive a save
// and a restart. "Generate nails" is enabled by the backend's check of the run's input (loomora_placement_validate,
// Session/PlacementCheck.cs): the page holds no rule. A light project is read-only (Session/ReadOnly.cs). "Generate nails"
// runs the placement (Session/PlacementRun.cs) on a worker thread and writes the layout it computed (contracts/ui-generate-nails.md,
// "Running"). The Motif placement (spec 010, contracts/motif-layout.md) is the fifth placement: it is asked of the backend with the
// method `motif` (MotifBackend), and the answer of the backend is shown under its controls before any run.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputeNailsPage : Page
{
    // Indexes of the placements (PlacementIndex), in the order of the radio buttons of the one list in the XAML.
    private const int OutlineIndex = 0;
    private const int EdgesIndex = 1;
    private const int DensityIndex = 2;
    private const int MeshIndex = 3;
    private const int MotifIndex = 4;

    // The tokens of the closed lists of compute_nails (ADR 0025), in the order of the combo box items.
    private static readonly string[] Placements =
    {
        JobsEntry.PlacementOutline, JobsEntry.PlacementEdge, JobsEntry.PlacementDensity, JobsEntry.PlacementMesh,
    };
    private static readonly string[] Detectors = { "canny", "sobel" };

    // The index of Canny in Detectors: the two thresholds are Canny's only (Sobel keeps their values, disabled).
    private const int CannyIndex = 0;
    private static readonly string[] DensityMethods = { "blue_noise", "voronoi_halftoning", "poisson_disk_sampling" };
    private static readonly string[] MeshMethods = { "adaptive_grid", "delaunay_triangulation" };

    // The tokens of the motif (contracts/motif-layout.md, section 1), in the order of the combo box items. The first of each list is
    // the default of data-model.md, section 2.
    private static readonly string[] MotifPatterns = { "hatching", "triangulation", "polygonal_patterns" };
    private static readonly string[] MotifShapes = { "squares", "diamonds", "honeycomb" };
    private const int HatchingIndex = 0;
    private const int TriangulationIndex = 1;
    private const int PolygonalIndex = 2;

    // The defaults of the members of a motif (data-model.md, section 2): a box with no number sends its default.
    private const double DefaultAngleDeg = 45;
    private const double DefaultStepMm = 5;
    private const double DefaultSpacingMm = 10;
    private const double DefaultCellSizeMm = 10;

    // The text beside Generate nails while the motif is refused: the reason itself is under the Motif controls.
    private const string MotifRefusedPointer = "The motif is refused. The reason is under the Motif controls.";
    private const string MotifNotSavedText = "The motif is stored in the layout when nails are generated. The choice of the motif is not saved in compute.json: its parameters are kept only while this page is open.";

    // The nail count of a run when its layout gives none (CurrentParametersAsync). A count is from 5 to 100000 nails (ADR 0033).
    private const int DefaultNailCount = 200;

    // The picture types (images.<id>.adjustments.type): the black and white threshold is shown for a photograph only, and
    // edge and mesh take solid shapes, density takes a photograph (GreyReason).
    private const string PhotographType = "photograph";
    private const string SolidShapesType = "solid_shapes";

    // The reasons a placement is greyed (its help text, GreyReason).
    private const string SolidOnlyReason = "Available for solid shapes only.";
    private const string PhotographOnlyReason = "Available for photographs only.";
    private const string NoPictureReason = "Needs a composition with a picture.";

    // The black and white threshold used when the core gives none for the picture (no picture to read): the middle of the
    // range. It is not kept, so the next computation gives the automatic value.
    private const int FallbackThreshold = 128;

    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string SobelReason = "Low and high thresholds apply to Canny only, and Sobel keeps their values.";
    private const string StopText = "Stop";
    private const string GenerateText = "Generate nails";

    private static ProjectSession Session => ProjectState.Session;

    // True while the page sets its controls from the project, so that their events save nothing. It starts true: the
    // events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // The session handles the controls were last loaded for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    // The seed of compute_nails: the one stored, else drawn once, when the page first needs it (research R12).
    private string? _seed;

    // The black and white threshold of the singular-point placement (edge.black_white_threshold): the value the project
    // holds or the person set; null while neither exists, then the automatic threshold of the picture is computed (ThresholdOfAsync).
    private int? _blackWhite;

    // The control the last refusal of the check named (marked until the next answer), and the number of the last check:
    // an answer that arrives after a newer check is dropped.
    private FrameworkElement? _marked;

    // The number fields of the parameters and their rules (FieldRules): a value out of range is flagged, and Generate nails refuses.
    private readonly FieldGate _gate = new FieldGate();
    private int _checkTicket;

    // The run of Generate nails in progress (null when none). Its cancellation is what the same button requests while it
    // runs. While it runs the editing controls are disabled: the run reads the editor on its worker thread.
    private CancellationTokenSource? _run;

    // The outcome of the last run (the report, the stop text or the refusal), shown in the status text until the next run.
    private string _runText = string.Empty;

    // The refusal of the last save (the backend's message and "It is not saved."), shown in the status text until a save
    // succeeds. It is the only place a refusal of a save is shown: no notice, no dialog.
    private string _saveText = string.Empty;

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    // The 2D supports, the nail layouts and the pictures of the project: what the chosen composition names is looked up here.
    private IReadOnlyList<FrameInfo> _frames = Array.Empty<FrameInfo>();
    private IReadOnlyList<LayoutInfo> _layouts = Array.Empty<LayoutInfo>();
    private IReadOnlyList<ImageItem> _images = Array.Empty<ImageItem>();

    // The options are beside the preview from this page width (px); under it, one under the other.
    private const double TwoColumnsMinWidth = 960;

    public ComputeNailsPage()
    {
        InitializeComponent();
        RegisterFields();
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        Preview.LayoutMode = true;
        Preview.ReadOnly = true;
        // The picture is shown once its composition target is built, which needs the stored geometry's conversion (as the
        // Composition page gives it): without it the preview never shows the picture.
        Preview.StoredOf = (geometry, canvas) => CompositionPage.ToStored(geometry, canvas, Preview.PictureBox);
        Notice.WireAll(this);
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            Refresh();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;

        PlacementIcons.Fill(PlacementIcon0, OutlineIndex);
        PlacementIcons.Fill(PlacementIcon1, EdgesIndex);
        PlacementIcons.Fill(PlacementIcon2, DensityIndex);
        PlacementIcons.Fill(PlacementIcon3, MeshIndex);

        foreach (Control control in EditingControls())
            _helps[control] = AutomationProperties.GetHelpText(control);
        foreach (RadioButton radio in PlacementRadioButtons())
            _helps[radio] = AutomationProperties.GetHelpText(radio);

        // Attached after InitializeComponent: the initial selection must not run the handler before the panels exist.
        PlacementRadios.SelectionChanged += Placement_SelectionChanged;
        UpdatePlacement();

        ApplyState();
    }

    private IEnumerable<Control> EditingControls() => new Control[]
    {
        CompositionBox, PlacementRadios, EdgeDetectorBox, LowThresholdBox, HighThresholdBox,
        DensityMethodBox, DensityBox, MeshBox, GridSpacingBox, MeshContoursCheck, ThresholdBox,
        MotifPatternBox, HatchingAngleBox, HatchingStepBox, TriangulationSpacingBox, PolygonalShapeBox, PolygonalCellSizeBox,
    };

    // The placement radio buttons, in the order of their indexes (OutlineIndex to MotifIndex).
    private RadioButton[] PlacementRadioButtons() => new[] { OutlineRadio, EdgesRadio, DensityRadio, MeshRadio, MotifRadio };

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        if (!IsLoaded)
            return;
        // A new, opened or saved project replaces the handles: the controls are read from it again.
        if (_generation != Session.HandleGeneration || _projectId != Session.ProjectId)
            Refresh();
        else
            ApplyState();
    }

    // ---- the project's items and the saved parameters ----

    // Fills the composition list and the lists the compositions name (the supports, the nail layouts and the pictures) from the
    // project and, when the project changed since the last time, sets the controls from the parameters it holds. The chosen
    // composition is kept when it still exists; a new project starts from the composition its compute_nails names.
    private void Refresh()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        _loading = true;
        try
        {
            uint? compositionId = reload ? JobsEntry.ComputeNailsComposition(Session) : (CompositionBox.SelectedItem as CompositionParams)?.Id;
            ComputeNailsParams? stored = reload ? JobsEntry.ComputeNails(Session) : null;

            IReadOnlyList<CompositionParams> compositions = Array.Empty<CompositionParams>();
            _frames = Array.Empty<FrameInfo>();
            _layouts = Array.Empty<LayoutInfo>();
            _images = Array.Empty<ImageItem>();
            if (Session.HasProject)
            {
                var store = new LayoutStore(Session);
                IReadOnlyList<FrameInfo> all = store.Frames();
                _frames = all.Where(frame => !frame.Is3D).ToList();
                _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
                _images = ImagesPage.Rows();
                compositions = JobsEntry.Compositions(Session);
            }

            CompositionBox.ItemsSource = compositions;
            CompositionBox.SelectedItem = compositions.FirstOrDefault(composition => composition.Id == compositionId);

            // A project that holds no compute_nails object shows the defaults, not the values of the previous project.
            // Its seed is the one stored, if any: a seed is drawn only for a project that holds none.
            if (reload)
            {
                _seed = stored?.Seed;
                _saveText = string.Empty; // the refusal of the last save belongs to the project it was given for
                ShowParameters(stored ?? ComputeNailsParams.Default);
            }
        }
        finally
        {
            _loading = false;
        }
        UpdatePlacement();
        ApplyState();
        _ = UpdatePreviewAsync();
        _ = ShowSummaryAsync();
    }

    // The composition chosen, or null when none is chosen.
    private CompositionParams? Chosen => CompositionBox.SelectedItem as CompositionParams;

    // The support, the nail layout and the picture a composition names, as the project holds them now (null when it no longer
    // holds one of them: MissingOf names it). The layout must be one of the support.
    private FrameInfo? FrameOf(CompositionParams composition) => _frames.FirstOrDefault(frame => frame.Id == composition.Frame);

    private LayoutInfo? LayoutOf(CompositionParams composition) =>
        _layouts.FirstOrDefault(layout => layout.Id == composition.Layout && layout.Frame == composition.Frame);

    // The offset of the layout of a composition: the composition stores none.
    private CompositionPoint OffsetOf(CompositionParams composition) =>
        LayoutOf(composition)?.Offset ?? new CompositionPoint(0, 0);

    private ImageItem? ImageOf(CompositionParams composition) => _images.FirstOrDefault(image => image.Id == composition.Image);

    // What a composition is missing from the project ("support", "nail layout" or "image"), or null when all of it is there.
    private string? MissingOf(CompositionParams composition)
    {
        if (FrameOf(composition) == null)
            return "support";
        if (LayoutOf(composition) == null)
            return "nail layout";
        if (ImageOf(composition) == null)
            return "image";
        return null;
    }

    // The text that says what a composition is missing (the Composition page gives the same case the same wording).
    private static string IncompleteText(string missing) => missing switch
    {
        "support" => "This composition is missing its support. Choose a support on the Composition page to use it.",
        "nail layout" => "This composition is missing its nail layout. Choose a nail layout on the Composition page to use it.",
        _ => "This composition is missing its image. Choose an image on the Composition page to use it.",
    };

    // The large preview: the picture of the chosen composition, its support and the nails of its nail layout.
    private int _previewTicket;

    // The preview is the composition as the Composition tab shows it, read-only (CompositionStage.ShowAsync). The latest call wins.
    private async Task UpdatePreviewAsync()
    {
        int ticket = ++_previewTicket;
        CompositionParams? composition = Chosen;
        await CompositionStage.ShowAsync(Preview, Session, composition == null ? null : FrameOf(composition),
                                         composition == null ? null : LayoutOf(composition),
                                         composition == null ? null : ImageOf(composition), composition,
                                         () => ticket == _previewTicket);
    }

    // The one-line summary of the chosen composition, in the wording of contracts/ui-composition.md:
    // "Test: Circle 200 mm, layout Ring 200, rotated 90°, crop 200 × 120 px." The crop is in pixels of the picture after its
    // rotation, so the picture is read; when it cannot be read the summary leaves the crop out.
    private int _summaryTicket;

    private async Task ShowSummaryAsync()
    {
        int ticket = ++_summaryTicket;
        string text = Chosen is CompositionParams composition ? await SummaryOfAsync(composition) : string.Empty;
        if (ticket != _summaryTicket)
            return;
        CompositionSummaryText.Text = text;
        CompositionSummaryText.Visibility = VisibilityOf(text.Length > 0);
    }

    private async Task<string> SummaryOfAsync(CompositionParams composition)
    {
        FrameInfo? frame = FrameOf(composition);
        LayoutInfo? layout = LayoutOf(composition);
        if (frame == null || layout == null)
            return string.Empty;
        SupportItem? support = SupportStore.Read(Session).FirstOrDefault(item => item.Id == frame.Id);
        string shape = support == null ? frame.Name : support.Spec.Description;
        string rotation = composition.Geometry.Rotation.ToString("0.#", CultureInfo.InvariantCulture);
        string crop = string.Empty;
        try
        {
            DecodedPicture picture = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, Session, composition.Image));
            (int canvasWidth, int canvasHeight) = await ImageOperations.CanvasSizeAsync(picture.Image, 0, composition.Geometry.Rotation);
            int width = (int)Math.Round(composition.Geometry.Crop.Width * canvasWidth);
            int height = (int)Math.Round(composition.Geometry.Crop.Height * canvasHeight);
            crop = ", crop " + width.ToString(CultureInfo.InvariantCulture) + " × " + height.ToString(CultureInfo.InvariantCulture) + " px";
        }
        catch (PictureException)
        {
            crop = string.Empty;
        }
        return composition.Name + ": " + shape + ", layout " + layout.Name + ", rotated " + rotation + "°" + crop + ".";
    }

    // Shows the saved placement and the parameters of the placement.
    private void ShowParameters(ComputeNailsParams stored)
    {
        PlacementIndex = Math.Max(0, Array.IndexOf(Placements, stored.Placement));
        EdgeDetectorBox.SelectedIndex = Math.Max(0, Array.IndexOf(Detectors, stored.Detector));
        LowThresholdBox.Value = stored.LowThreshold;
        HighThresholdBox.Value = stored.HighThreshold;
        DensityMethodBox.SelectedIndex = Math.Max(0, Array.IndexOf(DensityMethods, stored.DensityMethod));
        DensityBox.Value = stored.DensityPercent;
        MeshBox.SelectedIndex = Math.Max(0, Array.IndexOf(MeshMethods, stored.MeshMethod));
        GridSpacingBox.Value = stored.GridSpacingMm;
        MeshContoursCheck.IsChecked = stored.Contours;
        // A file without the threshold leaves the box empty until the automatic one is computed (ApplyState).
        _blackWhite = stored.BlackWhiteThreshold;
        ThresholdBox.Value = stored.BlackWhiteThreshold is int held ? held : double.NaN;
    }

    // The editing controls: disabled with the reason as help text while there is no project or the project is light
    // (read-only), enabled otherwise; and the text that says what is missing to save the parameters.
    private void ApplyState()
    {
        string? blocked = Session.HasProject ? null : NoProjectReason;
        bool running = _run != null;
        foreach (Control control in EditingControls())
        {
            string help = _helps.TryGetValue(control, out string? known) ? known : string.Empty;
            if (blocked != null)
            {
                control.IsEnabled = false;
                AutomationProperties.SetHelpText(control, blocked);
            }
            else if (running)
            {
                // The run holds the editor on its worker thread: no parameter changes until it ends.
                control.IsEnabled = false;
            }
            else
            {
                ReadOnly.Apply(control, Session, help);
            }
        }

        // The placements the picture of the chosen composition allows (GreyReason). A placement that does not apply is greyed,
        // with its reason as help text. A selected one that does not apply becomes outline: the change is saved as any other
        // (Placement_SelectionChanged), so the page holds no other rule for it.
        string? pictureType = PictureTypeOf();
        bool editable = blocked == null && !running && ReadOnly.Reason(Session) == null;
        RadioButton[] radios = PlacementRadioButtons();
        for (int i = 0; i < radios.Length; i++)
        {
            string? reason = GreyReason(i, pictureType);
            radios[i].IsEnabled = editable && reason == null;
            AutomationProperties.SetHelpText(radios[i], reason ?? _helps[radios[i]]);
        }
        if (GreyReason(PlacementIndex, pictureType) != null)
            PlacementIndex = OutlineIndex;
        // The thresholds belong to Canny: with Sobel they are disabled, and keep their values.
        bool canny = EdgeDetectorBox.SelectedIndex == CannyIndex;
        LowThresholdBox.IsEnabled = LowThresholdBox.IsEnabled && canny;
        HighThresholdBox.IsEnabled = HighThresholdBox.IsEnabled && canny;

        // With Sobel the thresholds are disabled: the reason is said beside them (SobelReasonText) and is their help text too.
        bool sobel = PlacementIndex == EdgesIndex && !canny;
        SobelReasonText.Visibility = VisibilityOf(sobel);
        if (sobel && blocked == null && ReadOnly.Reason(Session) == null)
        {
            AutomationProperties.SetHelpText(LowThresholdBox, SobelReason);
            AutomationProperties.SetHelpText(HighThresholdBox, SobelReason);
        }

        // The black and white threshold is shown for a photograph only (spec 008, FR-011). The singular-point placement saves
        // it for every picture, so the automatic one is computed when none is held yet.
        bool edges = PlacementIndex == EdgesIndex;
        ThresholdBox.Visibility = VisibilityOf(edges && IsPhotograph());
        if (edges && _blackWhite == null && Chosen is CompositionParams chosen && MissingOf(chosen) == null)
            _ = ThresholdOfAsync(chosen);

        ShowStatus();
        ShowSeed();
        CheckPlacement();
    }

    // The status text: the outcome of the last run first, then the refusal of the last save, then why the parameters cannot
    // be saved yet (if they cannot).
    private void ShowStatus()
    {
        string? blocked = Session.HasProject ? null : NoProjectReason;
        var reasons = new List<string>();
        if (blocked != null)
        {
            reasons.Add(blocked);
        }
        else
        {
            if (CompositionBox.Items.Count == 0)
                reasons.Add("The project has no composition yet. Create one on the Composition page.");
            else if (Chosen is not CompositionParams composition)
                reasons.Add("Choose a composition to compute its nails.");
            else if (MissingOf(composition) is string missing)
                reasons.Add(IncompleteText(missing));
            if (ReadOnly.Reason(Session) is string reason)
                reasons.Add(reason);
        }
        var lines = new List<string>();
        if (_saveText.Length > 0)
            lines.Add(_saveText);
        lines.AddRange(reasons);
        StatusText.Text = string.Join(" ", lines);
        StatusText.Visibility = lines.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    // The seed of compute_nails, the value the first save writes to compute.json (JobsEntry.NewSeed, drawn once). A project
    // that holds none gets one drawn here, the one CurrentParameters keeps, so the text is the value written. A read-only
    // project writes nothing: it shows only the seed it holds. Collapsed while there is no project.
    private void ShowSeed()
    {
        if (!Session.HasProject || (_seed == null && Session.IsReadOnly))
        {
            SeedText.Visibility = Visibility.Collapsed;
            return;
        }
        _seed ??= JobsEntry.NewSeed();
        SeedText.Text = "Seed: " + _seed;
        SeedText.Visibility = Visibility.Visible;
    }

    // ---- the controls ----

    // The chosen composition is the input of the nails: its support, nail layout and image follow it. Its choice is saved with
    // the parameters (SaveParametersAsync stores nothing for an incomplete composition).
    private void Composition_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        ApplyState();
        Save();
        _ = UpdatePreviewAsync();
        _ = ShowSummaryAsync();
    }

    private void Parameter_Changed(object sender, SelectionChangedEventArgs e)
    {
        // A choice of motif pattern shows the parameters of that pattern only (not while the XAML is parsed: the panels are not assigned yet).
        if (!_loading && ReferenceEquals(sender, MotifPatternBox))
            UpdatePlacement();
        ParameterChanged();
    }

    private void Contours_Changed(object sender, RoutedEventArgs e)
    {
        ParameterChanged();
    }

    private void Number_Changed(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ParameterChanged();
    }

    // The black and white threshold is saved as it is typed or stepped. A value the page set itself (the stored or the
    // automatic one) is not a change.
    private void ThresholdBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading || double.IsNaN(args.NewValue))
            return;
        int value = ToBackendInt(args.NewValue);
        if (value == _blackWhite)
            return;
        _blackWhite = value;
        ParameterChanged();
    }

    // A choice of placement: its parameters are shown, then the parameters are saved.
    private void Placement_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePlacement();
        ParameterChanged();
    }

    // Any change of a parameter: the state of Generate nails is checked again, then the parameters are saved. The events
    // raised while the XAML is parsed (the first selection of a combo box that has items) are not changes: they stop here,
    // because ApplyState reads every control, and the later ones are not assigned yet.
    private void ParameterChanged()
    {
        if (_loading)
            return;
        ApplyState();
        Save();
        _ = UpdatePreviewAsync();
    }

    // Shows the parameters of the chosen placement only. The zones are not chosen: each placement uses the zones of its
    // type (spec 008, FR-012).
    // The placement chosen, as its index (OutlineIndex to MotifIndex). Outline when no radio button is selected.
    private int PlacementIndex
    {
        get => PlacementRadios.SelectedIndex >= 0 ? PlacementRadios.SelectedIndex : OutlineIndex;
        set => PlacementRadios.SelectedIndex = value;
    }

    private void UpdatePlacement()
    {
        int placement = PlacementIndex;
        EdgesPanel.Visibility = VisibilityOf(placement == EdgesIndex);
        DensityPanel.Visibility = VisibilityOf(placement == DensityIndex);
        MeshPanel.Visibility = VisibilityOf(placement == MeshIndex);
        MotifPanel.Visibility = VisibilityOf(placement == MotifIndex);
        // Only the parameters of the chosen pattern are shown (data-model.md, section 2).
        int pattern = Math.Clamp(MotifPatternBox.SelectedIndex, 0, MotifPatterns.Length - 1);
        HatchingPanel.Visibility = VisibilityOf(pattern == HatchingIndex);
        TriangulationPanel.Visibility = VisibilityOf(pattern == TriangulationIndex);
        PolygonalPanel.Visibility = VisibilityOf(pattern == PolygonalIndex);
        // The motif is not a member of compute.json (its schema is closed): the text says what is saved.
        NotSavedText.Text = placement == MotifIndex ? MotifNotSavedText
                                                    : "Saved in the project: the composition, the placement and its parameters.";
    }

    // The picture type of the chosen composition's picture (its saved type), or null when there is no picture to read: no
    // project, no composition, or a composition that lacks its support, its layout or its picture (MissingOf).
    private string? PictureTypeOf()
    {
        if (!Session.HasProject || Chosen is not CompositionParams composition || MissingOf(composition) != null)
            return null;
        return JobsEntry.ImageType(Session, composition.Image);
    }

    // The reason a placement is greyed for a picture of the given type (null: the picture type is not known, that is no
    // picture), or null when the placement applies. The rule is in this one place: outline applies to any picture and to
    // none. Edge, mesh and motif need solid shapes (the motif refuses a photograph with not_solid_shapes), density needs a photograph, and without a picture only outline applies.
    // Core does not refuse the other combinations yet (a file may hold one): the page is the only place that greys them.
    private static string? GreyReason(int placement, string? pictureType)
    {
        switch (placement)
        {
            case EdgesIndex:
            case MeshIndex:
            case MotifIndex:
                if (pictureType == SolidShapesType)
                    return null;
                return pictureType == null ? NoPictureReason : SolidOnlyReason;
            case DensityIndex:
                if (pictureType == PhotographType)
                    return null;
                return pictureType == null ? NoPictureReason : PhotographOnlyReason;
            default:
                return null;
        }
    }

    // True when the chosen composition's picture is a photograph (its saved type).
    private bool IsPhotograph() =>
        Session.HasProject && Chosen is CompositionParams composition &&
        JobsEntry.ImageType(Session, composition.Image) == PhotographType;

    private static Visibility VisibilityOf(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }

    // ---- saving ----

    // The integer the backend receives for a number typed by the user (the thresholds and the count). The number is
    // rounded as before; a value that is not finite, or that is outside the int range once rounded, becomes -1. The
    // backend refuses -1 with its own range message (every integer field the page sends has a range check), so nothing
    // is clamped or wrapped.
    private static int ToBackendInt(double value)
    {
        double rounded = Math.Round(value);
        if (!double.IsFinite(rounded) || rounded < int.MinValue || rounded > int.MaxValue)
            return -1;
        return (int)rounded;
    }

    // The parameters as the controls hold them now. The page holds no rule: the backend checks them (the save, and
    // loomora_placement_validate). The seed is drawn once, the first time it is needed.
    // The nails of a run replace those of the chosen layout: its name is the computed name, and the number of nails it
    // allows (its "Maximum number of nails", set on the Nail layouts page) is the count. A layout that has no maximum asks for as
    // many nails as it holds, or the default of 200 when it holds fewer than the least a run can place. The support, the
    // layout and the image are those of the composition (FR-022).
    private async Task<ComputeNailsParams> CurrentParametersAsync(CompositionParams composition, LayoutInfo layout)
    {
        string layoutName = layout.Name.Length > 0 ? layout.Name : "Computed nails";
        int max = new LayoutStore(Session).ParamsOf(layout.Id).MaxNails;
        int count = max > 0 ? max : layout.NailCount >= 5 && layout.NailCount <= 100000 ? (int)layout.NailCount : DefaultNailCount;
        // The threshold is saved with the singular-point placement, whatever the picture (the value of the others is kept).
        int? threshold = PlacementIndex == EdgesIndex ? await ThresholdOfAsync(composition) : _blackWhite;
        return new ComputeNailsParams(
            composition.Frame, composition.Layout, composition.Image,
            Placements[Math.Clamp(PlacementIndex, 0, Placements.Length - 1)],
            Detectors[Math.Clamp(EdgeDetectorBox.SelectedIndex, 0, Detectors.Length - 1)],
            double.IsNaN(LowThresholdBox.Value) ? 50 : ToBackendInt(LowThresholdBox.Value),
            double.IsNaN(HighThresholdBox.Value) ? 150 : ToBackendInt(HighThresholdBox.Value),
            threshold,
            DensityMethods[Math.Clamp(DensityMethodBox.SelectedIndex, 0, DensityMethods.Length - 1)],
            double.IsNaN(DensityBox.Value) ? 50 : DensityBox.Value,
            MeshMethods[Math.Clamp(MeshBox.SelectedIndex, 0, MeshMethods.Length - 1)],
            double.IsNaN(GridSpacingBox.Value) ? 10 : GridSpacingBox.Value,
            MeshContoursCheck.IsChecked != false,
            layoutName, count, _seed ??= JobsEntry.NewSeed());
    }

    // The black and white threshold the placement saves (edge.black_white_threshold): the value the person set or the project
    // holds, else the automatic threshold of the chosen picture, which is then kept and shown in the box. When the picture
    // gives none, FallbackThreshold is used and not kept.
    private async Task<int> ThresholdOfAsync(CompositionParams composition)
    {
        if (_blackWhite is int held)
            return held;
        int generation = _generation;
        int? automatic = await AutomaticThresholdAsync(composition);
        // The person may have set a value while the picture was read: that value is the one kept.
        if (_blackWhite is int meanwhile)
            return meanwhile;
        if (automatic is not int value)
            return FallbackThreshold;
        // A project opened or saved meanwhile (Refresh) has its own value: this one is not kept for it.
        if (generation != _generation)
            return value;
        _blackWhite = value;
        ThresholdBox.Value = value;
        return value;
    }

    // The automatic threshold of a picture: the Otsu value of its adjusted luminance, computed by the core
    // (loomora_placement_default_threshold). The picture is the one of the run (ImageEditPipeline.LuminanceAsync: a transparent
    // pixel is white), given as RGBA with full opacity. Null when the picture cannot be read.
    private static async Task<int?> AutomaticThresholdAsync(CompositionParams composition)
    {
        PlacementPicture? picture = await ImageEditPipeline.LuminanceAsync(Session, composition);
        if (picture is null)
            return null;
        int width = picture.Width;
        int height = picture.Height;
        byte[] rgba = new byte[width * height * 4];
        for (int i = 0; i < width * height; i++)
        {
            byte grey = picture.Luminance[i];
            rgba[4 * i] = grey;
            rgba[4 * i + 1] = grey;
            rgba[4 * i + 2] = grey;
            rgba[4 * i + 3] = 255;
        }
        uint value = await Task.Run(() => DefaultThresholdOf(rgba, width, height));
        return (int)Math.Min(value, 255u);
    }

    private static unsafe uint DefaultThresholdOf(byte[] rgba, int width, int height)
    {
        fixed (byte* pixels = rgba)
            return Native.PlacementDefaultThreshold(pixels, width, height);
    }

    private async void Save()
    {
        await SaveParametersAsync();
    }

    // Writes the parameters to the project (compute_nails, through the editor). True when they are stored; false when
    // nothing could be written (a read-only project) or the backend refused them, in which case the reason is shown.
    private async Task<bool> SaveParametersAsync()
    {
        // The motif is not a placement of compute_nails (ADR 0025): nothing is stored while it is chosen, and the stored placement is kept.
        if (_loading || !Session.HasProject || Session.IsReadOnly || PlacementIndex == MotifIndex)
            return false;
        if (Chosen is not CompositionParams composition || composition.Id is not uint id || MissingOf(composition) != null ||
            LayoutOf(composition) is not LayoutInfo layout)
            return false;

        // The composition's image is always there (MissingOf): the picture is the one of the composition. Whether the placement
        // needs one is the backend's rule: a save it refuses names the field, and nothing is stored.
        ComputeNailsParams parameters = await CurrentParametersAsync(composition, layout);

        (SessionResult result, string? refused) = await StoreAsync(parameters, id);
        if (result.Succeeded || result.Cancelled)
        {
            ShowSaveText(string.Empty);
            return result.Succeeded;
        }
        // The backend refused the value and named its field: nothing is saved. Its message goes to the status text only.
        ShowSaveText((refused ?? result.Reason) + " It is not saved.");
        return false;
    }

    // Writes the composition chosen and the parameters of the placement. The composition copies its support, layout and image
    // into compute_nails (JobsEntry, when the composition is set), so the composition is set after the object exists and
    // before the parameters are written; when there is no object yet, the parameters create it first (the composition member
    // is then added to it). The first refusal is the result.
    private static async Task<(SessionResult Result, string? Refused)> StoreAsync(ComputeNailsParams parameters, uint composition)
    {
        if (JobsEntry.ComputeNails(Session) != null)
        {
            (SessionResult chosen, string? refusedChoice) = await JobsEntry.SetComputeNailsCompositionAsync(Session, composition);
            if (!chosen.Succeeded && !chosen.Cancelled)
                return (chosen, refusedChoice);
            return await JobsEntry.SetComputeNailsAsync(Session, parameters);
        }
        (SessionResult stored, string? refusedStore) = await JobsEntry.SetComputeNailsAsync(Session, parameters);
        if (!stored.Succeeded)
            return (stored, refusedStore);
        return await JobsEntry.SetComputeNailsCompositionAsync(Session, composition);
    }

    // Shows the refusal of the last save in the status text (an empty text removes it).
    private void ShowSaveText(string text)
    {
        _saveText = text;
        ShowStatus();
    }

    // ---- Generate nails ----

    // Asks the backend whether the run can start (loomora_placement_validate: the parameters, the name, the outline, the
    // exclusions and the raster, with the minimum distance and the nail diameter of the chosen layout). Generate nails is
    // enabled on 0; otherwise its message is shown beside it and the control named by the field is marked. A light project
    // cannot create a layout: Generate nails stays disabled there, with the reason of the project.
    private async void CheckPlacement()
    {
        // While a run holds the editor, or another operation does, the check is not asked: the state is asked again when
        // the run or the operation ends (the project's change event).
        if (_run != null || Session.IsBusy)
            return;
        int ticket = ++_checkTicket;
        if (!Session.HasProject)
        {
            ShowCheck(false, NoProjectReason, string.Empty);
            return;
        }
        // Generate nails stays disabled, with the reason, while no composition is chosen or the chosen one is incomplete (FR-024).
        if (Chosen is not CompositionParams composition)
        {
            ShowCheck(false, "Choose a composition to compute its nails.", string.Empty);
            return;
        }
        if (MissingOf(composition) is string missing)
        {
            ShowCheck(false, IncompleteText(missing), string.Empty);
            return;
        }
        if (FrameOf(composition) is not FrameInfo frame || LayoutOf(composition) is not LayoutInfo layout)
        {
            ShowCheck(false, string.Empty, string.Empty);
            return;
        }
        if (ReadOnly.Reason(Session) is string readOnly)
        {
            ShowCheck(false, readOnly, string.Empty);
            return;
        }
        if (_gate.Check() is string field)
        {
            ShowCheck(false, field + ".", string.Empty);
            return;
        }
        if (PlacementIndex == MotifIndex)
        {
            await CheckMotifAsync(composition, frame, layout, ticket);
            return;
        }
        ComputeNailsParams parameters = await CurrentParametersAsync(composition, layout);
        LayoutParams nailParams = await new LayoutStore(Session).ParamsOfAsync(layout.Id);
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (ticket != _checkTicket || _run != null)
            return;
        if (!ensured.Succeeded)
        {
            ShowCheck(false, ensured.Reason, string.Empty);
            return;
        }
        // The input of the run, built the same way: the box and the outline of the support, its exclusions, the offset of the
        // composition and the picture of the run (PictureOfAsync).
        PlacementPicture? picture = await PictureOfAsync(composition, parameters);
        if (ticket != _checkTicket || _run != null)
            return;
        string json = PlacementBackend.WithOffset(JobsEntry.PlacementJson(parameters, nailParams, hasPicture: true), OffsetOf(composition));
        PlacementRequest request = RequestOf(frame, parameters, nailParams, json, picture, OffsetOf(composition));
        PlacementAnswer answer = PlacementBackend.Validate(Session.EditorHandle, request);
        ShowCheck(answer.Passed, answer.Message, answer.Field);
    }

    // The geometry of a run. Nails evenly spaced around the outline follow the contour of the shape of the nail layout (its zone), so the
    // nails are on it; the placements that read the picture keep the outline of the support, which the picture is mapped to,
    // and the backend drops the nails that fall outside the zone. The backend moves the outline and the exclusions by minus the
    // composition offset (D7), so the zone, which belongs to the layout and moves with it, is given at its place on the support:
    // plus the offset.
    private static PlacementRequest RequestOf(FrameInfo frame, ComputeNailsParams parameters, LayoutParams nailParams,
                                              string json, PlacementPicture? picture, CompositionPoint offset)
    {
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        double[] outline = frame.Outline;
        IReadOnlyList<double[]> exclusions = PlacementGeometry.ExclusionsOf(frame.Json);
        if (parameters.Placement == JobsEntry.PlacementOutline && nailParams.ZoneJson != null &&
            SupportStore.ShapeFromParamsJson(nailParams.ZoneJson, out double[]? polyline) is ShapeSpec spec &&
            SupportStore.Resolve(spec, polyline, out _) is double[] zone && zone.Length >= 6)
        {
            var box = SupportPoints.Bounds(zone);
            outline = MovedBy(zone, offset);
            width = box.Width;
            height = box.Height;
            exclusions = Array.Empty<double[]>();
        }
        return new PlacementRequest(json, width, height, outline, exclusions, picture);
    }

    // The flat x, y pairs of a polygon moved by an offset (millimetres).
    private static double[] MovedBy(double[] polygon, CompositionPoint offset)
    {
        var moved = new double[polygon.Length];
        for (int i = 0; i < polygon.Length; i++)
            moved[i] = polygon[i] + (i % 2 == 0 ? offset.X : offset.Y);
        return moved;
    }

    // The picture of a run: the picture of the composition as 8-bit luminance (ImageEditPipeline.LuminanceAsync, built by the
    // shared builder: the geometry and the adjustments of the composition), for the placements that read one (edge, density,
    // mesh). The outline placement reads none, so it gets none (NULL).
    private static async Task<PlacementPicture?> PictureOfAsync(CompositionParams composition, ComputeNailsParams parameters)
    {
        if (parameters.Placement == JobsEntry.PlacementOutline)
            return null;
        return await ImageEditPipeline.LuminanceAsync(Session, composition);
    }

    // Shows an answer of the check: Generate nails enabled or not, its message beside it, and the control named by
    // `field` marked (the mark of the previous answer is removed).
    private void ShowCheck(bool passed, string message, string field)
    {
        GenerateButton.IsEnabled = passed;
        // As the other disabled controls, the reason is also the help text of the button (assistive technology).
        AutomationProperties.SetHelpText(GenerateButton, message);
        GenerateReasonText.Text = message;
        GenerateReasonText.Visibility = message.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
        // The answer of the motif is shown by the motif check, after this call.
        ShowMotifAnswer(null);
        Mark(field);
    }

    // Marks the control named by a refused field of compute_nails (the mark of the previous one is removed); "" removes it.
    private void Mark(string field)
    {
        if (_marked != null)
            SetMark(_marked, null);
        _marked = FieldControl(field);
        if (_marked != null && Application.Current.Resources.TryGetValue("SystemFillColorCriticalBrush", out object? brush)
            && brush is Microsoft.UI.Xaml.Media.Brush critical)
            SetMark(_marked, critical);
    }

    // The outline of a marked control: a number field's frame takes the brush; another control takes it with a 2 px outline.
    private static void SetMark(FrameworkElement element, Microsoft.UI.Xaml.Media.Brush? brush)
    {
        if (element is Border frame)
        {
            frame.BorderBrush = brush;
            return;
        }
        if (element is not Control control)
            return;
        if (brush == null)
        {
            control.ClearValue(Control.BorderBrushProperty);
            control.ClearValue(Control.BorderThicknessProperty);
            return;
        }
        control.BorderBrush = brush;
        control.BorderThickness = new Thickness(2);
    }

    // The control of a member of compute_nails (its JSON name, as the check names it), or null when no control shows it. The
    // support, the nail layout and the image are the composition's: a refusal of them is marked on the composition.
    private FrameworkElement? FieldControl(string field) => field switch
    {
        "frame" or "layout" or "image" or "composition" or "composition_offset_mm" => CompositionBox,
        "min_distance_mm" or "nail_diameter_mm" or "max_nails" or "shape" or "count" or "computed_name" => CompositionBox,
        string zone when zone.StartsWith("shape.", StringComparison.Ordinal) => CompositionBox,
        "placement" => PlacementRadios,
        "edge.detector" => EdgeDetectorBox,
        "edge.low_threshold" => LowThresholdFrame,
        "edge.high_threshold" => HighThresholdFrame,
        "edge.black_white_threshold" => ThresholdFrame,
        "density.method" => DensityMethodBox,
        "density.percent" => DensityFrame,
        "mesh.method" => MeshBox,
        "mesh.grid_spacing_mm" => GridSpacingFrame,
        "mesh.contours" => MeshContoursCheck,
        _ => MotifFieldControl(field),
    };

    // The control of a member of the motif (contracts/motif-layout.md), named with or without the "motif." prefix, or null.
    private FrameworkElement? MotifFieldControl(string field)
    {
        string member = field.StartsWith("motif.", StringComparison.Ordinal) ? field.Substring("motif.".Length) : field;
        return member switch
        {
            "pattern" => MotifPatternBox,
            "hatching.angle_deg" => HatchingAngleFrame,
            "hatching.step_mm" => HatchingStepFrame,
            "triangulation.spacing_mm" => TriangulationSpacingFrame,
            "polygonal_patterns.shape" => PolygonalShapeBox,
            "polygonal_patterns.cell_size_mm" => PolygonalCellSizeFrame,
            _ => null,
        };
    }

    // The number fields and their rules. A field of a placement or a pattern that is not chosen is not checked, as it is not sent.
    private void RegisterFields()
    {
        _gate.Add(LowThresholdBox, LowThresholdFrame, FieldRules.LowThreshold.Problem, CannyThresholdsShown);
        _gate.Add(HighThresholdBox, HighThresholdFrame,
                  value => FieldRules.HighThresholdProblem(value, LowThresholdBox.Value), CannyThresholdsShown);
        _gate.Add(ThresholdBox, ThresholdFrame, FieldRules.BlackWhiteThreshold.Problem);
        _gate.Add(DensityBox, DensityFrame, FieldRules.Density.Problem, () => DensityPanel.Visibility == Visibility.Visible);
        _gate.Add(GridSpacingBox, GridSpacingFrame, FieldRules.GridSpacing.Problem, () => MeshPanel.Visibility == Visibility.Visible);
        _gate.Add(HatchingAngleBox, HatchingAngleFrame, FieldRules.HatchingAngle("Angle (degrees)").Problem, () => MotifShown(HatchingPanel));
        _gate.Add(HatchingStepBox, HatchingStepFrame, FieldRules.HatchingStep("Step (mm)").Problem, () => MotifShown(HatchingPanel));
        _gate.Add(TriangulationSpacingBox, TriangulationSpacingFrame, FieldRules.TriangulationSpacing.Problem,
                  () => MotifShown(TriangulationPanel));
        _gate.Add(PolygonalCellSizeBox, PolygonalCellSizeFrame, FieldRules.CellSize("Cell size (mm)").Problem,
                  () => MotifShown(PolygonalPanel));
    }

    // The thresholds are used by the Canny detector only (the others do not read them).
    private bool CannyThresholdsShown() => EdgesPanel.Visibility == Visibility.Visible && EdgeDetectorBox.SelectedIndex == CannyIndex;

    private bool MotifShown(FrameworkElement pattern) => MotifPanel.Visibility == Visibility.Visible && pattern.Visibility == Visibility.Visible;

    // ---- Generate nails: the run (contracts/ui-generate-nails.md, "Running") ----

    // The one button starts the run and, while it runs, stops it.
    private async void GenerateButton_Click(object sender, RoutedEventArgs e)
    {
        if (_run != null)
        {
            _run.Cancel();
            return;
        }
        await GenerateAsync();
    }

    // Writes the parameters to the editor (never the project to a file), builds the placement input from the controls, the
    // support and the layout, runs it on a worker thread, then writes the layout or shows why none was written. The page
    // holds no rule: the backend refuses what it refuses (its field is shown, and its check gives the message).
    private async Task GenerateAsync()
    {
        if (_run != null || !Session.HasProject || Session.IsReadOnly)
            return;
        if (Chosen is not CompositionParams composition || MissingOf(composition) != null ||
            FrameOf(composition) is not FrameInfo frame || LayoutOf(composition) is not LayoutInfo layout)
            return;
        if (PlacementIndex == MotifIndex)
        {
            await GenerateMotifAsync(composition, frame, layout);
            return;
        }

        // The run is marked before its first await, so that a second press cannot start another one.
        using var source = new CancellationTokenSource();
        _run = source;
        ShowRunning(true);
        try
        {
            // The parameters are written to the project before each run (decision D9). The composition has its picture, so the
            // placement input always carries one (the backend refuses the placements that read it when it cannot read it).
            if (!await SaveParametersAsync())
                return;
            ComputeNailsParams parameters = await CurrentParametersAsync(composition, layout);
            LayoutParams nailParams = await new LayoutStore(Session).ParamsOfAsync(layout.Id);
            string json = PlacementBackend.WithOffset(JobsEntry.PlacementJson(parameters, nailParams, hasPicture: true), OffsetOf(composition));
            PlacementPicture? picture = await PictureOfAsync(composition, parameters);
            PlacementRequest request = RequestOf(frame, parameters, nailParams, json, picture, OffsetOf(composition));

            PlacementRunOutcome outcome = await Session.RunPlacementAsync(request, ShowRunProgress, source.Token);
            if (outcome.Succeeded)
            {
                await UpdateLayoutAsync(layout, parameters, nailParams, outcome);
            }
            else if (outcome.Code == Native.ErrCancelled)
            {
                ShowRunText("Stopped. No nails were created.");
            }
            else if (outcome.Code == Native.ErrInvalidItem)
            {
                // The backend named the refused member. Its check of the same parameters gives the message.
                PlacementAnswer answer = PlacementBackend.Check(Session.EditorHandle, json, hasPicture: true);
                ShowRunText(answer.Passed
                    ? "No nails were created: the computation refused \"" + outcome.Field + "\"."
                    : answer.Message);
                Mark(outcome.Field);
            }
            else
            {
                ShowRunText(outcome.Reason.Length > 0 ? outcome.Reason : ProjectSession.CodeText(outcome.Code));
            }
        }
        finally
        {
            _run = null;
            ShowRunning(false);
        }
    }

    // Replaces the nails of the chosen layout with the nails the run computed (LayoutStore.SaveAsync): its parameters, its
    // zone and its maximum are kept, and results computed from it ask first (the dependents dialog). Then the report of
    // the run is shown (FR-015).
    private async Task UpdateLayoutAsync(LayoutInfo layout, ComputeNailsParams parameters, LayoutParams nailParams,
                                         PlacementRunOutcome outcome)
    {
        using NailSet nails = outcome.Nails!;
        if (nails.Count == 0)
        {
            // A run that places nothing leaves the layout as it is: the report says why.
            ShowRunText(outcome.Report!.Text(parameters.ComputedName));
            return;
        }
        nails.MarkReplaced(layout.NailCount > 0);
        // The nails of another placement are not those of a motif: the motif the layout held is removed with them.
        SessionResult updated = await new LayoutStore(Session).SaveAsync(XamlRoot, new LayoutEdit(layout, layout.Frame,
            layout.Name, nails, nailParams.MinDistanceMm, nailParams.NailDiameterMm, nailParams.MaxNails,
            nailParams.ZoneJson, ClearsMotif: true));
        if (!updated.Succeeded)
        {
            ShowRunText(updated.Cancelled ? "Cancelled. The nails of the layout were not changed."
                                          : (updated.Reason + " " + updated.Unchanged).Trim());
            return;
        }
        LayoutDrawing.Forget(layout.Id);
        ReloadLayouts();
        ShowRunText(outcome.Report!.Text(parameters.ComputedName));
        _ = UpdatePreviewAsync();
    }

    // The state of the page during a run: the button reads Stop, the progress shows, the editing controls are disabled.
    // When the run ends, the check decides the button again.
    private void ShowRunning(bool running)
    {
        GenerateButton.Content = running ? StopText : GenerateText;
        AutomationProperties.SetName(GenerateButton, running ? StopText : GenerateText);
        GenerateButton.IsEnabled = running;
        RunPanel.Visibility = VisibilityOf(running);
        RunProgress.Value = 0;
        RunProgressText.Text = string.Empty;
        if (running)
            ShowRunText(string.Empty);
        ApplyState();
    }

    // The progress of the run: done of requested (the session posts it on the UI context).
    private void ShowRunProgress(ulong done, ulong total)
    {
        if (_run == null)
            return;
        RunProgress.Maximum = Math.Max(1, (double)total);
        RunProgress.Value = done;
        RunProgressText.Text = done.ToString(CultureInfo.InvariantCulture) + " of " +
                               total.ToString(CultureInfo.InvariantCulture) + " nails placed";
    }

    // The outcome of the last run: the report, the stop text or the refusal. It is shown beside the Generate nails button
    // (nails.run-result-text), where the person looked when pressing it.
    private void ShowRunText(string text)
    {
        _runText = text;
        RunResultText.Text = text;
        RunResultText.Visibility = text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    // Reads the nail layouts of the project again, so that the nails the run stored are the ones the composition shows.
    private void ReloadLayouts()
    {
        var store = new LayoutStore(Session);
        IReadOnlyList<FrameInfo> all = store.Frames();
        _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
    }

    // ---- the Motif placement (spec 010, contracts/motif-layout.md) ----

    // The motif the controls hold now, as the object of the layout member `motif` (section 1): the pattern, and the object named
    // after it with every member written out. A box with no number sends the default of data-model.md, section 2. The page holds no
    // range: the backend refuses a value outside it.
    private JsonObject MotifObject()
    {
        int pattern = Math.Clamp(MotifPatternBox.SelectedIndex, 0, MotifPatterns.Length - 1);
        var members = new JsonObject();
        switch (pattern)
        {
            case HatchingIndex:
                members["angle_deg"] = ValueOr(HatchingAngleBox, DefaultAngleDeg);
                members["step_mm"] = ValueOr(HatchingStepBox, DefaultStepMm);
                break;
            case TriangulationIndex:
                members["spacing_mm"] = ValueOr(TriangulationSpacingBox, DefaultSpacingMm);
                break;
            default:
                members["shape"] = MotifShapes[Math.Clamp(PolygonalShapeBox.SelectedIndex, 0, MotifShapes.Length - 1)];
                members["cell_size_mm"] = ValueOr(PolygonalCellSizeBox, DefaultCellSizeMm);
                break;
        }
        return new JsonObject { ["pattern"] = MotifPatterns[pattern], [MotifPatterns[pattern]] = members };
    }

    private static double ValueOr(NumberBox box, double fallback) => double.IsNaN(box.Value) ? fallback : box.Value;

    // The request of the method `motif` (section 2): the method, the motif, the minimum distance and the nail diameter of the layout, with the offset
    // of the composition as the other placements carry it. The picture type is added when it is known, so that a photograph is
    // refused with not_solid_shapes. The spool string diameter is not known here: V1 is checked at the run.
    private PlacementRequest MotifRequest(CompositionParams composition, FrameInfo frame, LayoutParams nailParams,
                                          PlacementPicture? picture, JsonObject motif)
    {
        var json = new JsonObject
        {
            ["method"] = "motif",
            ["motif"] = motif,
            ["min_distance_mm"] = nailParams.MinDistanceMm,
            ["nail_diameter_mm"] = nailParams.NailDiameterMm,
        };
        if (picture?.Type is string type)
            json["picture_type"] = type;
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        return new PlacementRequest(PlacementBackend.WithOffset(json.ToJsonString(), OffsetOf(composition)), width, height,
                                    frame.Outline, PlacementGeometry.ExclusionsOf(frame.Json), picture);
    }

    // Asks the backend the motif (the object MotifObject read from the controls), on a worker thread. keepNails: the nails of an ok answer are returned (the caller
    // disposes them), and the check before a run discards them. Nothing is written to the project here.
    private async Task<MotifAnswer> AskMotifAsync(CompositionParams composition, FrameInfo frame, LayoutParams nailParams,
                                                  bool keepNails, JsonObject motif)
    {
        PlacementPicture? picture = await ImageEditPipeline.LuminanceAsync(Session, composition);
        PlacementRequest request = MotifRequest(composition, frame, nailParams, picture, motif);
        nint editor = Session.EditorHandle;
        return await Task.Run(() => MotifBackend.Ask(editor, request, keepNails));
    }

    // The check before any run (FR-020): the backend answers the motif of the controls. Generate nails is enabled when it is ok.
    // Otherwise its reason and the number of strings it would refuse are shown under the Motif controls, and nothing is added to the
    // layout. The answer of an older check than the last one is dropped.
    private async Task CheckMotifAsync(CompositionParams composition, FrameInfo frame, LayoutInfo layout, int ticket)
    {
        LayoutParams nailParams = await new LayoutStore(Session).ParamsOfAsync(layout.Id);
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (ticket != _checkTicket || _run != null)
            return;
        if (!ensured.Succeeded)
        {
            ShowCheck(false, ensured.Reason, string.Empty);
            return;
        }
        MotifAnswer answer = await AskMotifAsync(composition, frame, nailParams, keepNails: false, MotifObject());
        if (ticket != _checkTicket || _run != null)
            return;
        ShowCheck(answer.Ok, answer.Ok ? string.Empty : MotifRefusedPointer, answer.Ok ? string.Empty : answer.Field);
        ShowMotifAnswer(answer);
    }

    // Shows the answer of the backend under the Motif controls: the reason it refuses the motif with, as the backend gave it, then
    // the number of strings it would refuse (refused_strings). For an ok answer it shows the nails the motif gives, the hatching parts
    // left out and the number of strings it would refuse. Null removes both texts.
    private void ShowMotifAnswer(MotifAnswer? answer)
    {
        string refusal = string.Empty;
        string result = string.Empty;
        if (answer != null && !answer.Ok)
        {
            refusal = answer.RefusedStrings >= 0 ? answer.Reason + "\n" + RefusedStringsText(answer.RefusedStrings) : answer.Reason;
        }
        else if (answer != null)
        {
            result = answer.NailCount.ToString(CultureInfo.InvariantCulture) + (answer.NailCount == 1 ? " nail" : " nails") +
                     " for this motif.";
            if (answer.DroppedLines > 0)
                result += " " + answer.DroppedLines.ToString(CultureInfo.InvariantCulture) + (answer.DroppedLines == 1
                    ? " hatching line is shorter than the minimum distance and is left out."
                    : " hatching lines are shorter than the minimum distance and are left out.");
            if (answer.RefusedStrings >= 0)
                result += " " + RefusedStringsText(answer.RefusedStrings);
        }
        MotifRefusalText.Text = refusal;
        MotifRefusalText.Visibility = VisibilityOf(refusal.Length > 0);
        MotifResultText.Text = result;
        MotifResultText.Visibility = VisibilityOf(result.Length > 0);
    }

    private static string RefusedStringsText(long count) => count == 0 ? "No string would be refused."
        : count == 1 ? "1 string would be refused." : count.ToString(CultureInfo.InvariantCulture) + " strings would be refused.";

    // Generate nails for a motif: the backend places the nails of the motif, and they replace those of the chosen layout (as the other
    // placements do). A refused motif adds nothing: the layout keeps its nails, and the reason stays under the Motif controls.
    private async Task GenerateMotifAsync(CompositionParams composition, FrameInfo frame, LayoutInfo layout)
    {
        // The run is marked before the first await, so that a second press cannot start another one. The motif run has no progress
        // and no stop: the button is disabled meanwhile.
        using var source = new CancellationTokenSource();
        _run = source;
        GenerateButton.IsEnabled = false;
        ShowRunText(string.Empty);
        ApplyState();
        try
        {
            LayoutParams nailParams = await new LayoutStore(Session).ParamsOfAsync(layout.Id);
            // The motif is read from the controls once: the backend checks it and, when it is ok, it is the one that is stored.
            JsonObject motif = MotifObject();
            MotifAnswer answer = await AskMotifAsync(composition, frame, nailParams, keepNails: true, motif);
            ShowMotifAnswer(answer);
            if (!answer.Ok || answer.Nails == null)
            {
                answer.Nails?.Dispose();
                ShowRunText("No nails were created. " + (answer.Ok ? "The nails of the motif could not be read." : answer.Reason));
                Mark(answer.Field);
                return;
            }
            await UpdateMotifLayoutAsync(layout, nailParams, answer, motif.ToJsonString());
        }
        finally
        {
            _run = null;
            ApplyState();
        }
    }

    // Replaces the nails of the chosen layout with the nails of the motif (LayoutStore.SaveAsync, as UpdateLayoutAsync does) and
    // stores the motif of the controls in the same layout, next to the nails (the member `motif`, LayoutEdit.MotifJson). Only an
    // ok answer reaches this method, so a refused motif is never stored. Then it shows the count the backend gave and the
    // hatching parts it left out.
    private async Task UpdateMotifLayoutAsync(LayoutInfo layout, LayoutParams nailParams, MotifAnswer answer, string motifJson)
    {
        using NailSet nails = answer.Nails!;
        if (nails.Count == 0)
        {
            ShowRunText("No nails were created. The layout is unchanged.");
            return;
        }
        nails.MarkReplaced(layout.NailCount > 0);
        SessionResult updated = await new LayoutStore(Session).SaveAsync(XamlRoot, new LayoutEdit(layout, layout.Frame,
            layout.Name, nails, nailParams.MinDistanceMm, nailParams.NailDiameterMm, nailParams.MaxNails,
            nailParams.ZoneJson, MotifJson: motifJson));
        if (!updated.Succeeded)
        {
            ShowRunText(updated.Cancelled ? "Cancelled. The nails of the layout were not changed."
                                          : (updated.Reason + " " + updated.Unchanged).Trim());
            return;
        }
        LayoutDrawing.Forget(layout.Id);
        ReloadLayouts();
        string text = answer.NailCount.ToString(CultureInfo.InvariantCulture) + " nails created in \"" + layout.Name + "\".";
        if (answer.DroppedLines > 0)
            text += " " + answer.DroppedLines.ToString(CultureInfo.InvariantCulture) + " hatching lines shorter than the minimum distance were left out.";
        ShowRunText(text);
        _ = UpdatePreviewAsync();
    }

    // The answer of the method `motif` (contracts/motif-layout.md, section 3). Ok: NailCount, DroppedLines and RefusedStrings are
    // those of the response and Nails holds the placed nails when they were asked for. Refused: Code and Reason are the response's,
    // as given, and Field is the member the reason names (empty when it names none). RefusedStrings is -1 when the backend gave none.
    private sealed record MotifAnswer(bool Ok, string Code, string Reason, string Field, long NailCount, long DroppedLines,
                                      long RefusedStrings, NailSet? Nails);

    // The call of the method `motif` through the existing C API (loomora_placement_run, loomora_placement_validate): no new function.
    // The response of section 3 is the report of the run. A code the run returns is a refusal too: its reason is the message of the
    // backend's check of the same input. No rule of the motif is written here.
    private static unsafe class MotifBackend
    {
        private const int FieldCapacity = 128;

        internal static MotifAnswer Ask(nint editor, PlacementRequest request, bool keepNails)
        {
            var zones = new List<Native.LoomoraPoint>();
            var counts = new nuint[request.Exclusions.Count];
            for (int i = 0; i < counts.Length; i++)
            {
                counts[i] = (nuint)(request.Exclusions[i].Length / 2);
                zones.AddRange(Points(request.Exclusions[i]));
            }
            byte[] parameters = Encoding.UTF8.GetBytes(request.ParamsJson + "\0");
            Native.LoomoraPoint[] outline = Points(request.Outline);
            Native.LoomoraPoint[] exclusions = zones.ToArray();
            PlacementPicture? picture = request.Picture;
            byte* field = stackalloc byte[FieldCapacity];

            int code;
            nint handle = 0;
            fixed (byte* parameterPointer = parameters)
            fixed (Native.LoomoraPoint* outlinePointer = outline)
            fixed (Native.LoomoraPoint* exclusionPointer = exclusions)
            fixed (nuint* countPointer = counts)
            fixed (byte* grayPointer = picture?.Luminance)
            {
                var input = new Native.LoomoraPlacementInput
                {
                    ParamsJson = parameterPointer,
                    WidthMm = request.WidthMm,
                    HeightMm = request.HeightMm,
                    Outline = outlinePointer,
                    OutlineCount = (nuint)outline.Length,
                    Exclusions = exclusionPointer,
                    ExclusionCounts = countPointer,
                    ExclusionTotal = (nuint)counts.Length,
                    Gray = grayPointer,
                    GrayWidth = picture == null ? 0u : (uint)picture.Width,
                    GrayHeight = picture == null ? 0u : (uint)picture.Height,
                };
                code = Native.PlacementRun(editor, &input, 0, 0, out handle, field, FieldCapacity);
            }

            if (code != 0)
            {
                string member = code == Native.ErrInvalidItem ? Decode(field) : string.Empty;
                PlacementAnswer why = PlacementBackend.Validate(editor, request);
                string reason = !why.Passed && why.Message.Length > 0 ? why.Message : ProjectSession.CodeText(code);
                return Refused(string.Empty, reason, member.Length > 0 ? member : why.Field, -1);
            }
            try
            {
                MotifAnswer answer = Parse(ReportText(handle));
                if (answer.Ok && keepNails)
                {
                    NailSet? nails = NailSet.FromPlacement(handle);
                    return answer with { Nails = nails };
                }
                return answer;
            }
            finally
            {
                Native.PlacementFree(handle);
            }
        }

        // The response of section 3: status ok (nail_count, dropped_lines, refused_strings) or refused (code, reason). A
        // refused_strings member is read in both when it is there. A text that is not a response is a refusal with no code.
        private static MotifAnswer Parse(string? text)
        {
            const string Unreadable = "The backend gave an answer for the motif that this page cannot read.";
            if (text == null)
                return Refused(string.Empty, Unreadable, string.Empty, -1);
            try
            {
                using JsonDocument document = JsonDocument.Parse(text);
                JsonElement root = document.RootElement;
                if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("status", out JsonElement status) ||
                    status.ValueKind != JsonValueKind.String)
                    return Refused(string.Empty, Unreadable, string.Empty, -1);
                long refusedStrings = Number(root, "refused_strings", -1);
                if (status.GetString() == "ok")
                    return new MotifAnswer(true, string.Empty, string.Empty, string.Empty, Number(root, "nail_count", 0),
                                           Number(root, "dropped_lines", 0), refusedStrings, null);
                string code = root.TryGetProperty("code", out JsonElement c) && c.ValueKind == JsonValueKind.String ? c.GetString() ?? string.Empty : string.Empty;
                string reason = root.TryGetProperty("reason", out JsonElement r) && r.ValueKind == JsonValueKind.String ? r.GetString() ?? string.Empty : string.Empty;
                return Refused(code, reason.Length > 0 ? reason : code, MemberOf(reason), refusedStrings);
            }
            catch (JsonException)
            {
                return Refused(string.Empty, Unreadable, string.Empty, -1);
            }
        }

        private static MotifAnswer Refused(string code, string reason, string field, long refusedStrings) =>
            new MotifAnswer(false, code, reason, field, 0, 0, refusedStrings, null);

        // The member a reason starts with ("hatching.step_mm (0.5 mm) is outside ..."), which marks its control. The text is
        // not parsed further. A word that names no control marks none (MotifFieldControl).
        private static string MemberOf(string reason)
        {
            int end = reason.IndexOf(' ');
            return end > 0 ? reason.Substring(0, end) : string.Empty;
        }

        private static long Number(JsonElement root, string name, long fallback) =>
            root.TryGetProperty(name, out JsonElement value) && value.TryGetInt64(out long number) ? number : fallback;

        private static Native.LoomoraPoint[] Points(double[] flat)
        {
            var points = new Native.LoomoraPoint[flat.Length / 2];
            for (int i = 0; i < points.Length; i++)
                points[i] = new Native.LoomoraPoint { X = flat[2 * i], Y = flat[2 * i + 1] };
            return points;
        }

        // The JSON report of the run (loomora_placement_report: its length first, then the bytes).
        private static string? ReportText(nint handle)
        {
            long needed = Native.PlacementReport(handle, null, 0);
            if (needed <= 0)
                return null;
            var buffer = new byte[needed];
            fixed (byte* pointer = buffer)
            {
                if (Native.PlacementReport(handle, pointer, (nuint)buffer.Length) != needed)
                    return null;
            }
            return Encoding.UTF8.GetString(buffer);
        }

        private static string Decode(byte* buffer)
        {
            int length = 0;
            while (length < FieldCapacity && buffer[length] != 0)
                length++;
            return Encoding.UTF8.GetString(buffer, length);
        }
    }

    // Wide: the preview on the left, the options on the right (as on the Composition tab). Narrow: the options under the preview.
    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        OptionsColumn.Width = twoColumns ? new GridLength(400) : new GridLength(0);
        Columns.ColumnSpacing = twoColumns ? 24 : 0;
        Grid.SetColumn(OptionsPanel, twoColumns ? 1 : 0);
        Grid.SetRow(OptionsPanel, twoColumns ? 0 : 1);
    }
}
