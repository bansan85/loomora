// The Compute path page (spec 004, T087, spec 007 iteration 6), bound to the project. The job takes one composition of the
// project (its image, support and nail layout, FR-027 and FR-028); the spools are the project's own items (the session's).
// The parameters that have a member in compute.json (compute_path,
// ADR 0025, 0026 and 0028: mode, algorithm, fill pattern and its parameters, number of lines, maximum string length,
// error threshold, start nail, resolution, engine, seed,
// comparison, the composition, the spools, and the name of the result) are edited here, validated the way
// the backend validates them and saved through Session/JobsEntry.cs, so that they survive a save and a restart.
// The opacity of the first spool chosen is edited here too and saved in that spool (ADR 0040); compute.json does not hold it.
// "Start computation" and "Save computation" run and save the path computation (Session/PathComputationSession.cs,
// spec 006): Start is enabled when the inputs allow a run, Save when a run has stopped with lines and a name. "Stop"
// is enabled while a run is in progress and ends it after the line being drawn (spec 006 T069). A light project is
// read-only (Session/ReadOnly.cs).
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.ComponentModel;
using System.Globalization;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the job; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string Unchanged = "The project is unchanged.";
    private const string ChooseComposition = "Choose a composition first.";
    private const string NoComposition = "The project has no composition yet. Create one on the Composition page.";
    private const string CheckingGpu = "Checking the graphics card...";

    // The name of a result the project holds none for: the first one of a new path (results may share a name, so no number).
    private const string DefaultResultName = "New path";

    // The tokens of the closed lists of compute_path (ADR 0025 and 0026), in the order of the XAML items.
    private static readonly string[] FillPatterns = { "hatching", "triangulation", "polygonal_patterns", "eulerian_path" };
    private static readonly string[] Algorithms = { JobsEntry.Greedy, JobsEntry.LeastSquares, JobsEntry.Metaheuristic };
    private static readonly string[] Resolutions = { JobsEntry.StandardResolution, "high_quality", "low_memory" };
    private static readonly string[] Engines = { JobsEntry.AutoEngine, "cpu", "gpu" };
    private static readonly string[] PolygonShapes = { "squares", "diamonds", "honeycomb" };
    private static readonly string[] Variants = { JobsEntry.GeneticVariant, "simulated_annealing" };

    // The image type of an image (images.<id>.adjustments.type) that is a solid-shapes image.
    private const string SolidShapesType = "solid_shapes";

    // The vector mode (spec 006 FR-018, delivered by spec 010, ADR 0037 point 3): a solid-shapes image is computed in the
    // vector mode with its fill pattern. Set to false to compute such an image as a photograph again.
    private const bool VectorDelivered = true;

    private static ProjectSession Session => ProjectState.Session;

    // Regularisation lambda: its spin step is the SmallChange of the field (0.01), redone in decimal (see SpinStep).
    private readonly SpinStep _lambdaStep = new SpinStep(0.01m, 0.1);

    // True while the page sets its controls from the project, so that their events save nothing. It starts true: the
    // events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // The number fields of the parameters and their rules (FieldRules): a value out of range is flagged and not saved.
    private readonly FieldGate _gate = new FieldGate();

    // The session handles the controls were last loaded for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    private IReadOnlyList<FrameInfo> _frames = Array.Empty<FrameInfo>();
    private IReadOnlyList<LayoutInfo> _layouts = Array.Empty<LayoutInfo>();
    private IReadOnlyList<ImageItem> _images = Array.Empty<ImageItem>();
    private IReadOnlyList<CompositionParams> _compositions = Array.Empty<CompositionParams>();

    // The one-line summary of the composition is read from its image (asynchronously): a refresh that is overtaken is dropped.
    private int _summaryTicket;

    // Refreshes the preview bitmap every 500 ms during a run (spec 006 T059); a refresh asked while one is running runs after it.
    private readonly DispatcherQueueTimer _previewTimer;
    private bool _previewBusy;
    private bool _previewAgain;
    // The lines of the path the layer runs over (0: no path is shown) and the composition of that path (FollowPathLayer).
    private int _pathLines;
    private uint? _pathComposition;

    // The validation of the page (spec 006 T063): 200 ms after the last change, loomora_path_validate checks the
    // parameters the page holds; _refusal is the reason Start computation is disabled (null when the inputs are valid).
    private readonly DispatcherQueueTimer _validateTimer;
    private string? _refusal;
    private int _validationTicket;

    // The preview: the stage of the composition (a call that is overtaken is dropped).
    private int _previewTicket;
    private NailsSession? _nails;

    // The session of the Nails page, which runs the fill of a dependent composition for its request (WithRunNailsAsync).
    private NailsSession Nails => _nails ??= new NailsSession(Session, XamlRoot);

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    public ComputePage()
    {
        InitializeComponent();
        // The images of the introduction of the page (ExplodedView).
        ComputeIntroImage.Source = ExplodedView.Source(ExplodedView.StringsFile);
        ComputeIntroPlainImage.Source = ExplodedView.Source(ExplodedView.PlainFile);
        RegisterFields();
        _previewTimer = DispatcherQueue.GetForCurrentThread().CreateTimer();
        _previewTimer.Interval = TimeSpan.FromMilliseconds(500);
        _previewTimer.Tick += (sender, e) => _ = RefreshPreviewAsync();
        _validateTimer = DispatcherQueue.GetForCurrentThread().CreateTimer();
        _validateTimer.Interval = TimeSpan.FromMilliseconds(200);
        _validateTimer.Tick += (sender, e) =>
        {
            _validateTimer.Stop();
            RunValidation();
        };
        Notice.WireAll(this);
        // The preview is the stage of the Composition tab, read-only (as the Compute nails page sets it).
        PathStage.LayoutMode = true;
        PathStage.ReadOnly = true;
        PathStage.StoredOf = (geometry, canvas) => CompositionStage.ToStored(geometry, canvas, PathStage.ImageBoxSize);
        PathStage.PathOpened += PathStage_PathOpened;
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            PathComputationSession.Shared.PropertyChanged -= Job_PropertyChanged;
            PathComputationSession.Shared.PropertyChanged += Job_PropertyChanged;
            GpuInfo.Shared.PropertyChanged -= Gpu_PropertyChanged;
            GpuInfo.Shared.PropertyChanged += Gpu_PropertyChanged;
            GpuInfo.Shared.Check();
            UpdateGpuItem();
            Refresh();
            UpdateProgress();
            _ = UpdatePreviewAsync();
        };
        Unloaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            PathComputationSession.Shared.PropertyChanged -= Job_PropertyChanged;
            GpuInfo.Shared.PropertyChanged -= Gpu_PropertyChanged;
            _previewTimer.Stop();
        };

        foreach (Control control in EditingControls())
            _helps[control] = AutomationProperties.GetHelpText(control);

        DisablePlanned();
        UpdateGpuItem();
        UpdateImageType();
        UpdateFillPattern();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateLayer();
        UpdateCompare();
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        ApplyState();
    }

    // Each time the tab is opened, the highlighted layer of the introduction image blinks.
    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        ExplodedView.Blink(ComputeIntroImage, ComputeIntroPlainImage);
    }

    // The controls whose value is the person's choice: disabled while there is no project or the project is light.
    private IEnumerable<Control> EditingControls() => new Control[]
    {
        ResultNameBox, CompositionBox, SpoolPicker, OpacityBox, FillPatternRadios, HatchAngleBox,
        HatchStepBox, PolygonShapeBox, CellSizeBox, AlgorithmBox, LambdaBox, NonNegativeCheck, MetaheuristicVariantRadios,
        IterationsBox, SeedBox, LinesBox, MaxLengthBox, ErrorThresholdBox, StartNailBox,
        ResolutionBox, EngineBox,
    };

    // The choices this feature does not deliver (FR-018, ui-compute-path.md): disabled, each with its reason as the help
    // text. The page delivers photo, greedy, automatic, CPU or GPU. A saved value of the others is
    // shown as saved and kept as saved (UndeliveredChoices), and Start stays disabled while it is shown.
    private void DisablePlanned()
    {
        Planned(AlgorithmBox.Items[1] as Control, "Least squares: planned");
        Planned(AlgorithmBox.Items[2] as Control, "Metaheuristic: planned");
        Planned(CompareCheck, "Comparison of the weaving orders: planned");
    }

    private static void Planned(Control? choice, string reason)
    {
        if (choice == null)
            return;
        choice.IsEnabled = false;
        AutomationProperties.SetHelpText(choice, reason);
    }

    private const string RunningReason = "A computation is running";

    // Why the editing controls are disabled: the read-only project first, then a run in progress (FR-016); null when
    // they can be edited.
    private static string? EditingReason() =>
        ReadOnly.Reason(Session) ?? (PathComputationSession.Shared.IsRunning ? RunningReason : null);

    private static void ApplyEditing(Control control, string normalHelp)
    {
        string? reason = EditingReason();
        control.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(control, reason ?? normalHelp);
    }

    // The composition the job uses (FR-028); null when none is chosen.
    private CompositionParams? SelectedComposition => CompositionBox.SelectedItem as CompositionParams;

    // The image type of the job is the type of the composition's image (images.<id>.adjustments.type, JobsEntry.ImageType).
    // The page has no control for it. A solid-shapes image is the vector mode (VectorDelivered).
    private bool SolidImage => SelectedComposition is CompositionParams composition
        && JobsEntry.ImageType(Session, composition.Image) == SolidShapesType;

    private bool VectorMode => VectorDelivered && SolidImage;

    // The support and the nail layout of a composition, as the lists of the project give them (null when not in them).
    private FrameInfo? FrameOf(CompositionParams composition) => _frames.FirstOrDefault(frame => frame.Id == composition.Frame);

    private LayoutInfo? LayoutOf(CompositionParams composition) =>
        _layouts.FirstOrDefault(layout => layout.Id == composition.Layout);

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

    // Fills the lists from the project and, when the project changed since the last time, sets the controls from the
    // parameters it holds. A choice that still exists is kept.
    private void Refresh()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        _loading = true;
        try
        {
            // A reload takes the composition and the spools the project holds; otherwise the choice on the page is kept. A member
            // the project does not hold takes its default on a reload: the only composition, then the first spool (ADR 0028, point 4).
            (ComputePathParams saved, bool stored) = JobsEntry.ComputePath(Session);
            uint? compositionId = reload ? JobsEntry.ComputePathComposition(Session) : SelectedComposition?.Id;
            HashSet<uint> chosenSpools = reload
                ? (saved.Spools ?? Array.Empty<uint>()).ToHashSet()
                : SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(s => s.Id).ToHashSet();

            IReadOnlyList<SpoolItem> spools = Array.Empty<SpoolItem>();
            _frames = Array.Empty<FrameInfo>();
            _layouts = Array.Empty<LayoutInfo>();
            _images = Array.Empty<ImageItem>();
            _compositions = Array.Empty<CompositionParams>();
            if (Session.HasProject)
            {
                var store = new LayoutStore(Session);
                IReadOnlyList<FrameInfo> all = store.Frames();
                _frames = all.Where(frame => !frame.Is3D).ToList();
                _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
                _images = ImagesPage.Rows();
                _compositions = JobsEntry.Compositions(Session);
                spools = SpoolItems.Read(Session).Select(record => new SpoolItem(record)).ToList();
            }

            if (reload && compositionId == null && _compositions.Count == 1)
                compositionId = _compositions[0].Id;
            if (reload && saved.Spools == null && spools.Count > 0)
                chosenSpools.Add(spools[0].Id);

            CompositionBox.ItemsSource = _compositions;
            CompositionBox.SelectedItem = _compositions.FirstOrDefault(composition => composition.Id == compositionId);
            SpoolPicker.ItemsSource = spools;
            foreach (SpoolItem spool in spools)
                if (chosenSpools.Contains(spool.Id))
                    SpoolPicker.SelectedItems.Add(spool);

            if (reload)
            {
                ShowParameters(saved, stored);
                if (saved.StartNail == null)
                    _ = ShowFirstNailAsync(SelectedComposition);
                _ = ShowLengthDefaultsAsync(SelectedComposition, JobsEntry.ComputePathHolds(Session, "line_count"),
                                            JobsEntry.ComputePathHolds(Session, "max_length_m"));
            }

            // Inside the loading guard: these set the controls, and what they set must not be saved again.
            UpdateCompare();
            UpdateImageType();
            UpdateFillPattern();
            UpdateAlgorithm();
            UpdateEngine();
            UpdateLayer();
            UpdateOpacity();
        }
        finally
        {
            _loading = false;
        }
        ApplyState();
        _ = UpdateSummaryAsync();
        _ = UpdatePreviewAsync();
    }

    // Shows the parameters the project holds (the defaults for a member it does not hold). The image type is not one of
    // them: it is the one of the composition's image (VectorMode).
    private void ShowParameters(ComputePathParams p, bool stored)
    {
        // The saved values are shown as they are, the ones this version does not deliver included (FR-018): they are not
        // remapped, and the next save writes them back unchanged.
        FillPatternRadios.SelectedIndex = Math.Max(0, Array.IndexOf(FillPatterns, p.FillPattern));
        AlgorithmBox.SelectedIndex = Math.Max(0, Array.IndexOf(Algorithms, p.Algorithm));
        HatchAngleBox.Value = p.Hatching.AngleDeg;
        HatchStepBox.Value = p.Hatching.StepMm;
        PolygonShapeBox.SelectedIndex = Math.Max(0, Array.IndexOf(PolygonShapes, p.Polygonal.Shape));
        CellSizeBox.Value = p.Polygonal.CellSizeMm;
        _lambdaStep.Set(p.LeastSquares.RegularisationLambda);
        LambdaBox.Value = p.LeastSquares.RegularisationLambda;
        NonNegativeCheck.IsChecked = p.LeastSquares.NonNegative;
        MetaheuristicVariantRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Variants, p.Metaheuristic.Variant));
        IterationsBox.Value = p.Metaheuristic.Iterations;
        SeedBox.Value = p.Seed;
        CompareCheck.IsChecked = p.CompareStrategies;
        ResultNameBox.Text = string.IsNullOrEmpty(p.ResultName) ? DefaultResultName : p.ResultName;
        LinesBox.Value = p.LineCount;
        MaxLengthBox.Value = p.MaxLengthM;
        ErrorThresholdBox.Value = p.ErrorThresholdPct;
        StartNailBox.Value = p.StartNail.HasValue ? p.StartNail.Value : double.NaN;
        ResolutionBox.SelectedIndex = Math.Max(0, Array.IndexOf(Resolutions, p.Resolution));
        EngineBox.SelectedIndex = Math.Max(0, Array.IndexOf(Engines, p.Engine));
        UpdateCompare();
    }

    // The editing controls: disabled with the reason as help text while there is no project or the project is light
    // (read-only), enabled otherwise; and the text that says what is missing to build the job.
    private void ApplyState()
    {
        string? blocked = Session.HasProject ? null : NoProjectReason;
        foreach (Control control in EditingControls())
        {
            string help = _helps.TryGetValue(control, out string? known) ? known : string.Empty;
            if (blocked != null)
            {
                control.IsEnabled = false;
                AutomationProperties.SetHelpText(control, blocked);
            }
            else
            {
                ApplyEditing(control, help);
            }
        }
        ShowImagePanels();

        var lines = new List<string>();
        if (blocked != null)
            lines.Add(blocked);
        else
        {
            if (_compositions.Count == 0)
                lines.Add(NoComposition);
            if (SpoolPicker.Items.Count == 0)
                lines.Add("The project has no spool yet. Add one on the Spools page.");
            if (ReadOnly.Reason(Session) is string reason)
                lines.Add(reason);
        }
        StatusText.Text = string.Join(" ", lines);
        StatusText.Visibility = lines.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
        UpdateStop();
        UpdateJob();
    }

    // ---- the job: composition, spools ----

    // The handlers below also run while the page is parsed, before the named fields are set: they wait for it.
    // The composition of the job (FR-027, FR-028): its image, support and nail layout are the job's. The start nail is the
    // first nail of its layout (FR-004). The image type of the job is the one of this image (VectorMode): nothing is set here.
    private async void CompositionBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || CompositionBox == null)
            return;
        // The start nail is shown before the composition is saved: the parameters saved after it must carry the new one.
        await ShowFirstNailAsync(SelectedComposition);
        await SaveCompositionChoiceAsync();
        _ = UpdateSummaryAsync();
        _ = UpdatePreviewAsync();
    }

    // Saves the composition of the job in compute_path.composition, which also copies its support, layout and image into the
    // job (JobsEntry.SetComputePathCompositionAsync). Then the parameters of the page are saved: the composition must be saved
    // first, or the parameters would carry the support and layout of the previous choice.
    private async Task SaveCompositionChoiceAsync()
    {
        (SessionResult result, string? refused) = await JobsEntry.SetComputePathCompositionAsync(Session, SelectedComposition?.Id);
        if (!result.Succeeded && !result.Cancelled)
        {
            string reason = refused ?? result.Reason;
            ProblemText.Text = reason + " It is not saved.";
            ProblemText.Visibility = Visibility.Visible;
            Notice.Error("Choose the composition", reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                         "Try again.");
        }
        UpdateImageType();
    }

    // The start nail is the first nail of the layout as the project stands, or empty when the layout has no nail. It is empty
    // for a composition whose nails come from its fill run (the run starts at its own first nail: the nails of the layout are
    // not the nails of the run). The box is set under the loading guard: its change would save the parameters. A read overtaken
    // by a later one is dropped.
    private int _firstNailTicket;

    private async Task ShowFirstNailAsync(CompositionParams? composition)
    {
        int ticket = ++_firstNailTicket;
        bool runNails = composition != null && JobsEntry.CompositionFill(Session, composition) is ComputeNailsParams fill &&
                        JobsEntry.ReadsImage(fill);
        uint? layout = runNails ? null : composition?.Layout;
        uint? first = layout is uint id ? await PathComputationSession.FirstNailAsync(Session, id) : null;
        if (ticket != _firstNailTicket)
            return;
        bool loading = _loading;
        _loading = true;
        try
        {
            StartNailBox.Value = first.HasValue ? first.Value : double.NaN;
        }
        finally
        {
            _loading = loading;
        }
    }

    // The lines and the maximum string length a job takes when the project holds none of them (ADR 0028, point 4): the length of
    // the first spool chosen is the maximum string length, in metres, and the lines are that length over the nails of the
    // composition's layout (CompositionStage.DefaultLineCount). A member the project holds keeps its value. The lines stay empty
    // when they cannot be computed. A read overtaken by a later one is dropped.
    private int _lengthDefaultsTicket;

    private async Task ShowLengthDefaultsAsync(CompositionParams? composition, bool holdsLines, bool holdsLength)
    {
        int ticket = ++_lengthDefaultsTicket;
        double? lengthMm = ChosenSpool()?.AvailableLengthMm;
        List<LayoutNailMm>? nails = composition == null || lengthMm == null
            ? null
            : await CompositionStage.ReadNailsAsync(Session, composition.Layout);
        if (ticket != _lengthDefaultsTicket)
            return;
        int? lines = lengthMm is double length && nails != null ? CompositionStage.DefaultLineCount(length, nails) : null;
        bool loading = _loading;
        _loading = true;
        try
        {
            if (!holdsLength && lengthMm is double millimetres)
                MaxLengthBox.Value = millimetres / SpoolItems.MillimetresPerMetre;
            if (!holdsLines)
                LinesBox.Value = lines is int count ? count : double.NaN;
        }
        finally
        {
            _loading = loading;
        }
    }

    // The one-line summary of the composition, in the wording of the edit summary (contracts/ui-composition.md): "Test: Circle
    // 200 mm, layout Ring 200, rotated 90°, crop 200 × 120 px." Without a composition the summary is the empty state. The crop
    // size comes from the image, so the text is built off the page's thread and shown only when it is still the current one.
    private async Task UpdateSummaryAsync()
    {
        int ticket = ++_summaryTicket;
        CompositionParams? composition = SelectedComposition;
        string text = composition != null ? await SummaryOfAsync(composition)
            : _compositions.Count == 0 ? NoComposition
            : ChooseComposition;
        if (ticket == _summaryTicket)
            CompositionSummaryText.Text = text;
    }

    private async Task<string> SummaryOfAsync(CompositionParams composition)
    {
        var parts = new List<string>
        {
            FrameOf(composition)?.Name ?? "Support " + composition.Frame.ToString(CultureInfo.InvariantCulture),
            "layout " + (LayoutOf(composition)?.Name ?? composition.Layout.ToString(CultureInfo.InvariantCulture)),
        };
        double rotation = composition.Geometry.Rotation;
        if (rotation != 0)
            parts.Add("rotated " + rotation.ToString("0.#", CultureInfo.InvariantCulture) + "°");
        string? crop = await CropSizeAsync(composition);
        if (crop != null)
            parts.Add("crop " + crop + " px");
        return composition.Name + ": " + string.Join(", ", parts) + ".";
    }

    // The size in pixels of the crop of a composition: its fraction of the image after the rotation, as the backend's canvas
    // gives it (ImageOperations.CanvasSizeAsync). Null when the image cannot be read.
    private static async Task<string?> CropSizeAsync(CompositionParams composition)
    {
        try
        {
            DecodedImage image = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, Session, composition.Image));
            (int width, int height) = await ImageOperations.CanvasSizeAsync(image.Image, 0, composition.Geometry.Rotation);
            CompositionCrop crop = composition.Geometry.Crop;
            int cropWidth = (int)Math.Round(crop.Width * width);
            int cropHeight = (int)Math.Round(crop.Height * height);
            return cropWidth.ToString(CultureInfo.InvariantCulture) + " × " + cropHeight.ToString(CultureInfo.InvariantCulture);
        }
        catch (ImageException)
        {
            return null;
        }
    }

    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateOpacity();
        UpdateJob();
        _ = Save();
    }

    // ---- the opacity of the spool the job takes ----

    // The first spool chosen is the spool of the job (PageParameters, JobSpool). Its opacity is shown in the field, which is
    // shown only while a spool is chosen. Showing a value saves nothing.
    private void UpdateOpacity()
    {
        SpoolRecord? spool = ChosenSpool();
        bool loading = _loading;
        _loading = true;
        try
        {
            OpacityFrame.Visibility = Show(spool != null);
            OpacityBox.Value = spool?.Opacity ?? double.NaN;
        }
        finally
        {
            _loading = loading;
        }
    }

    // A valid value is saved in the spool at once. A value out of range is flagged by the gate (FieldGate) and not saved.
    private void Opacity_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading || FieldRules.Opacity.Problem(OpacityBox.Value) != null)
            return;
        _ = SaveOpacityAsync();
    }

    // Saves the opacity in the first spool chosen, as the Spools page saves a spool: the spool is read again from the project,
    // so that its other members are kept, and the dependents of the change are asked first. A value the spool holds is not written.
    private async Task SaveOpacityAsync()
    {
        SpoolRecord? spool = ChosenSpool();
        if (spool == null)
            return;
        double opacity = Math.Round(OpacityBox.Value, 4);
        if (opacity == spool.Opacity)
            return;
        uint id = spool.Id;
        string json = SpoolItems.ChangedJson(spool, spool.Name, null, opacity, null, null);
        SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindSpool, id, json, confirm),
            Native.KindSpool, id, DependentsChange.Change, "Changing the spool \"" + spool.Name + "\"");
        if (result.Succeeded)
        {
            _ = RefreshPreviewAsync();
            return;
        }
        UpdateOpacity(); // the field shows the stored opacity again: a refused or cancelled change is not kept
        if (!result.Cancelled)
            Notice.Error("Save the opacity", result.Reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                         "Change the opacity, then try again.");
    }

    // The first spool chosen, read from the project as it stands; null when none is chosen.
    private SpoolRecord? ChosenSpool()
    {
        SpoolItem? chosen = SpoolPicker.SelectedItems.OfType<SpoolItem>().FirstOrDefault();
        if (chosen == null)
            return null;
        uint id = chosen.Id;
        return SpoolItems.Read(Session).FirstOrDefault(record => record.Id == id);
    }

    // The name of the result is saved as it is typed; an empty name is not stored, a name over 256 bytes is refused.
    private void ResultName_TextChanged(object sender, TextChangedEventArgs e)
    {
        _ = Save();
        UpdateJob();
    }

    // ---- the parameters ----

    private void FillPattern_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateFillPattern();
        _ = Save();
    }

    // The image type of the job follows the composition's image: the panels and the parameters follow it.
    private void UpdateImageType()
    {
        ShowImagePanels();
        UpdateJob();
        _ = Save();
    }

    // Solid shapes show the fill patterns; photographs show the algorithms.
    private void ShowImagePanels()
    {
        if (FillPanel == null || PhotoPanel == null || AlgorithmParamsPanel == null)
            return;
        bool solid = VectorMode;
        FillPanel.Visibility = Show(solid);
        PhotoPanel.Visibility = Show(!solid);
        AlgorithmParamsPanel.Visibility = Show(!solid);
    }

    // Each fill pattern shows its own parameters: hatching the angle and step, polygonal patterns the shape and
    // the cell size. Triangulation and Eulerian path have no parameter, only a hint.
    private void UpdateFillPattern()
    {
        if (FillPatternRadios == null || HatchPanel == null || PolygonPanel == null
            || TriangulationHint == null || EulerianHint == null)
            return;
        int pattern = FillPatternRadios.SelectedIndex;
        HatchPanel.Visibility = Show(pattern == 0);
        TriangulationHint.Visibility = Show(pattern == 1);
        PolygonPanel.Visibility = Show(pattern == 2);
        EulerianHint.Visibility = Show(pattern == 3);
    }

    // The parameters of the chosen algorithm. Greedy has none beyond the seed.
    private void AlgorithmBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateAlgorithm();
        _ = Save();
    }

    private void UpdateAlgorithm()
    {
        if (AlgorithmBox == null || GreedyParamsHint == null || LeastSquaresParams == null || MetaheuristicParams == null)
            return;
        int algorithm = AlgorithmBox.SelectedIndex;
        GreedyParamsHint.Visibility = Show(algorithm == 0);
        LeastSquaresParams.Visibility = Show(algorithm == 1);
        MetaheuristicParams.Visibility = Show(algorithm == 2);
    }

    // The engine is chosen and saved; the line says what is chosen and where the computation runs.
    private void EngineBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateEngine();
        _ = Save();
    }

    // The answer of the graphics card arrives on the UI thread: the GPU item and the engine line follow it.
    private void Gpu_PropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        UpdateGpuItem();
        UpdateEngine();
    }

    // The GPU item is enabled when the backend reports a usable graphics card. Its tooltip and help text are the reason when
    // it is not usable, and the checking text until the answer.
    private void UpdateGpuItem()
    {
        if (GpuEngineItem == null)
            return;
        GpuInfo gpu = GpuInfo.Shared;
        GpuEngineItem.IsEnabled = gpu.Checked && gpu.Usable;
        string help = !gpu.Checked ? CheckingGpu : gpu.Usable ? string.Empty : gpu.Reason;
        AutomationProperties.SetHelpText(GpuEngineItem, help);
        ToolTipService.SetToolTip(GpuEngineItem, help.Length == 0 ? null : help);
    }

    // The engine line under the engine control: the check of the graphics card, then an engine refusal, then the engine of the
    // job (while it runs or once it ends), else what the chosen engine will do before a run.
    private void UpdateEngine()
    {
        if (EngineBox == null || EngineText == null)
            return;
        EngineText.Text = EngineLine();
    }

    private string EngineLine()
    {
        GpuInfo gpu = GpuInfo.Shared;
        if (!gpu.Checked)
            return CheckingGpu;
        if (_refusal != null && PathComputationSession.IsEngineRefusal(_refusal))
            return _refusal;
        string? json = PathComputationSession.Shared.EngineJson;
        if (json == null)
        {
            string requested = Engines[Math.Clamp(EngineBox.SelectedIndex, 0, Engines.Length - 1)];
            return PreRunEngineText(requested, gpu.Usable, gpu.Adapter, gpu.Reason);
        }
        EngineFacts facts = ParseEngine(json);
        return PathComputationSession.Shared.IsRunning ? "Engine: " + EngineName(facts) + "." : PostRunEngineText(facts);
    }

    // What the chosen engine will do before a run (contracts/ui-compute-path-engine.md, "Text before the run").
    private static string PreRunEngineText(string requested, bool gpuUsable, string adapter, string reason)
    {
        if (requested == "cpu")
            return "Engine: CPU.";
        if (gpuUsable)
            return "Engine: GPU (" + adapter + ").";
        return requested == "gpu" ? WithReason("Not selectable.", reason) : WithReason("Engine: CPU.", reason);
    }

    // The engine and the time of a finished run (contracts/ui-compute-path-engine.md, "Text after the run"). For Auto on the
    // CPU the reason follows.
    private static string PostRunEngineText(EngineFacts facts)
    {
        string engine = facts.Used == "gpu" ? "Engine: GPU (" + facts.Adapter + "), " : "Engine: CPU, ";
        string line = engine + TimeText(facts.ElapsedMs) + ".";
        bool autoOnCpu = facts.Requested == "auto" && facts.Used == "cpu";
        return autoOnCpu ? WithReason(line, facts.Reason) : line;
    }

    // The engine used, with the adapter name for the GPU.
    private static string EngineName(EngineFacts facts) => facts.Used == "gpu" ? "GPU (" + facts.Adapter + ")" : "CPU";

    // Seconds with one decimal below one minute ("59.9 s"), else minutes and seconds ("1 min 1 s"). The digits past the shown
    // ones are dropped: 59999 ms is 59.9 s, and 61500 ms is 1 min 1 s.
    private static string TimeText(long elapsedMs)
    {
        if (elapsedMs < 60000)
        {
            long tenths = elapsedMs / 100;
            return (tenths / 10).ToString(CultureInfo.InvariantCulture) + "."
                + (tenths % 10).ToString(CultureInfo.InvariantCulture) + " s";
        }
        long seconds = elapsedMs / 1000;
        return (seconds / 60).ToString(CultureInfo.InvariantCulture) + " min "
            + (seconds % 60).ToString(CultureInfo.InvariantCulture) + " s";
    }

    private static string WithReason(string line, string reason) => reason.Length == 0 ? line : line + " " + reason;

    // The engine report of a job (loomora_path_job_engine). Unknown members are ignored.
    private sealed record EngineFacts(string Requested, string Used, string Adapter, string Reason, long ElapsedMs);

    private static EngineFacts ParseEngine(string json)
    {
        using JsonDocument document = JsonDocument.Parse(json);
        JsonElement root = document.RootElement;
        return new EngineFacts(
            root.GetProperty("requested").GetString() ?? string.Empty,
            root.GetProperty("used").GetString() ?? string.Empty,
            root.GetProperty("adapter").GetString() ?? string.Empty,
            root.GetProperty("reason").GetString() ?? string.Empty,
            root.GetProperty("elapsed_ms").GetInt64());
    }

    private void SavedChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        _ = Save();
    }

    private void SavedNumber_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        _ = Save();
    }

    private static Visibility Show(bool visible)
    {
        return visible ? Visibility.Visible : Visibility.Collapsed;
    }

    // The layer slider runs from 0 to the number of lines.
    private void LinesBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        UpdateLayer();
        _ = Save();
    }

    // The layer shows the strings up to its line (JobStage.SetStringLines); 0 shows none.
    private void LayerSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (PathStage == null)
            return;
        PathStage.SetStringLines((int)Math.Round(e.NewValue));
        UpdateLayer();
    }

    // The slider runs over the lines of the path shown (FollowPathLayer); without a path, over the lines of the job.
    private void UpdateLayer()
    {
        if (LinesBox == null || LayerSlider == null || LayerText == null)
            return;
        double total = _pathLines > 0 ? _pathLines : (double.IsNaN(LinesBox.Value) ? 0 : Math.Max(0, Math.Round(LinesBox.Value)));
        LayerSlider.Maximum = total;
        LayerText.Text = "Layer " + Math.Round(LayerSlider.Value) + " of " + total + ", nothing is computed.";
    }

    private void Lambda_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        _lambdaStep.Changed(sender);
        _ = Save();
    }

    // The check boxes of the parameters are saved as they are ticked.
    private void SavedToggle_Click(object sender, RoutedEventArgs e)
    {
        _ = Save();
    }

    // Comparing shows the sequential and the interleaved previews side by side, and is saved.
    private void CompareCheck_Click(object sender, RoutedEventArgs e)
    {
        UpdateCompare();
        _ = Save();
    }

    private void UpdateCompare()
    {
        if (CompareCheck == null || SinglePreview == null || ComparePreviews == null)
            return;
        bool compare = CompareCheck.IsChecked == true;
        SinglePreview.Visibility = Show(!compare);
        ComparePreviews.Visibility = Show(compare);
    }

    // ---- saving ----

    // The number fields and their rules. A field of a pattern or of an algorithm that is not chosen is not checked, as it is not saved.
    private void RegisterFields()
    {
        _gate.Add(OpacityBox, OpacityFrame, FieldRules.Opacity.Problem);
        _gate.Add(HatchAngleBox, HatchAngleFrame, FieldRules.HatchingAngle("Hatching angle (degrees)").Problem,
                  () => FillPatternChosen() == JobsEntry.HatchingPattern);
        _gate.Add(HatchStepBox, HatchStepFrame, FieldRules.HatchingStep("Hatching step (mm)").Problem,
                  () => FillPatternChosen() == JobsEntry.HatchingPattern);
        _gate.Add(CellSizeBox, CellSizeFrame, FieldRules.CellSize("Cell size (mm)").Problem,
                  () => FillPatternChosen() == JobsEntry.PolygonalPattern);
        _gate.Add(LambdaBox, LambdaFrame, FieldRules.Lambda.Problem, () => AlgorithmChosen() == JobsEntry.LeastSquares);
        _gate.Add(IterationsBox, IterationsFrame, FieldRules.Iterations.Problem,
                  () => AlgorithmChosen() == JobsEntry.Metaheuristic);
        _gate.Add(SeedBox, SeedFrame, FieldRules.Seed.Problem);
        _gate.Add(LinesBox, LinesFrame, FieldRules.Lines.Problem);
        _gate.Add(MaxLengthBox, MaxLengthFrame, FieldRules.MaxLength.Problem);
        _gate.Add(ErrorThresholdBox, ErrorThresholdFrame, FieldRules.ErrorThreshold.Problem);
        _gate.Add(StartNailBox, StartNailFrame, FieldRules.StartNail.Problem);
    }

    // The reason a value cannot be saved: the first field out of range (FieldGate), then the name of the result; null when every
    // value is acceptable.
    private string? Problem()
    {
        string? field = _gate.Check();
        if (field != null)
            return field + ".";
        // The name of the result: at most 256 bytes of UTF-8; an empty name is not stored (ADR 0028, point 2).
        if (Encoding.UTF8.GetByteCount(ResultNameBox.Text) > 256)
            return "Name of the result must be at most 256 bytes in UTF-8.";
        return null;
    }

    // The fill pattern saved: the one chosen for solid shapes, "none" for a photograph.
    private string FillPatternChosen() => VectorMode
        ? FillPatterns[Math.Clamp(FillPatternRadios.SelectedIndex, 0, FillPatterns.Length - 1)]
        : JobsEntry.NoFillPattern;

    private string AlgorithmChosen() => Algorithms[Math.Clamp(AlgorithmBox.SelectedIndex, 0, Algorithms.Length - 1)];

    // The parameters of the page as the project saves them (ADR 0025, 0026 and 0028). The page's own range checks are in
    // Problem(); the request as a whole is checked by loomora_path_validate (CurrentRefusal). The page has no weaving
    // strategy option: the path is always woven sequentially, the only order the backend computes, and compute_path.strategy
    // (a required member) is saved as such.
    private ComputePathParams PageParameters()
    {
        bool vector = VectorMode;
        // The spools chosen (none is an empty list).
        uint[] spools = SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(spool => spool.Id).ToArray();
        string? resultName = ResultNameBox.Text.Length == 0 ? null : ResultNameBox.Text;
        return new ComputePathParams(
            vector ? JobsEntry.ModeVector : JobsEntry.ModePhoto,
            AlgorithmChosen(),
            FillPatternChosen(),
            MaxLengthBox.Value, ErrorThresholdBox.Value,
            double.IsNaN(StartNailBox.Value) ? null : (uint)Math.Round(StartNailBox.Value),
            (int)Math.Round(LinesBox.Value),
            Resolutions[Math.Clamp(ResolutionBox.SelectedIndex, 0, Resolutions.Length - 1)],
            Engines[Math.Clamp(EngineBox.SelectedIndex, 0, Engines.Length - 1)], JobsEntry.Sequential,
            // The support, the layout and the image are those of the composition (saved in the job with it).
            SelectedComposition?.Frame, SelectedComposition?.Layout, SelectedComposition?.Image, spools, resultName,
            new HatchingParams(HatchAngleBox.Value, HatchStepBox.Value),
            new PolygonalParams(
                PolygonShapes[Math.Clamp(PolygonShapeBox.SelectedIndex, 0, PolygonShapes.Length - 1)], CellSizeBox.Value),
            new LeastSquaresParams(LambdaBox.Value, NonNegativeCheck.IsChecked == true),
            new MetaheuristicParams(
                Variants[Math.Clamp(MetaheuristicVariantRadios.SelectedIndex, 0, Variants.Length - 1)],
                (int)Math.Round(IterationsBox.Value)),
            (uint)Math.Round(SeedBox.Value),
            CompareCheck.IsChecked == true);
    }

    // Saves the parameters of the page when they are valid; true when they are saved (or already are). A value out of range
    // is not saved: the field keeps its value and is flagged, and the message gives the allowed range (FR-011).
    private async Task<bool> Save()
    {
        if (_loading || !Session.HasProject || Session.IsReadOnly || LinesBox == null || ProblemText == null)
            return false;
        string? problem = Problem();
        ProblemText.Text = problem == null ? string.Empty : problem + " It is not saved.";
        ProblemText.Visibility = problem == null ? Visibility.Collapsed : Visibility.Visible;
        if (problem != null)
            return false;

        (SessionResult result, string? refused) = await JobsEntry.SetComputePathAsync(Session, PageParameters());
        if (result.Succeeded)
            return true;
        if (!result.Cancelled)
        {
            string reason = refused ?? result.Reason;
            ProblemText.Text = reason + " It is not saved.";
            ProblemText.Visibility = Visibility.Visible;
            Notice.Error("Save the compute parameters", reason,
                         result.Unchanged.Length > 0 ? result.Unchanged : Unchanged, "Change the value, then try again.");
        }
        return false;
    }

    // The reason Start computation is refused for the page: its own range check, then the first refusal of
    // loomora_path_validate, verbatim (spec 006 D-UI2). Null when the request is valid. The project is read, not changed.
    private async Task<string?> CurrentRefusalAsync()
    {
        CompositionParams? composition = SelectedComposition;
        if (composition == null)
            return ChooseComposition;
        (string? request, string? refusal) = await Nails.WithRunNailsAsync(
            PathComputationSession.CompositionRequest(JobsEntry.RequestFor(PageParameters()), composition), composition,
            CancellationToken.None);
        return refusal ?? Problem() ?? (request == null ? null : await PathComputationSession.ValidateAsync(Session, request));
    }

    // 200 ms after the last change (spec 006 T063). Not during a run: Start is refused then.
    private void ScheduleValidation()
    {
        // The timer is created after InitializeComponent: a change raised while the XAML is parsed has nothing to schedule.
        if (_validateTimer == null || PathComputationSession.Shared.IsRunning)
            return;
        _validateTimer.Stop();
        _validateTimer.Start();
    }

    // The validation timer: the refusal is recomputed, and the page is updated only when it changed.
    private async void RunValidation()
    {
        if (!Session.HasProject || _loading)
            return;
        int ticket = ++_validationTicket;
        string? refusal = await CurrentRefusalAsync();
        if (ticket != _validationTicket || refusal == _refusal)
            return;
        _refusal = refusal;
        UpdateJob();
    }

    // ---- the computation: start, progress, preview and save ----

    // Start computation: the run of the job on the saved project, with the compute_path object as the request. An unsaved
    // finished computation is discarded only after the person confirmed it.
    private async void StartButton_Click(object sender, RoutedEventArgs e)
    {
        PathComputationSession job = PathComputationSession.Shared;
        if (job.HasJob && !job.IsRunning)
        {
            if (!await ConfirmDiscardAsync())
                return;
            job.Discard();
        }
        // The run reads the project as it stands, changes not yet saved included (Session/ProjectSession.Working.cs): the
        // parameters of the page are put in the project first, and the run does not start when they cannot be. A composition the
        // page chose by default is saved with the job here, so it stays chosen when another composition is added later.
        if (SelectedComposition != null && JobsEntry.ComputePathComposition(Session) != SelectedComposition.Id)
            await SaveCompositionChoiceAsync();
        if (!await Save())
        {
            UpdateJob();
            return;
        }
        CompositionParams? composition = SelectedComposition;
        if (composition == null)
        {
            UpdateJob();
            return;
        }
        (string? request, string? runRefusal) = await Nails.WithRunNailsAsync(
            PathComputationSession.CompositionRequest(JobsEntry.RequestJson(Session), composition), composition, CancellationToken.None);
        if (request == null)
        {
            _refusal = runRefusal;
            UpdateJob();
            return;
        }
        string? refusal = await job.StartAsync(Session, request, composition);
        // An engine refusal is shown under the engine control. Nothing starts, and Start stays enabled.
        if (refusal != null && PathComputationSession.IsEngineRefusal(refusal))
            _refusal = refusal;
        else if (refusal != null)
            ReadyText.Text = refusal;
        UpdateJob();
    }

    // Stop is enabled while a run is in progress. It ends the run after the line being drawn and keeps the lines, so the
    // person can save them: nothing is discarded, hence no confirmation (FR-007, SC-006).
    private void StopButton_Click(object sender, RoutedEventArgs e) => PathComputationSession.Shared.Stop();

    private void UpdateStop()
    {
        bool running = PathComputationSession.Shared.IsRunning;
        StopButton.IsEnabled = running;
        AutomationProperties.SetHelpText(StopButton, running
            ? "Stops the computation. The lines drawn so far are kept and can be saved."
            : "No computation is running.");
    }

    private async void SaveResultButton_Click(object sender, RoutedEventArgs e)
    {
        SessionResult result = await PathComputationSession.Shared.SaveAsync(Session, ResultNameBox.Text);
        if (!result.Succeeded && !result.Cancelled)
        {
            Notice.Error("Save the computation", result.Reason,
                         result.Unchanged.Length > 0 ? result.Unchanged : Unchanged, "Try again.");
        }
        UpdateJob();
    }

    // A ContentDialog cannot be shown twice at once: a second Start while the prompt is open keeps the computation, as Keep
    // does (the same rule as DependentsDialog). Showing it twice ends the application.
    private bool _discardOpen;

    private async Task<bool> ConfirmDiscardAsync()
    {
        if (_discardOpen)
            return false;
        _discardOpen = true;
        var dialog = new ContentDialog
        {
            Title = "Discard the unsaved computation?",
            Content = "The computation is not saved. Starting a new one discards it.",
            PrimaryButtonText = "Discard",
            CloseButtonText = "Keep",
            DefaultButton = ContentDialogButton.Close,
            XamlRoot = XamlRoot,
        };
        bool discard = await dialog.ShowAsync() == ContentDialogResult.Primary;
        _discardOpen = false;
        return discard;
    }

    // The progress of the job from the session's properties: the phase, the lines, the string, the error, the reason and
    // the resolution, and the progress bar.
    private void UpdateProgress()
    {
        if (ProgressPhaseText == null || LinesBox == null)
            return;
        PathComputationSession job = PathComputationSession.Shared;
        if (!job.HasJob)
        {
            ProgressPhaseText.Text = string.Empty;
            ProgressLinesText.Text = string.Empty;
            ProgressLengthText.Text = string.Empty;
            ProgressErrorText.Text = string.Empty;
            ProgressReasonText.Text = job.Error ?? string.Empty;
            ProgressLevelText.Text = string.Empty;
            ComputeProgress.Value = 0;
            return;
        }

        string lines = job.Lines.ToString("N0", CultureInfo.InvariantCulture);
        ProgressPhaseText.Text = job.Phase switch
        {
            PathComputationSession.PhasePrepare => "Preparing: checking the nails",
            PathComputationSession.PhaseRun => "Drawing: " + lines + " lines",
            PathComputationSession.PhaseFinished => "Finished",
            _ => "Stopped",
        };
        ProgressLinesText.Text = "Lines: " + lines;
        ProgressLengthText.Text = "String used: " + Math.Round(job.LengthMm).ToString("N0", CultureInfo.InvariantCulture) + " mm";
        ProgressErrorText.Text = "Error: " + job.ErrorPercent.ToString("0.0", CultureInfo.InvariantCulture) + " %";
        ProgressReasonText.Text = job.Error ?? StopText(job);

        int requested = Math.Clamp(ResolutionBox.SelectedIndex, 0, Resolutions.Length - 1);
        ProgressLevelText.Text = job.Level > requested
            ? "Lower resolution used: memory is limited"
            : "Resolution: " + Resolutions[Math.Clamp((int)job.Level, 0, Resolutions.Length - 1)].Replace('_', ' ');

        double total = double.IsNaN(LinesBox.Value) ? 0 : LinesBox.Value;
        ComputeProgress.Value = total > 0 ? Math.Min(100, 100 * job.Lines / total) : 0;
    }

    // The reason the run stopped (ui-compute-path.md); empty while it runs.
    private string StopText(PathComputationSession job)
    {
        if (job.IsRunning || job.Phase == PathComputationSession.PhasePrepare)
            return string.Empty;
        if (job.Phase == PathComputationSession.PhaseFinished && job.Lines == 0)
            return PathComputationSession.NoStringText(JobOpacity(job));
        return job.StopReason switch
        {
            1 => "Line limit reached",
            2 => "String limit reached",
            3 => "Error threshold reached",
            4 => "No line improves the image",
            5 => "Stopped by you",
            _ => string.Empty,
        };
    }

    private void Job_PropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        PathComputationSession job = PathComputationSession.Shared;
        if (job.IsRunning)
        {
            if (!_previewTimer.IsRunning)
                _previewTimer.Start();
        }
        else
        {
            // Once at the end of a run; when the job is dropped the image goes too.
            _previewTimer.Stop();
            _ = RefreshPreviewAsync();
        }
        UpdateProgress();
        // A run starts or ends: the editing controls follow it (FR-016), and ApplyState updates the job too.
        ApplyState();
    }

    // The preview is the stage of the composition chosen, read-only (CompositionStage.ShowAsync, as the Compute nails page shows
    // it): the support, the shape and the nails of its layout, the rulers and the image. Then the path of the job is drawn over
    // it (RefreshPreviewAsync). A call overtaken by a later one is dropped.
    private async Task UpdatePreviewAsync()
    {
        int ticket = ++_previewTicket;
        CompositionParams? composition = SelectedComposition;
        FrameInfo? frame = composition == null ? null : FrameOf(composition);
        // The stage takes the colour of the support first: its fill and its outline (DrawingStyle) are then those of the Nails stage.
        PathStage.SetSupportColour(frame?.Background);
        await CompositionStage.ShowAsync(PathStage, Session, frame,
                                         composition == null ? null : LayoutOf(composition),
                                         composition == null ? null : ImageOf(composition), composition,
                                         () => ticket == _previewTicket);
        if (ticket == _previewTicket)
            await RefreshPreviewAsync();
    }

    // The strings of the job drawn over the nails of its layout: the segments the core computes, in the order of its steps (the
    // strings drawn so far while a run goes on). Only for the composition the job was started for. A call while one is running
    // is done after it.
    private async Task RefreshPreviewAsync()
    {
        if (_previewBusy)
        {
            _previewAgain = true;
            return;
        }
        _previewBusy = true;
        try
        {
            PathComputationSession job = PathComputationSession.Shared;
            // A click on the drawing opens the viewer only once the job is finished: the drawing at computation size is the whole path.
            PathStage.CanOpenPath = job.IsDone;
            CompositionParams? composition = SelectedComposition;
            (double Ax, double Ay, double Bx, double By)[]? segments = await job.SegmentsAsync();
            LayoutInfo? layout = composition == null ? null : LayoutOf(composition);
            if (segments == null || layout == null || job.JobComposition != composition?.Id)
            {
                PathStage.SetPath(null);
                FollowPathLayer(null, 0);
                return;
            }
            PathStage.SetPath(PathViewOf(job, segments));
            FollowPathLayer(job.JobComposition, segments.Length);
        }
        finally
        {
            _previewBusy = false;
            if (_previewAgain)
            {
                _previewAgain = false;
                _ = RefreshPreviewAsync();
            }
        }
    }

    // A click on the drawing of the path opens the path viewer: the drawing at the computation size (its PNG, from the job), over the
    // window. The download of the viewer saves that PNG. A finished job only (CanOpenPath).
    private async void PathStage_PathOpened(object? sender, EventArgs e)
    {
        byte[]? png = await PathComputationSession.Shared.CanvasPngAsync();
        if (png == null)
        {
            ShellWindow.Current?.Notify("The drawing at computation size could not be made.");
            return;
        }
        ShellWindow.Current?.Viewer.Show(png, () => SavePathPngAsync(png));
    }

    // Saves the drawing at the computation size as a PNG, at the path the user picks.
    private async Task SavePathPngAsync(byte[] png)
    {
        nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
        string? path = await Pickers.PickSaveFileAsync(handle, UnsavedPrompt.SuggestedFileName(ResultNameBox.Text) + "-path",
                                                       "PNG image", ".png");
        if (path == null)
            return; // a cancelled picker is not an error
        try
        {
            await File.WriteAllBytesAsync(path, png);
            ShellWindow.Current?.Notify("The drawing at computation size is saved: " + path);
        }
        catch (IOException e)
        {
            ShellWindow.Current?.Notify("The drawing could not be saved to " + path + ": " + e.Message);
        }
    }

    // The spool the job takes, or null when the job has none or the spool is gone from the project.
    private SpoolRecord? JobSpoolRecord(PathComputationSession job)
    {
        uint? spoolId = job.JobSpool;
        return spoolId is { } id ? SpoolItems.Read(Session).FirstOrDefault(record => record.Id == id) : null;
    }

    // The opacity of the spool the job takes, or null when it is unknown.
    private double? JobOpacity(PathComputationSession job) => PathComputationSession.OpacityOf(JobSpoolRecord(job));

    // The path of the job as the stage draws it: its strings, the colour and the opacity of its spool, and its level and canvas as the
    // job's progress reports them. Until a canvas is known, the diameter of its spool gives the canvas.
    private PathView PathViewOf(PathComputationSession job, IReadOnlyList<(double Ax, double Ay, double Bx, double By)> strings)
    {
        SpoolRecord? spool = JobSpoolRecord(job);
        (uint Width, uint Height)? canvas = null;
        if (job.CanvasWidth > 0 && job.CanvasHeight > 0)
            canvas = (job.CanvasWidth, job.CanvasHeight);
        return new PathView(strings, spool?.Colour, PathComputationSession.OpacityOf(spool),
                            spool?.DiameterMm ?? 0, (int)job.Level, canvas);
    }

    // The layer runs over the lines of the path shown: its maximum is their number. A new path (none shown before, or another
    // composition) starts at its last line, so that all of it is shown. During a run the layer follows the end of a growing path
    // while it is there; a line the owner moved to is kept. Without a path (0 lines) the slider runs over the lines of the job.
    private void FollowPathLayer(uint? composition, int lines)
    {
        if (lines < 1)
        {
            _pathLines = 0;
            _pathComposition = null;
            UpdateLayer();
            return;
        }
        bool newPath = _pathLines == 0 || composition != _pathComposition;
        bool atEnd = LayerSlider.Value >= LayerSlider.Maximum;
        _pathLines = lines;
        _pathComposition = composition;
        UpdateLayer();
        if (newPath || atEnd)
            LayerSlider.Value = lines;
    }

    private ImageItem? ImageOf(CompositionParams composition) => _images.FirstOrDefault(image => image.Id == composition.Image);

    // ---- the job summary ----

    // Shows the job built from the choices and what is missing, why Start computation is disabled (its reason is shown
    // under the button), and the state of Save computation.
    private void UpdateJob()
    {
        if (CompositionBox == null || SpoolPicker == null || SourceText == null
            || NailsText == null || StartButton == null || SaveResultButton == null || ReadyText == null
            || ResultNameBox == null)
            return;

        CompositionParams? composition = SelectedComposition;
        FrameInfo? support = composition == null ? null : FrameOf(composition);
        LayoutInfo? layout = composition == null ? null : LayoutOf(composition);
        List<string> spools = SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(spool => spool.Name).ToList();

        SourceText.Text = composition == null ? "No composition chosen"
            : "Image: " + (_images.FirstOrDefault(image => image.Id == composition.Image)?.Name ?? "Image " + composition.Image);

        string? reason = !Session.HasProject ? NoProjectReason
            : composition == null ? ChooseComposition
            : StartRefusal();
        StartButton.IsEnabled = reason == null;
        ReadyText.Text = reason ?? string.Empty;
        AutomationProperties.SetHelpText(StartButton, reason ?? "Starts the computation of the path with the chosen inputs.");

        PathComputationSession job = PathComputationSession.Shared;
        string? saveReason = SaveRefusal(job);
        SaveResultButton.IsEnabled = saveReason == null;
        AutomationProperties.SetHelpText(SaveResultButton, saveReason ?? "Saves the computation as a result of the project.");

        string type = VectorMode ? "solid shapes" : SolidImage ? "solid shapes, computed as a photograph" : "photograph";
        JobText.Text = reason == null
            ? "Job: " + (composition?.Name ?? string.Empty) + " (" + type + ") on " + (support?.Name ?? string.Empty)
              + " with " + (layout?.Name ?? string.Empty) + ", and " + string.Join(", ", spools) + "."
            : "Choose a composition and the spools to build the job.";

        NailsText.Text = layout == null || support == null
            ? "Nails: from the nail layout, on the support."
            : "Nails: " + layout.NailCount + " on " + support.Name + ".";
        UpdateStringDiameter();
        UpdateEngine();
        ScheduleValidation();
    }

    // The string diameter comes from the chosen spools: one line per spool, its name and its diameter as the Spools page
    // shows it. With no spool chosen, the line says what to do.
    private void UpdateStringDiameter()
    {
        if (StringDiameterText == null || SpoolPicker == null)
            return;
        var lines = new List<string>();
        foreach (SpoolItem spool in SpoolPicker.SelectedItems.OfType<SpoolItem>())
            lines.Add(spool.Name + ": " + spool.Record.DiameterMm.ToString("0.0##", CultureInfo.InvariantCulture) + " mm");
        StringDiameterText.Text = lines.Count == 0
            ? "Choose a spool: the string diameter comes from it."
            : string.Join(Environment.NewLine, lines);
    }

    // Why a run cannot start from the page's own state; null when it can (the backend checks the inputs too).
    private string? StartRefusal()
    {
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (PathComputationSession.Shared.IsRunning)
            return "A computation is already running";
        if (SpoolPicker.Items.Count == 0)
            return "Add a spool first";
        // A saved value this version does not deliver: Start stays disabled, and the value stays as it is in the project.
        List<string> undelivered = UndeliveredChoices();
        if (undelivered.Count > 0)
            return "This saved value is not available in this version: " + string.Join(", ", undelivered) + ".";
        // The page's range check and the first refusal of loomora_path_validate, verbatim (spec 006 D-UI2). An engine refusal
        // is shown under the engine control instead, and Start stays enabled.
        if (_refusal == null || PathComputationSession.IsEngineRefusal(_refusal))
            return null;
        return _refusal;
    }

    // The values the page shows that this version does not deliver (FR-018): a least squares or metaheuristic algorithm and
    // the comparison. They come from the saved project only (the controls for them are disabled).
    private List<string> UndeliveredChoices()
    {
        var names = new List<string>();
        if (AlgorithmBox.SelectedIndex == 1)
            names.Add("algorithm least squares");
        else if (AlgorithmBox.SelectedIndex == 2)
            names.Add("algorithm metaheuristic");
        if (CompareCheck.IsChecked == true)
            names.Add("comparison of the weaving orders");
        return names;
    }

    // Why the result cannot be saved; null when it can.
    private string? SaveRefusal(PathComputationSession job)
    {
        if (!Session.HasProject)
            return NoProjectReason;
        if (!job.IsDone)
            return "Run the computation first";
        if (job.Lines == 0)
            return "Nothing to save: no line was drawn";
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (ResultNameBox.Text.Length == 0)
            return "Type a name for the result";
        return null;
    }

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 32 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 28;
        ParamsColumn.Width = twoColumns ? new Microsoft.UI.Xaml.GridLength(1, Microsoft.UI.Xaml.GridUnitType.Star) : new Microsoft.UI.Xaml.GridLength(0);
        Grid.SetColumn(ParamsPanel, twoColumns ? 1 : 0);
        Grid.SetRow(ParamsPanel, twoColumns ? 0 : 1);
    }
}
