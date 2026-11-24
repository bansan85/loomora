// The Compute path page (spec 004, T087), bound to the project. The image, the support, the nail layout and the spools
// are the project's own items (the session's). The parameters that have a member in x-loomora/jobs.json (compute_path,
// ADR 0025 and 0026: mode, algorithm, fill pattern, number of lines, maximum string length, error threshold, start
// nail, transparency, string diameter, contrast, resolution, engine, weaving strategy) are edited here, validated the
// way the backend validates them and saved through Session/JobsEntry.cs, so that they survive a save and a restart.
// "Start computation", "Stop" and "Save result" are disabled with their reason from Session/Unavailable.cs
// ("compute.start"): the path computation algorithms are not available in this version. A light project is
// read-only (Session/ReadOnly.cs).
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// A nail layout in the layout combo box: its name, its number of nails and the outline of its support.
internal sealed class LayoutChoice
{
    internal LayoutChoice(LayoutInfo info, FrameInfo? frame)
    {
        Info = info;
        Thumbnail = Previews.OutlineDots(frame?.Outline, 48);
    }

    public LayoutInfo Info { get; }

    public string Name => Info.Name;

    public string Summary => Info.NailCount + (Info.NailCount == 1 ? " nail" : " nails");

    public Geometry Thumbnail { get; }

    // The name, which is what assistive technology reads for the item.
    public override string ToString() => Name;
}

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the job; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string Unchanged = "The project is unchanged.";

    // The tokens of the closed lists of compute_path (ADR 0025 and 0026), in the order of the XAML items.
    private static readonly string[] FillPatterns = { "hatching", "triangulation", "polygonal_patterns", "eulerian_path" };
    private static readonly string[] Algorithms = { JobsEntry.Greedy, JobsEntry.LeastSquares, JobsEntry.Metaheuristic };
    private static readonly string[] Resolutions = { JobsEntry.StandardResolution, "high_quality", "low_memory" };
    private static readonly string[] Engines = { JobsEntry.AutoEngine, "cpu", "gpu" };

    private static ProjectSession Session => ProjectState.Session;

    // Edit of the image for this job only. It resets when the image or the layout changes.
    private ImageEdit _jobEdit = ImageEdit.None;

    // Regularisation lambda: its spin step is the SmallChange of the field (0.01), redone in decimal (see SpinStep).
    private readonly SpinStep _lambdaStep = new SpinStep(0.01m, 0.1);

    // True while the page sets its controls from the project, so that their events save nothing. It starts true: the
    // events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // True while the page itself sets the weaving radio buttons (a single spool shows Sequential).
    private bool _forcing;

    // The weaving strategy the person chose (the radio buttons show Sequential when fewer than two spools are chosen).
    private string _strategy = JobsEntry.Sequential;

    // The session handles the controls were last loaded for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    private IReadOnlyList<FrameInfo> _frames = Array.Empty<FrameInfo>();
    private IReadOnlyList<LayoutInfo> _layouts = Array.Empty<LayoutInfo>();

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            Refresh();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;

        // The computation is unavailable in this version: these buttons are disabled, with the reason, and never enabled.
        Unavailable.Apply(StartButton, "compute.start");
        Unavailable.Apply(StopButton, "compute.start");
        Unavailable.Apply(SaveResultButton, "compute.start");

        foreach (Control control in EditingControls())
            _helps[control] = AutomationProperties.GetHelpText(control);

        UpdatePictureType();
        UpdateFillPattern();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateLayer();
        UpdateCompare();
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        ApplyState();
    }

    // The controls whose value is the person's choice: disabled while there is no project or the project is light.
    private IEnumerable<Control> EditingControls() => new Control[]
    {
        ResultNameBox, ImageBox, SupportBox, LayoutBox, SpoolPicker, PictureTypeRadios, FillPatternRadios, HatchAngleBox,
        HatchStepBox, PolygonShapeBox, CellSizeBox, AlgorithmBox, SeedBox, LinesBox, MaxLengthBox, ErrorThresholdBox,
        StartNailBox, TransparencyBox, StringDiameterBox, ContrastBox, ResolutionBox, EngineBox,
    };

    private ImageItem? SelectedImage => ImageBox.SelectedItem as ImageItem;

    private LayoutChoice? SelectedLayout => LayoutBox.SelectedItem as LayoutChoice;

    private FrameInfo? SelectedFrame => SupportBox.SelectedItem as FrameInfo;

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
            uint? imageId = reload ? null : SelectedImage?.Id;
            uint? frameId = reload ? null : SelectedFrame?.Id;
            uint? layoutId = reload ? null : SelectedLayout?.Info.Id;
            HashSet<uint>? chosenSpools = reload ? null : SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(s => s.Id).ToHashSet();

            IReadOnlyList<ImageItem> images = Array.Empty<ImageItem>();
            IReadOnlyList<SpoolItem> spools = Array.Empty<SpoolItem>();
            _frames = Array.Empty<FrameInfo>();
            _layouts = Array.Empty<LayoutInfo>();
            if (Session.HasProject)
            {
                var store = new LayoutStore(Session);
                IReadOnlyList<FrameInfo> all = store.Frames();
                _frames = all.Where(frame => !frame.Is3D).ToList();
                _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
                images = ImagesPage.Rows();
                spools = SpoolItems.Read(Session).Select(record => new SpoolItem(record)).ToList();
            }

            ImageBox.ItemsSource = images;
            ImageBox.SelectedItem = images.FirstOrDefault(image => image.Id == imageId) ?? images.FirstOrDefault();
            SupportBox.ItemsSource = _frames;
            SupportBox.SelectedItem = _frames.FirstOrDefault(frame => frame.Id == frameId) ?? _frames.FirstOrDefault();
            FillLayouts(layoutId);
            SpoolPicker.ItemsSource = spools;
            foreach (SpoolItem spool in spools)
                if (chosenSpools == null || chosenSpools.Contains(spool.Id))
                    SpoolPicker.SelectedItems.Add(spool);

            if (reload)
                ShowParameters();
        }
        finally
        {
            _loading = false;
        }
        UpdateWeaving();
        UpdatePictureType();
        UpdateFillPattern();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateLayer();
        ApplyState();
    }

    // The nail layouts of the chosen support; the one with the id `keep` stays chosen when it is among them.
    private void FillLayouts(uint? keep)
    {
        uint? support = SelectedFrame?.Id;
        FrameInfo? frame = SelectedFrame;
        List<LayoutChoice> own = _layouts.Where(layout => layout.Frame == support)
            .Select(layout => new LayoutChoice(layout, frame)).ToList();
        LayoutBox.ItemsSource = own;
        LayoutBox.SelectedItem = own.FirstOrDefault(layout => layout.Info.Id == keep) ?? own.FirstOrDefault();
    }

    // Shows the parameters the project holds (the defaults for a member it does not hold). With none saved, the picture
    // type follows the type saved for the image.
    private void ShowParameters()
    {
        (ComputePathParams p, bool stored) = JobsEntry.ComputePath(Session);
        string mode = p.Mode;
        if (!stored && SelectedImage is ImageItem image)
            mode = JobsEntry.ImageType(Session, image.Id) == "solid_shapes" ? JobsEntry.ModeVector : JobsEntry.ModePhoto;
        PictureTypeRadios.SelectedIndex = mode == JobsEntry.ModeVector ? 0 : 1;
        FillPatternRadios.SelectedIndex = Math.Max(0, Array.IndexOf(FillPatterns, p.FillPattern));
        AlgorithmBox.SelectedIndex = Math.Max(0, Array.IndexOf(Algorithms, p.Algorithm));
        LinesBox.Value = p.LineCount;
        MaxLengthBox.Value = p.MaxLengthM;
        ErrorThresholdBox.Value = p.ErrorThresholdPct;
        StartNailBox.Value = p.StartNail.HasValue ? p.StartNail.Value : double.NaN;
        TransparencyBox.Value = p.Transparency;
        StringDiameterBox.Value = p.StringDiameterMm;
        ContrastBox.Value = p.Contrast;
        ResolutionBox.SelectedIndex = Math.Max(0, Array.IndexOf(Resolutions, p.Resolution));
        EngineBox.SelectedIndex = Math.Max(0, Array.IndexOf(Engines, p.Engine));
        _strategy = p.Strategy == JobsEntry.Interleaved ? JobsEntry.Interleaved : JobsEntry.Sequential;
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
                ReadOnly.Apply(control, Session, help);
            }
        }
        // The weaving radio buttons and the comparison follow the number of spools, and the project.
        bool editable = blocked == null && ReadOnly.Reason(Session) == null;
        WeavingRadios.IsEnabled = editable;
        UpdateWeaving();

        var lines = new List<string>();
        if (blocked != null)
            lines.Add(blocked);
        else
        {
            if (ImageBox.Items.Count == 0)
                lines.Add("The project has no image yet. Add one on the Images page.");
            if (SupportBox.Items.Count == 0)
                lines.Add("The project has no support yet. Add one on the Supports page.");
            else if (LayoutBox.Items.Count == 0)
                lines.Add("This support has no nail layout yet. Add one on the Nail layouts page.");
            if (SpoolPicker.Items.Count == 0)
                lines.Add("The project has no spool yet. Add one on the Spools page.");
            if (ReadOnly.Reason(Session) is string reason)
                lines.Add(reason);
        }
        StatusText.Text = string.Join(" ", lines);
        StatusText.Visibility = lines.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
        UpdateJob();
    }

    // ---- the job: image, support, layout, spools ----

    // The handlers below also run while the page is parsed, before the named fields are set: they wait for it.
    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox == null || PictureTypeRadios == null)
            return;
        _jobEdit = ImageEdit.None;
        // The picture type follows the type saved for the image; the person can change it afterwards.
        if (SelectedImage is ImageItem image && JobsEntry.ImageType(Session, image.Id) is string type)
            PictureTypeRadios.SelectedIndex = type == "solid_shapes" ? 0 : 1;
        UpdatePictureType();
    }

    private void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateJob();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || LayoutBox == null)
            return;
        _loading = true;
        try
        {
            FillLayouts(null);
        }
        finally
        {
            _loading = false;
        }
        ApplyState();
    }

    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateJob();
        UpdateWeaving();
    }

    // Interleaving mixes two or more spools: with one spool, only the sequential order is possible, and the
    // comparison (which shows the interleaved order) is off too. The strategy the person chose is kept for when two
    // spools are chosen again.
    private void UpdateWeaving()
    {
        if (SpoolPicker == null || WeavingRadios == null || InterleavedRadio == null || WeavingHint == null || CompareCheck == null)
            return;

        bool several = SpoolPicker.SelectedItems.Count >= 2;
        InterleavedRadio.IsEnabled = several;
        WeavingHint.Visibility = Show(!several);
        CompareCheck.IsEnabled = several && ReadOnly.Reason(Session) == null && Session.HasProject;
        _forcing = true;
        try
        {
            WeavingRadios.SelectedIndex = several && _strategy == JobsEntry.Interleaved ? 1 : 0;
        }
        finally
        {
            _forcing = false;
        }
        if (!several)
        {
            CompareCheck.IsChecked = false;
            UpdateCompare();
        }
    }

    private void Weaving_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || _forcing || WeavingRadios == null)
            return;
        _strategy = WeavingRadios.SelectedIndex == 1 ? JobsEntry.Interleaved : JobsEntry.Sequential;
        Save();
    }

    // ---- the parameters ----

    private void PictureType_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePictureType();
    }

    private void FillPattern_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateFillPattern();
        Save();
    }

    // Solid shapes show the fill patterns; photographs show the algorithms.
    private void UpdatePictureType()
    {
        if (PictureTypeRadios == null || FillPanel == null || PhotoPanel == null || AlgorithmParamsPanel == null)
            return;
        bool solid = PictureTypeRadios.SelectedIndex == 0;
        FillPanel.Visibility = Show(solid);
        PhotoPanel.Visibility = Show(!solid);
        AlgorithmParamsPanel.Visibility = Show(!solid);
        UpdateJob();
        Save();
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
        Save();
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

    // The engine is chosen and saved; no computation runs in this version, so the line says what is chosen.
    private void EngineBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateEngine();
        Save();
    }

    private void UpdateEngine()
    {
        if (EngineBox == null || EngineText == null)
            return;
        string chosen = EngineBox.SelectedIndex switch
        {
            1 => "CPU",
            2 => "GPU",
            _ => "Automatic",
        };
        EngineText.Text = "Engine chosen: " + chosen + ". No computation runs in this version.";
    }

    private void SavedChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Save();
    }

    private void SavedNumber_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Save();
    }

    private static Visibility Show(bool visible)
    {
        return visible ? Visibility.Visible : Visibility.Collapsed;
    }

    // The layer slider runs from 0 to the number of lines.
    private void LinesBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        UpdateLayer();
        Save();
    }

    private void LayerSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        UpdateLayer();
    }

    private void UpdateLayer()
    {
        if (LinesBox == null || LayerSlider == null || LayerText == null)
            return;
        double total = double.IsNaN(LinesBox.Value) ? 0 : Math.Max(0, Math.Round(LinesBox.Value));
        LayerSlider.Maximum = total;
        LayerText.Text = "Layer " + Math.Round(LayerSlider.Value) + " of " + total + ", nothing is computed.";
    }

    private void Lambda_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        _lambdaStep.Changed(sender);
    }

    // Comparing shows the sequential and the interleaved previews side by side.
    private void CompareCheck_Click(object sender, RoutedEventArgs e)
    {
        UpdateCompare();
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

    // The reason a value cannot be saved, worded like the backend's check (ADR 0025 and 0026: lines 1 to 100000,
    // maximum length above 0 up to 100000 m, error threshold 0 to 100 percent, start nail a nail number or empty,
    // transparency above 0 up to 1, string diameter above 0 up to 100 mm, contrast -100 to 100); null when every value
    // is acceptable.
    private string? Problem()
    {
        if (!IsWhole(LinesBox.Value, 1, 100000))
            return "Number of lines must be a whole number from 1 to 100000.";
        if (double.IsNaN(MaxLengthBox.Value) || MaxLengthBox.Value <= 0 || MaxLengthBox.Value > 100000)
            return "Maximum string length must be above 0 and at most 100000 m.";
        if (double.IsNaN(ErrorThresholdBox.Value) || ErrorThresholdBox.Value < 0 || ErrorThresholdBox.Value > 100)
            return "Error threshold must be from 0 to 100 percent.";
        if (!double.IsNaN(StartNailBox.Value) && !IsWhole(StartNailBox.Value, 0, 4294967295))
            return "Start nail must be a nail number, or empty for the first nail.";
        if (double.IsNaN(TransparencyBox.Value) || TransparencyBox.Value <= 0 || TransparencyBox.Value > 1)
            return "Transparency must be above 0 and at most 1.";
        if (double.IsNaN(StringDiameterBox.Value) || StringDiameterBox.Value <= 0 || StringDiameterBox.Value > 100)
            return "String diameter must be above 0 and at most 100 mm.";
        if (double.IsNaN(ContrastBox.Value) || ContrastBox.Value < -100 || ContrastBox.Value > 100)
            return "Contrast must be from -100 to 100.";
        return null;
    }

    private static bool IsWhole(double value, double min, double max) =>
        !double.IsNaN(value) && value >= min && value <= max && Math.Abs(value - Math.Round(value)) < 1e-9;

    private async void Save()
    {
        if (_loading || !Session.HasProject || Session.IsReadOnly || LinesBox == null || ProblemText == null)
            return;
        string? problem = Problem();
        ProblemText.Text = problem == null ? string.Empty : problem + " It is not saved.";
        ProblemText.Visibility = problem == null ? Visibility.Collapsed : Visibility.Visible;
        if (problem != null)
            return;

        bool vector = PictureTypeRadios.SelectedIndex == 0;
        var parameters = new ComputePathParams(
            vector ? JobsEntry.ModeVector : JobsEntry.ModePhoto,
            Algorithms[Math.Clamp(AlgorithmBox.SelectedIndex, 0, Algorithms.Length - 1)],
            vector ? FillPatterns[Math.Clamp(FillPatternRadios.SelectedIndex, 0, FillPatterns.Length - 1)]
                   : JobsEntry.NoFillPattern,
            MaxLengthBox.Value, ErrorThresholdBox.Value,
            double.IsNaN(StartNailBox.Value) ? null : (uint)Math.Round(StartNailBox.Value),
            (int)Math.Round(LinesBox.Value), TransparencyBox.Value, StringDiameterBox.Value, ContrastBox.Value,
            Resolutions[Math.Clamp(ResolutionBox.SelectedIndex, 0, Resolutions.Length - 1)],
            Engines[Math.Clamp(EngineBox.SelectedIndex, 0, Engines.Length - 1)], _strategy);

        (SessionResult result, string? refused) = await JobsEntry.SetComputePathAsync(Session, parameters);
        if (!result.Succeeded && !result.Cancelled)
        {
            string reason = refused ?? result.Reason;
            ProblemText.Text = reason + " It is not saved.";
            ProblemText.Visibility = Visibility.Visible;
            Notice.Error("Save the compute parameters", reason,
                         result.Unchanged.Length > 0 ? result.Unchanged : Unchanged, "Change the value, then try again.");
        }
    }

    // ---- the editor and the job summary ----

    // Opens the editor for this job: the fit to the support and the adjustments, on the real image of the project.
    private void EditJob_Click(object sender, RoutedEventArgs e)
    {
        ImageItem? image = SelectedImage;
        SupportRow? support = SelectedSupport();
        if (image == null || support == null)
            return;
        ImageEditorWindow editor = new ImageEditorWindow(ImageEditorMode.Job, image.Name, support, _jobEdit,
            edit =>
            {
                _jobEdit = edit;
                UpdateJob();
            }, new ImageEditInput(null, Session, image.Id));
        editor.Activate();
    }

    // The support is the one chosen for the job, with its size in mm (its outline extent when it has no dimensions).
    private SupportRow? SelectedSupport()
    {
        FrameInfo? frame = SelectedFrame;
        if (frame == null)
            return null;
        double width = frame.WidthMm;
        double height = frame.HeightMm;
        if (width <= 0 || height <= 0)
        {
            (width, height) = (Extent(frame.Outline, 0), Extent(frame.Outline, 1));
        }
        return new SupportRow(frame.Name, width, height);
    }

    private static double Extent(double[] outline, int axis)
    {
        if (outline.Length < 2)
            return 0;
        double min = double.MaxValue;
        double max = double.MinValue;
        for (int i = axis; i < outline.Length; i += 2)
        {
            min = Math.Min(min, outline[i]);
            max = Math.Max(max, outline[i]);
        }
        return max - min;
    }

    // Shows the job built from the choices, and what is missing. Starting is unavailable in this version: the reason
    // is shown in place of "Ready to compute".
    private void UpdateJob()
    {
        if (ImageBox == null || SupportBox == null || LayoutBox == null || SpoolPicker == null || PictureTypeRadios == null
            || SourceText == null || EditJobButton == null || NailsText == null)
            return;

        ImageItem? image = SelectedImage;
        FrameInfo? support = SelectedFrame;
        LayoutChoice? layout = SelectedLayout;
        List<string> spools = SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(spool => spool.Name).ToList();

        SourceText.Text = image == null ? "No image chosen" : image.Name + ", " + _jobEdit.Summary + ".";
        if (image == null || support == null || !Session.HasProject || ReadOnly.Reason(Session) != null)
            EditJobButton.IsEnabled = false;
        else
            EditJobButton.IsEnabled = true;
        AutomationProperties.SetHelpText(EditJobButton, ReadOnly.Reason(Session)
            ?? "Fits the image to the support and adjusts it. The imported image does not change.");

        List<string> missing = new List<string>();
        if (image == null)
            missing.Add("an image");
        if (support == null)
            missing.Add("a support");
        if (layout == null)
            missing.Add("a nail layout");
        if (spools.Count == 0)
            missing.Add("at least one spool");

        bool ready = missing.Count == 0;
        ReadyText.Text = ready ? Unavailable.Find("compute.start")!.Reason : "Missing: " + string.Join(", ", missing) + ".";

        string type = PictureTypeRadios.SelectedIndex == 0 ? "solid shapes" : "photograph";
        JobText.Text = ready
            ? "Job: " + (image?.Name ?? string.Empty) + " (" + type + ") on " + (support?.Name ?? string.Empty)
              + " with " + (layout?.Name ?? string.Empty) + ", and " + string.Join(", ", spools) + "."
            : "Choose the image, the support, the nail layout and the spools to build the job.";

        NailsText.Text = layout == null || support == null
            ? "Nails: from the nail layout, on the support."
            : "Nails: " + layout.Info.NailCount + " on " + support.Name + ".";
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
