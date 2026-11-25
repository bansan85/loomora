// The Compute nails page (spec 004, T086), bound to the project. The support, the nail layout and the image are the
// project's own (the session's items); the placement and the parameters of the chosen placement are saved in
// compute.json (compute_nails, ADR 0025, 0026, 0028 and 0033: the target zones, the computed name, the number of nails
// and the seed too) through Session/JobsEntry.cs, so that they survive a save and a restart. "Generate nails" is enabled
// by the backend's check of the parameters (loomora_placement_check, Session/PlacementCheck.cs): the page holds no rule.
// A light project is read-only (Session/ReadOnly.cs).
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputeNailsPage : Page
{
    // Indexes of the placement radio buttons, in their order in the XAML.
    private const int EvenlyIndex = 0;
    private const int EdgesIndex = 1;
    private const int DensityIndex = 2;
    private const int MeshIndex = 3;

    // The tokens of the closed lists of compute_nails (ADR 0025), in the order of the combo box items.
    private static readonly string[] Placements =
    {
        JobsEntry.PlacementOutline, JobsEntry.PlacementEdge, JobsEntry.PlacementDensity, JobsEntry.PlacementMesh,
    };
    private static readonly string[] Detectors = { "canny", "sobel" };
    private static readonly string[] DensityMethods = { "blue_noise", "voronoi_halftoning", "poisson_disk_sampling" };
    private static readonly string[] MeshMethods = { "adaptive_grid", "delaunay_triangulation" };

    // The nail count: a logarithmic scale from 5 to 100000 nails. The slider runs from 0 to 1000 on that scale.
    private const double MinNails = 5;
    private const double MaxNails = 100000;
    private const double SliderMax = 1000;

    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string Unchanged = "The project is unchanged.";

    private static ProjectSession Session => ProjectState.Session;

    // True while the slider and the field of the nail count set each other.
    private bool _syncingCount;

    // True while the page sets its controls from the project, so that their events save nothing. It starts true: the
    // events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // The session handles the controls were last loaded for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    // The seed of compute_nails: the one stored, else drawn once, when the page first needs it (research R12).
    private string? _seed;

    // The control the last refusal of the check named (marked until the next answer), and the number of the last check:
    // an answer that arrives after a newer check is dropped.
    private Control? _marked;
    private int _checkTicket;

    // The help text each editing control has when the project can be edited.
    private readonly Dictionary<Control, string> _helps = new Dictionary<Control, string>();

    private IReadOnlyList<LayoutInfo> _layouts = Array.Empty<LayoutInfo>();

    public ComputeNailsPage()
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

        PlacementIcon0.Data = PlacementIcons.Draw(0);
        PlacementIcon1.Data = PlacementIcons.Draw(1);
        PlacementIcon2.Data = PlacementIcons.Draw(2);
        PlacementIcon3.Data = PlacementIcons.Draw(3);

        foreach (Control control in EditingControls())
            _helps[control] = AutomationProperties.GetHelpText(control);

        // Attached after InitializeComponent: the initial selection must not run the handler before the panels exist.
        PlacementRadios.SelectionChanged += PlacementRadios_SelectionChanged;
        UpdatePlacement();

        // The field starts at 200 nails: the slider shows the same position.
        _syncingCount = true;
        NailCountSlider.Value = PositionOf(NailCountBox.Value);
        _syncingCount = false;
        ApplyState();
    }

    private IEnumerable<Control> EditingControls() => new Control[]
    {
        SupportBox, NailLayoutBox, PlacementRadios, ImageBox, EdgeDetectorBox, LowThresholdBox, HighThresholdBox,
        DensityMethodBox, DensityBox, MeshBox, GridSpacingBox, OuterCheck, InnerCheck, InteriorCheck,
        NailCountSlider, NailCountBox, ComputedNailsBox,
    };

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

    // Fills the three lists from the project and, when the project changed since the last time, sets the controls from
    // the parameters it holds. A choice that still exists is kept.
    private void Refresh()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        _loading = true;
        try
        {
            ComputeNailsParams? stored = reload ? JobsEntry.ComputeNails(Session) : null;
            uint? frameId = reload ? stored?.Frame : (SupportBox.SelectedItem as FrameInfo)?.Id;
            uint? layoutId = reload ? stored?.Layout : (NailLayoutBox.SelectedItem as LayoutInfo)?.Id;
            uint? imageId = reload ? stored?.Image : (ImageBox.SelectedItem as ImageItem)?.Id;

            IReadOnlyList<FrameInfo> frames = Array.Empty<FrameInfo>();
            IReadOnlyList<ImageItem> images = Array.Empty<ImageItem>();
            _layouts = Array.Empty<LayoutInfo>();
            if (Session.HasProject)
            {
                var store = new LayoutStore(Session);
                IReadOnlyList<FrameInfo> all = store.Frames();
                frames = all.Where(frame => !frame.Is3D).ToList();
                _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
                images = ImagesPage.Rows();
            }

            SupportBox.ItemsSource = frames;
            SupportBox.SelectedItem = frames.FirstOrDefault(frame => frame.Id == frameId) ?? frames.FirstOrDefault();
            FillLayouts(layoutId);
            ImageBox.ItemsSource = images;
            ImageBox.SelectedItem = images.FirstOrDefault(image => image.Id == imageId) ?? images.FirstOrDefault();

            // A project that holds no compute_nails object shows the defaults, not the values of the previous project.
            // Its seed is the one stored, if any: a seed is drawn only for a project that holds none.
            if (reload)
            {
                _seed = stored?.Seed;
                ShowParameters(stored ?? ComputeNailsParams.Default);
            }
        }
        finally
        {
            _loading = false;
        }
        UpdatePlacement();
        ApplyState();
    }

    // The layouts of the chosen support; the one with the id `keep` stays chosen when it is among them.
    private void FillLayouts(uint? keep)
    {
        uint? support = (SupportBox.SelectedItem as FrameInfo)?.Id;
        List<LayoutInfo> own = _layouts.Where(layout => layout.Frame == support).ToList();
        NailLayoutBox.ItemsSource = own;
        NailLayoutBox.SelectedItem = own.FirstOrDefault(layout => layout.Id == keep) ?? own.FirstOrDefault();
    }

    // Shows the saved placement and the parameters of the placement.
    private void ShowParameters(ComputeNailsParams stored)
    {
        PlacementRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Placements, stored.Placement));
        EdgeDetectorBox.SelectedIndex = Math.Max(0, Array.IndexOf(Detectors, stored.Detector));
        LowThresholdBox.Value = stored.LowThreshold;
        HighThresholdBox.Value = stored.HighThreshold;
        DensityMethodBox.SelectedIndex = Math.Max(0, Array.IndexOf(DensityMethods, stored.DensityMethod));
        DensityBox.Value = stored.DensityPercent;
        MeshBox.SelectedIndex = Math.Max(0, Array.IndexOf(MeshMethods, stored.MeshMethod));
        GridSpacingBox.Value = stored.GridSpacingMm;
        OuterCheck.IsChecked = stored.Outer;
        InnerCheck.IsChecked = stored.Exclusions;
        InteriorCheck.IsChecked = stored.Interior;
        ComputedNailsBox.Text = stored.ComputedName;
        SetNailCount(stored.Count);
    }

    // The editing controls: disabled with the reason as help text while there is no project or the project is light
    // (read-only), enabled otherwise; and the text that says what is missing to save the parameters.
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
        InteriorCheck.IsEnabled = InteriorCheck.IsEnabled && (PlacementRadios.SelectedIndex == DensityIndex || PlacementRadios.SelectedIndex == MeshIndex);

        var lines = new List<string>();
        if (blocked != null)
        {
            lines.Add(blocked);
        }
        else
        {
            if (SupportBox.Items.Count == 0)
                lines.Add("The project has no support yet. Add one on the Supports page.");
            else if (NailLayoutBox.Items.Count == 0)
                lines.Add("This support has no nail layout yet. Add one on the Nail layouts page.");
            if (ImageBox.Items.Count == 0)
                lines.Add("The project has no image yet. Add one on the Images page.");
            if (ReadOnly.Reason(Session) is string reason)
                lines.Add(reason);
            else if (lines.Count > 0)
                lines.Add("Choose a support, a nail layout and an image to save these parameters in the project.");
        }
        StatusText.Text = string.Join(" ", lines);
        StatusText.Visibility = lines.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
        CheckPlacement();
    }

    // ---- the controls ----

    private void Support_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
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
        Save();
    }

    private void Layout_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        ApplyState();
        Save();
    }

    private void Parameter_Changed(object sender, SelectionChangedEventArgs e)
    {
        ParameterChanged();
    }

    private void Number_Changed(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ParameterChanged();
    }

    // The target zones are saved as they are ticked.
    private void Target_Click(object sender, RoutedEventArgs e)
    {
        ParameterChanged();
    }

    // The name of the computed nails is saved as it is typed; a name the backend refuses is shown, not saved.
    private void ComputedName_TextChanged(object sender, TextChangedEventArgs e)
    {
        ParameterChanged();
    }

    private void PlacementRadios_SelectionChanged(object sender, SelectionChangedEventArgs e)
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
    }

    // Shows the parameters of the chosen placement only. The interior is a target only for the placements that fill the
    // support.
    private void UpdatePlacement()
    {
        int placement = PlacementRadios.SelectedIndex;
        EdgesPanel.Visibility = VisibilityOf(placement == EdgesIndex);
        DensityPanel.Visibility = VisibilityOf(placement == DensityIndex);
        MeshPanel.Visibility = VisibilityOf(placement == MeshIndex);
        // The interior is kept unchecked while its control is disabled, so that the stored value is the one used (ADR 0028).
        bool interior = placement == DensityIndex || placement == MeshIndex;
        InteriorCheck.IsEnabled = Session.HasProject && !Session.IsReadOnly && interior;
        if (!interior)
            InteriorCheck.IsChecked = false;
    }

    private static Visibility VisibilityOf(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }

    // ---- saving ----

    // The parameters as the controls hold them now. The page holds no rule: the backend checks them (the save, and
    // loomora_placement_check). The seed is drawn once, the first time it is needed.
    private ComputeNailsParams CurrentParameters(uint frame, uint layout, uint image)
    {
        // The interior is a target only for the placements that fill the support; it is stored false otherwise.
        bool densityOrMesh = PlacementRadios.SelectedIndex == DensityIndex || PlacementRadios.SelectedIndex == MeshIndex;
        return new ComputeNailsParams(
            frame, layout, image, Placements[Math.Clamp(PlacementRadios.SelectedIndex, 0, Placements.Length - 1)],
            Detectors[Math.Clamp(EdgeDetectorBox.SelectedIndex, 0, Detectors.Length - 1)],
            double.IsNaN(LowThresholdBox.Value) ? 50 : (int)Math.Round(LowThresholdBox.Value),
            double.IsNaN(HighThresholdBox.Value) ? 150 : (int)Math.Round(HighThresholdBox.Value),
            DensityMethods[Math.Clamp(DensityMethodBox.SelectedIndex, 0, DensityMethods.Length - 1)],
            double.IsNaN(DensityBox.Value) ? 50 : DensityBox.Value,
            MeshMethods[Math.Clamp(MeshBox.SelectedIndex, 0, MeshMethods.Length - 1)],
            double.IsNaN(GridSpacingBox.Value) ? 10 : GridSpacingBox.Value,
            OuterCheck.IsChecked == true, InnerCheck.IsChecked == true, InteriorCheck.IsChecked == true && densityOrMesh,
            ComputedNailsBox.Text,
            double.IsNaN(NailCountBox.Value) ? 200 : (int)Math.Round(NailCountBox.Value),
            _seed ??= JobsEntry.NewSeed());
    }

    private async void Save()
    {
        if (_loading || !Session.HasProject || Session.IsReadOnly)
            return;
        if (SupportBox.SelectedItem is not FrameInfo frame || NailLayoutBox.SelectedItem is not LayoutInfo layout
            || ImageBox.SelectedItem is not ImageItem image)
            return;

        (SessionResult result, string? refused) = await JobsEntry.SetComputeNailsAsync(
            Session, CurrentParameters(frame.Id, layout.Id, image.Id));
        if (result.Succeeded || result.Cancelled)
        {
            ProblemText.Visibility = Visibility.Collapsed;
            return;
        }
        // The backend refused the value and named its field: nothing is saved.
        string reason = refused ?? result.Reason;
        ProblemText.Text = reason + " It is not saved.";
        ProblemText.Visibility = Visibility.Visible;
        Notice.Error("Save the nail parameters", reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                     "Change the value, then try again.");
    }

    // ---- Generate nails ----

    // Asks the backend whether the parameters can compute nails (loomora_placement_check, with the minimum distance and
    // the nail diameter of the chosen layout). Generate nails is enabled on 0; otherwise its message is shown beside it
    // and the control named by the field is marked. A light project cannot create a layout: Generate nails stays
    // disabled there, with the reason of the project.
    private async void CheckPlacement()
    {
        int ticket = ++_checkTicket;
        if (!Session.HasProject)
        {
            ShowCheck(false, NoProjectReason, string.Empty);
            return;
        }
        if (SupportBox.SelectedItem is not FrameInfo frame || NailLayoutBox.SelectedItem is not LayoutInfo layout)
        {
            ShowCheck(false, string.Empty, string.Empty);
            return;
        }
        if (ReadOnly.Reason(Session) is string readOnly)
        {
            ShowCheck(false, readOnly, string.Empty);
            return;
        }
        bool hasPicture = ImageBox.SelectedItem is ImageItem;
        ComputeNailsParams parameters = CurrentParameters(frame.Id, layout.Id,
                                                          (ImageBox.SelectedItem as ImageItem)?.Id ?? 0);
        LayoutParams nailParams = await new LayoutStore(Session).ParamsOfAsync(layout.Id);
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (ticket != _checkTicket)
            return;
        if (!ensured.Succeeded)
        {
            ShowCheck(false, ensured.Reason, string.Empty);
            return;
        }
        PlacementAnswer answer = PlacementBackend.Check(Session.EditorHandle,
            JobsEntry.PlacementJson(parameters, nailParams, hasPicture), hasPicture);
        ShowCheck(answer.Passed, answer.Message, answer.Field);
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
        if (_marked != null)
        {
            _marked.ClearValue(Control.BorderBrushProperty);
            _marked.ClearValue(Control.BorderThicknessProperty);
        }
        _marked = FieldControl(field);
        if (_marked != null && Application.Current.Resources.TryGetValue("SystemFillColorCriticalBrush", out object? brush)
            && brush is Microsoft.UI.Xaml.Media.Brush critical)
        {
            _marked.BorderBrush = critical;
            _marked.BorderThickness = new Thickness(2);
        }
    }

    // The control of a member of compute_nails (its JSON name, as the check names it), or null when no control shows it.
    private Control? FieldControl(string field) => field switch
    {
        "frame" => SupportBox,
        "layout" or "min_distance_mm" or "nail_diameter_mm" => NailLayoutBox,
        "image" => ImageBox,
        "placement" => PlacementRadios,
        "edge.detector" => EdgeDetectorBox,
        "edge.low_threshold" => LowThresholdBox,
        "edge.high_threshold" => HighThresholdBox,
        "density.method" => DensityMethodBox,
        "density.percent" => DensityBox,
        "mesh.method" => MeshBox,
        "mesh.grid_spacing_mm" => GridSpacingBox,
        "targets.outer" => OuterCheck,
        "targets.exclusions" => InnerCheck,
        "targets.interior" => InteriorCheck,
        "count" => NailCountBox,
        "computed_name" => ComputedNailsBox,
        _ => null,
    };

    // ---- the number of nails (compute_nails.count, saved with the other parameters) ----

    private void SetNailCount(double nails)
    {
        _syncingCount = true;
        NailCountBox.Value = Math.Clamp(nails, MinNails, MaxNails);
        NailCountSlider.Value = PositionOf(NailCountBox.Value);
        _syncingCount = false;
    }

    // The slider position for a number of nails: 0 at 5 nails, 1000 at 100000, logarithmic in between.
    private static double PositionOf(double nails)
    {
        double clamped = Math.Clamp(double.IsNaN(nails) ? MinNails : nails, MinNails, MaxNails);
        return SliderMax * Math.Log(clamped / MinNails) / Math.Log(MaxNails / MinNails);
    }

    // The number of nails for a slider position.
    private static double NailsAt(double position)
    {
        return MinNails * Math.Pow(MaxNails / MinNails, Math.Clamp(position, 0, SliderMax) / SliderMax);
    }

    private void NailCountSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_syncingCount || NailCountBox == null)
            return;
        _syncingCount = true;
        NailCountBox.Value = Math.Round(NailsAt(e.NewValue));
        _syncingCount = false;
        ParameterChanged();
    }

    private void NailCountBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingCount || NailCountSlider == null || double.IsNaN(args.NewValue))
            return;
        _syncingCount = true;
        NailCountSlider.Value = PositionOf(args.NewValue);
        _syncingCount = false;
        ParameterChanged();
    }
}
