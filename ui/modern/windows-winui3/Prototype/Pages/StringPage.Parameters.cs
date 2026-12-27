// The Parameters sub-tab of the String editor (contracts/ui.md section 4): the compute parameters of the String, with the same members,
// ranges, defaults and rules as the Compute path page had. The values are stored in the String when the editor is saved, not when a
// control changes. A new String takes the lines and the maximum length the core gives (JobsEntry.StringDefaultsOf).
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // The tokens of the closed lists of the compute object (ADR 0025 and 0026), in the order of the XAML items.
    private static readonly string[] FillPatterns = { "hatching", "triangulation", "polygonal_patterns", "eulerian_path" };
    private static readonly string[] Algorithms = { JobsEntry.Greedy, JobsEntry.LeastSquares, JobsEntry.Metaheuristic };
    private static readonly string[] Resolutions = { JobsEntry.StandardResolution, "high_quality", "low_memory" };
    private static readonly string[] Engines = { JobsEntry.AutoEngine, "cpu", "gpu" };
    private static readonly string[] PolygonShapes = { "squares", "diamonds", "honeycomb" };
    private static readonly string[] Variants = { JobsEntry.GeneticVariant, "simulated_annealing" };

    // The name of the result of a String that holds none.
    private const string DefaultResultName = "New path";

    // The image type of an image (images.<id>.adjustments.type) that is a solid-shapes image.
    private const string SolidShapesType = "solid_shapes";

    // The text of the graphics card item until the backend answers (GpuInfo.Checked).
    private const string CheckingGpu = "Checking the graphics card...";

    // The vector mode (spec 006 FR-018, delivered by spec 010, ADR 0037 point 3): a solid-shapes image is computed in the
    // vector mode with its fill pattern. Set to false to compute such an image as a photograph again.
    private const bool VectorDelivered = true;

    // Regularisation lambda: its spin step is the SmallChange of the field (0.01), redone in decimal (see SpinStep).
    private readonly SpinStep _lambdaStep = new SpinStep(0.01m, 0.1);

    // The number fields of the parameters and their rules (FieldRules): a value out of range is flagged and not saved.
    private readonly FieldGate _gate = new FieldGate();

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    // True when the image of the String is a solid-shapes image, which computes in the vector mode.
    private bool SolidImage => _imageId is uint image && JobsEntry.ImageType(Session, image) == SolidShapesType;

    // A vector run draws the motif of a fixed nail set, so a String with an anchored set runs in the photographic mode: the core
    // refuses a vector run with anchored nails (c_api_path.cpp, check_vector_run).
    private bool VectorMode => VectorDelivered && SolidImage && _anchoredSetId == null;

    // The controls whose value is the person's choice: disabled while there is no project or the project is light.
    private IEnumerable<Control> EditingControls() => new Control[]
    {
        ResultNameBox, NameBox, SupportBox, FixedSetBox, AnchoredSetBox, ImageBox, ImageXBox, ImageYBox, SizeSlider, SpoolPicker, OpacityBox, FillPatternRadios, HatchAngleBox,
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

    // The control is disabled with the editing reason, else with its own reason (ownReason), else enabled.
    private static void ApplyEditing(Control control, string normalHelp, string? ownReason)
    {
        string? reason = EditingReason() ?? ownReason;
        control.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(control, reason ?? normalHelp);
    }

    private void ShowParameterValues(ComputePathParams p, string resultName)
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
        ResultNameBox.Text = string.IsNullOrEmpty(resultName) ? DefaultResultName : resultName;
        LinesBox.Value = p.LineCount;
        MaxLengthBox.Value = p.MaxLengthM;
        ErrorThresholdBox.Value = p.ErrorThresholdPct;
        StartNailBox.Value = p.StartNail.HasValue ? p.StartNail.Value : double.NaN;
        ResolutionBox.SelectedIndex = Math.Max(0, Array.IndexOf(Resolutions, p.Resolution));
        EngineBox.SelectedIndex = Math.Max(0, Array.IndexOf(Engines, p.Engine));
        UpdateCompare();
    }

    // ---- the parameters ----

    private void FillPattern_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateFillPattern();
        ParameterChanged();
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
        ParameterChanged();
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
        ParameterChanged();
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
        ParameterChanged();
    }

    private void SavedNumber_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ParameterChanged();
    }

    private static Visibility Show(bool visible)
    {
        return visible ? Visibility.Visible : Visibility.Collapsed;
    }

    // The layer slider runs from 0 to the number of lines.
    private void LinesBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        UpdateLayer();
        ParameterChanged();
    }

    // The layer shows the strings up to its line (JobStage.SetStringLines); 0 shows none.

    private void Lambda_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        _lambdaStep.Changed(sender);
        ParameterChanged();
    }

    // The check boxes of the parameters are saved as they are ticked.
    private void SavedToggle_Click(object sender, RoutedEventArgs e)
    {
        ParameterChanged();
    }

    // Comparing shows the sequential and the interleaved previews side by side, and is saved.
    private void CompareCheck_Click(object sender, RoutedEventArgs e)
    {
        UpdateCompare();
        ParameterChanged();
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

    // The reason the String cannot be saved: the first field out of range (FieldGate), then the name of the result. Null when
    // every value is acceptable. The opacity is not a member of the String (it is saved in its spool), so it is not part of this.
    private string? StringProblem()
    {
        string? field = _gate.Check();
        if (field != null)
            return field + ".";
        // The name of the result: at most 256 bytes of UTF-8; an empty name is not stored (ADR 0028, point 2).
        if (Encoding.UTF8.GetByteCount(ResultNameBox.Text) > 256)
            return "Name of the result must be at most 256 bytes in UTF-8.";
        return null;
    }

    // The reason the parameters are not valid: the opacity first, then the String. Start needs valid parameters, so it is
    // refused with the opacity too. Shown as the text of the Parameters sub-tab.
    private string? Problem() => OpacityProblem() ?? StringProblem();

    // The opacity of the first spool chosen, from 0.001 to 1. A value out of range is framed, and its message is returned with a
    // period. A hidden field (no spool chosen) is not checked.
    private string? OpacityProblem()
    {
        string? problem = OpacityFrame.Visibility == Visibility.Visible ? FieldRules.Opacity.Problem(OpacityBox.Value) : null;
        FieldGate.Mark(OpacityBox, OpacityFrame, problem);
        return problem == null ? null : problem + ".";
    }

    // Shows the problem of Problem() as the text of the Parameters sub-tab (string.problem-text), collapsed when there is none.
    private void ShowProblem()
    {
        string problem = Problem() ?? string.Empty;
        ProblemText.Text = problem;
        ProblemText.Visibility = VisibleIf(problem.Length > 0);
    }

    // The fill pattern saved: the one chosen for solid shapes, "none" for a photograph.
    private string FillPatternChosen() => VectorMode
        ? FillPatterns[Math.Clamp(FillPatternRadios.SelectedIndex, 0, FillPatterns.Length - 1)]
        : JobsEntry.NoFillPattern;

    private string AlgorithmChosen() => Algorithms[Math.Clamp(AlgorithmBox.SelectedIndex, 0, Algorithms.Length - 1)];

    // Shows the stored parameters of a String (or the defaults of a new one), without any change event.
    private void ShowStringValues(ComputePathParams compute, string resultName)
    {
        Quietly(() => ShowParameterValues(compute, resultName));
        ShowParameterControls();
    }

    // Sets the controls that depend on the image and on the chosen values: the panels of the image type, the fill, the algorithm,
    // the engine, the compare check, and the layer of the run.
    private void ShowParameterControls()
    {
        ShowImagePanels();
        UpdateFillPattern();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateCompare();
        UpdateLayer();
    }

    // A new String takes the lines and the maximum length the core gives for it (JobsEntry.StringDefaultsOf). The core gives none
    // while the String has no spool, support or nail source: the fields then stay empty, and Start is refused.
    private void ShowCoreDefaults()
    {
        (double? maxLength, int? lines) = JobsEntry.StringDefaultsOf(Session, CurrentString());
        Quietly(() =>
        {
            MaxLengthBox.Value = maxLength is double length ? length : double.NaN;
            LinesBox.Value = lines is int count ? count : double.NaN;
        });
    }

    // A saved String that holds no line count or no maximum length shows the core's default for each of them, as a new String does.
    // Without an editor (a light project) the default is empty, as it is for a String with no spool.
    private void ShowMissingCoreDefaults(StringParams stored, bool editorReady)
    {
        bool holdsLength = JobsEntry.HoldsComputeMember(Session, stored.Id, "max_length_m");
        bool holdsLines = JobsEntry.HoldsComputeMember(Session, stored.Id, "line_count");
        if (holdsLength && holdsLines)
            return;
        (double? maxLength, int? lines) = editorReady
            ? JobsEntry.StringDefaultsOf(Session, CurrentString())
            : ((double?)null, (int?)null);
        Quietly(() =>
        {
            if (!holdsLength)
                MaxLengthBox.Value = maxLength is double length ? length : double.NaN;
            if (!holdsLines)
                LinesBox.Value = lines is int count ? count : double.NaN;
        });
    }

    // A value of a number field as the compute object takes it: an empty field is 0, which the core refuses.
    private static double DoubleOf(double value) => double.IsNaN(value) ? 0 : value;

    private static int IntOf(double value) => double.IsNaN(value) ? 0 : (int)Math.Round(value);

    // The parameters of the page as the compute object stores them (ADR 0025, 0026 and 0028). The page's range checks are in Problem();
    // the whole String is checked by the core. The path is always woven sequentially, the only order the backend computes.
    private ComputePathParams PageParameters() => new ComputePathParams(
        VectorMode ? JobsEntry.ModeVector : JobsEntry.ModePhoto,
        AlgorithmChosen(),
        FillPatternChosen(),
        DoubleOf(MaxLengthBox.Value), DoubleOf(ErrorThresholdBox.Value),
        double.IsNaN(StartNailBox.Value) ? null : (uint)Math.Round(StartNailBox.Value),
        IntOf(LinesBox.Value),
        Resolutions[Math.Clamp(ResolutionBox.SelectedIndex, 0, Resolutions.Length - 1)],
        Engines[Math.Clamp(EngineBox.SelectedIndex, 0, Engines.Length - 1)], JobsEntry.Sequential,
        new HatchingParams(DoubleOf(HatchAngleBox.Value), DoubleOf(HatchStepBox.Value)),
        new PolygonalParams(
            PolygonShapes[Math.Clamp(PolygonShapeBox.SelectedIndex, 0, PolygonShapes.Length - 1)], DoubleOf(CellSizeBox.Value)),
        new LeastSquaresParams(DoubleOf(LambdaBox.Value), NonNegativeCheck.IsChecked == true),
        new MetaheuristicParams(
            Variants[Math.Clamp(MetaheuristicVariantRadios.SelectedIndex, 0, Variants.Length - 1)],
            IntOf(IterationsBox.Value)),
        (uint)Math.Round(DoubleOf(SeedBox.Value)),
        CompareCheck.IsChecked == true);

    // The String of the editor as the core stores it. A choice that is not made is 0, which the core keeps as an incomplete String.
    private StringParams CurrentString() => new StringParams(_stringId ?? 0, NameBox.Text, SupportOrZero, _fixedSetId,
        _anchoredSetId, ImageOrZero, _placement, _spools, PageParameters(), ResultNameBox.Text);

    // A change of a parameter. The String is saved when its sub-tab or the editor changes, not at each change.
    private void ParameterChanged()
    {
        if (_loading)
            return;
        ApplyState();
    }

    // Saves the String of the editor through the core check (JobsEntry.SaveStringAsync). Returns true when it is saved, and
    // false with the reason shown when the core refuses it or the page holds a value out of range.
    private async Task<bool> SaveAsync()
    {
        string? problem = StringProblem();
        if (problem != null)
        {
            ShowRefusal(SaveFailed(problem));
            return false;
        }
        (SessionResult result, string? refused, uint? id) = await JobsEntry.SaveStringAsync(Session, CurrentString());
        if (result.Succeeded)
        {
            _stringId = id ?? _stringId;
            _strings = JobsEntry.Strings(Session);
            ShowRefusal(null);
            return true;
        }
        if (!result.Cancelled)
        {
            string reason = refused ?? result.Reason;
            ShowRefusal(SaveFailed(reason));
            Notice.Error("Save the String", reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                         "Change the String, then try again.");
        }
        return false;
    }

    // The editing controls: disabled with the reason as help text while there is no project or the project is light (read-only)
    // or a run is in progress, and enabled otherwise.
    private void ApplyEditableState()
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
                // The fixed nail set dropdown gives its placeholder reason as help text too, so assistive tools read it.
                string normalHelp = control == FixedSetBox ? (FixedSetReason() ?? help) : help;
                ApplyEditing(control, normalHelp, NailSetReason(control));
            }
        }
    }

    // The reason a nail source dropdown is disabled, null for the other controls and for a dropdown that can be chosen.
    private string? NailSetReason(Control control) =>
        control == FixedSetBox ? FixedSetDisabledReason() : control == AnchoredSetBox ? AnchoredSetReason() : null;

    // The reason the String cannot run, from the page's own range check, then the first refusal of loomora_path_validate for the
    // stored String, verbatim (spec 006 D-UI2). The core checks the saved String only: an unsaved edit is checked when Start saves
    // it. A new String has nothing stored yet, so only the page's check applies. Null when valid. The project is read, not changed.
    private async Task<string?> CurrentRefusalAsync()
    {
        string? problem = Problem();
        if (problem != null)
            return problem;
        StringParams? stored = JobsEntry.Strings(Session).FirstOrDefault(item => item.Id == _stringId);
        if (stored == null)
            return null;
        return await PathComputationSession.ValidateAsync(Session, JobsEntry.RequestFor(stored));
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
        if (!_editing || !Session.HasProject || _loading)
            return;
        int ticket = ++_validationTicket;
        string? refusal = await CurrentRefusalAsync();
        if (ticket != _validationTicket || refusal == _refusal)
            return;
        _refusal = refusal;
        UpdateJob();
    }

}
