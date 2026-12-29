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
using System.Text.Json.Nodes;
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
    private static readonly string[] Algorithms = { JobsEntry.Greedy, JobsEntry.LeastSquares, JobsEntry.Metaheuristic };
    private static readonly string[] Resolutions = { JobsEntry.StandardResolution, "high_quality", "low_memory" };
    private static readonly string[] Engines = { JobsEntry.AutoEngine, "cpu", "gpu" };
    private static readonly string[] Variants = { JobsEntry.GeneticVariant, "simulated_annealing" };

    // The weaving strategies, in the order of the radio buttons. Interleaved takes two or more spools.
    private const string InterleavedStrategy = "interleaved";
    private static readonly string[] Strategies = { JobsEntry.Sequential, InterleavedStrategy };

    // The name of the result of a String that holds none.
    private const string DefaultResultName = "New path";

    // The image type of an image (images.<id>.adjustments.type) that is a solid-shapes image.
    private const string SolidShapesType = "solid_shapes";

    // The text of the graphics card item until the backend answers (GpuInfo.Checked).
    private const string CheckingGpu = "Checking the graphics card...";

    // The vector mode (spec 006 FR-018, delivered by spec 010, ADR 0037 point 3): a solid-shapes image whose set has a motif
    // is computed in the vector mode with the pattern of the motif. Set to false to compute such an image as a photograph again.
    private const bool VectorDelivered = true;

    // The number fields of the parameters and their rules (FieldRules): a value out of range is flagged and not saved.
    private readonly FieldGate _gate = new FieldGate();

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    // The maximum length (m) and the line count the person typed on a new String. Null for a field the person never typed.
    private double? _typedMaxLengthM;
    private double? _typedLines;

    // True when the image of the String is a solid-shapes image, which computes in the vector mode.
    private bool SolidImage => _imageId is uint image && JobsEntry.ImageType(Session, image) == SolidShapesType;

    // The motif of the anchored set of the String, null when it has none (a photograph).
    private JsonObject? AnchoredMotif => JobsEntry.SetMotifOf(Session, _anchoredSetId);

    // A String whose anchored set has a motif is a vector run of a solid-shapes image: its fill is the pattern of that motif.
    private bool VectorMode => VectorDelivered && SolidImage && AnchoredMotif != null;

    // The controls whose value is the person's choice: disabled while there is no project or the project is light.
    private IEnumerable<Control> EditingControls() => new Control[]
    {
        ResultNameBox, NameBox, SupportBox, FixedSetBox, AnchoredSetBox, ImageBox, ImageXBox, ImageYBox, SizeSlider, SpoolPicker, OpacityBox,
        SpoolOrderList,
        AlgorithmBox, LambdaBox, NonNegativeCheck, MetaheuristicVariantRadios, WeavingRadios,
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
        AlgorithmBox.SelectedIndex = Math.Max(0, Array.IndexOf(Algorithms, p.Algorithm));
        LambdaBox.Value = p.LeastSquares.RegularisationLambda;
        NonNegativeCheck.IsChecked = p.LeastSquares.NonNegative;
        MetaheuristicVariantRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Variants, p.Metaheuristic.Variant));
        WeavingRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Strategies, p.Strategy));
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

    // A vector run says where its fill comes from and which pattern it is, in one line of the page's text style.
    private void ShowVectorFill()
    {
        if (VectorFillText == null)
            return;
        bool vector = VectorMode;
        VectorFillText.Text = vector
            ? "The fill comes from the motif of the anchored nail set: " + PatternName(ImagesPage.MotifPatternOf(AnchoredMotif)) + "."
            : string.Empty;
        VectorFillText.Visibility = Show(vector);
    }

    // The name of a motif pattern token, as the Anchored nails tab names its patterns.
    private static string PatternName(string token) => token switch
    {
        "hatching" => "Hatching",
        "triangulation" => "Triangulation",
        "polygonal_patterns" => "Polygonal patterns",
        "eulerian_path" => "Eulerian path",
        _ => token,
    };

    // Photographs show the algorithms; a vector run shows neither.
    private void ShowImagePanels()
    {
        if (PhotoPanel == null || AlgorithmParamsPanel == null)
            return;
        bool solid = VectorMode;
        PhotoPanel.Visibility = Show(!solid);
        AlgorithmParamsPanel.Visibility = Show(!solid);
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
        if (!_loading)
            _typedLines = LinesBox.Value;
        UpdateLayer();
        ParameterChanged();
    }

    // The maximum length the person types is kept when the core defaults change (ShowCoreDefaults).
    private void MaxLengthBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (!_loading)
            _typedMaxLengthM = MaxLengthBox.Value;
        ParameterChanged();
    }

    // The layer shows the strings up to its line (JobStage.SetStringLines); 0 shows none.

    private void Lambda_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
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
        if (CompareCheck == null || ComparePreviews == null)
            return;
        ComparePreviews.Visibility = Show(CompareCheck.IsChecked == true);
    }

    // ---- the weaving strategy ----

    // The strategy is chosen with two or more spools. Below that the group is hidden.
    internal static bool WeavingShown(int spools) => spools >= 2;

    // The strategy a String stores: the chosen interleaved order with two or more spools, else sequential.
    internal static string StrategyOf(int spools, string chosen) =>
        WeavingShown(spools) && chosen == InterleavedStrategy ? InterleavedStrategy : JobsEntry.Sequential;

    // The strategy of the String, from the radio button chosen. The choice is kept while the group is hidden.
    private string StrategyChosen() =>
        StrategyOf(_spools.Count, Strategies[Math.Clamp(WeavingRadios.SelectedIndex, 0, Strategies.Length - 1)]);

    // The group shows with two or more spools.
    private void ShowWeaving() => WeavingRadios.Visibility = Show(WeavingShown(_spools.Count));

    // ---- saving ----

    // The number fields and their rules. Both algorithm objects are saved whichever algorithm is chosen, so their fields are checked
    // even when their panel is hidden.
    private void RegisterFields()
    {
        _gate.Add(LambdaBox, LambdaFrame, FieldRules.Lambda.Problem, () => true);
        _gate.Add(IterationsBox, IterationsFrame, FieldRules.Iterations.Problem, () => true);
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
        ShowVectorFill();
        ShowStartNail();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateCompare();
        UpdateLayer();
    }

    // An anchored set takes no start nail: its box shows empty, and the typed value is not kept for a fixed set chosen later.
    private void ShowStartNail()
    {
        if (StringNailRules.StartNailReason(CurrentNailChoice()) != null)
            Quietly(() => StartNailBox.Value = double.NaN);
    }

    // A new String takes the lines and the maximum length the core gives for it (JobsEntry.StringDefaultsOf). The core gives none
    // while the String has no spool, support or nail source: the fields then stay empty, and Start is refused. A value the person
    // typed stays (FieldAfterDefaults).
    private void ShowCoreDefaults()
    {
        (double? maxLength, int? lines) = JobsEntry.StringDefaultsOf(Session, CurrentString());
        Quietly(() =>
        {
            MaxLengthBox.Value = FieldAfterDefaults(_typedMaxLengthM, maxLength);
            LinesBox.Value = FieldAfterDefaults(_typedLines, lines);
        });
    }

    // The value a new String's field shows once the core defaults are read: the typed value stays, a field the person never typed
    // (null) takes the core default, and a field with no core default is empty (NaN).
    internal static double FieldAfterDefaults(double? typed, double? coreDefault) => typed ?? coreDefault ?? double.NaN;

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
    // the whole String is checked by the core.
    private ComputePathParams PageParameters() => new ComputePathParams(
        VectorMode ? JobsEntry.ModeVector : JobsEntry.ModePhoto,
        AlgorithmChosen(),
        DoubleOf(MaxLengthBox.Value), DoubleOf(ErrorThresholdBox.Value),
        StringNailRules.StartNailOf(CurrentNailChoice(),
                                    double.IsNaN(StartNailBox.Value) ? null : (uint)Math.Round(StartNailBox.Value)),
        IntOf(LinesBox.Value),
        Resolutions[Math.Clamp(ResolutionBox.SelectedIndex, 0, Resolutions.Length - 1)],
        Engines[Math.Clamp(EngineBox.SelectedIndex, 0, Engines.Length - 1)], StrategyChosen(),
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
        (SessionResult result, string? refused, uint? id) =
            await AfterAnchoredRunsAsync(() => JobsEntry.SaveStringAsync(Session, CurrentString()));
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
                ApplyEditing(control, normalHelp, NailReason(control));
            }
        }
        ShowMoveButtons(); // the move buttons follow the same editing state
    }

    // The reason a nail source dropdown or the start nail is disabled, null for the other controls and for one that can be used.
    private string? NailReason(Control control) => control == FixedSetBox ? FixedSetDisabledReason()
        : control == AnchoredSetBox ? AnchoredSetReason()
        : control == StartNailBox ? StringNailRules.StartNailReason(CurrentNailChoice())
        : null;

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
        return await PathComputationSession.ValidateAsync(Session, JobsEntry.RequestFor(Session, stored));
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
