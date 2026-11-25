// The Compute nails page (spec 004, T086), bound to the project. The support, the nail layout and the image are the
// project's own (the session's items); the placement and the parameters of the chosen placement are saved in
// x-loomora/jobs.json (compute_nails, ADR 0025, 0026 and 0028: the target zones and the computed name too) through
// Session/JobsEntry.cs, so that they survive a save and a restart. "Generate nails" is disabled with its reason from
// Session/Unavailable.cs ("nails.generate"): the nail positioning algorithms are not available in this version. A
// light project is read-only (Session/ReadOnly.cs).
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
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

        // "Generate nails" is unavailable in this version: disabled, with its reason, and never enabled again.
        Unavailable.Apply(GenerateButton, "nails.generate");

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
            if (reload)
                ShowParameters(stored ?? ComputeNailsParams.Default);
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
        if (NailLayoutBox.SelectedItem is LayoutInfo chosen && chosen.NailCount > 0)
            SetNailCount(chosen.NailCount);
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
        if (NailLayoutBox.SelectedItem is LayoutInfo chosen && chosen.NailCount > 0)
            SetNailCount(chosen.NailCount);
        ApplyState();
        Save();
    }

    private void Parameter_Changed(object sender, SelectionChangedEventArgs e)
    {
        Save();
    }

    private void Number_Changed(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Save();
    }

    // The target zones are saved as they are ticked.
    private void Target_Click(object sender, RoutedEventArgs e)
    {
        Save();
    }

    // The name of the computed nails is saved as it is typed; an empty or too long name is refused by Problem().
    private void ComputedName_TextChanged(object sender, TextChangedEventArgs e)
    {
        Save();
    }

    private void PlacementRadios_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePlacement();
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

    // The reason a value cannot be saved, worded like the backend's check (ADR 0025, 0026 and 0028: the name of the
    // computed nails 1 to 256 bytes, integers 0 to 255 with the high threshold at least the low one, a percent 0 to 100,
    // a spacing 1 to 100 mm); null when every value is acceptable.
    private string? Problem()
    {
        int nameBytes = Encoding.UTF8.GetByteCount(ComputedNailsBox.Text);
        if (nameBytes == 0)
            return "The name of the computed nails must not be empty.";
        if (nameBytes > 256)
            return "The name of the computed nails must be at most 256 bytes in UTF-8.";
        switch (PlacementRadios.SelectedIndex)
        {
            case EdgesIndex:
                if (!IsWhole(LowThresholdBox.Value, 0, 255))
                    return "Low threshold must be a whole number from 0 to 255.";
                if (!IsWhole(HighThresholdBox.Value, 0, 255))
                    return "High threshold must be a whole number from 0 to 255.";
                if (HighThresholdBox.Value < LowThresholdBox.Value)
                    return "High threshold must be at least the low threshold.";
                break;
            case DensityIndex:
                if (double.IsNaN(DensityBox.Value) || DensityBox.Value < 0 || DensityBox.Value > 100)
                    return "Density must be a number from 0 to 100 percent.";
                break;
            case MeshIndex:
                if (double.IsNaN(GridSpacingBox.Value) || GridSpacingBox.Value < 1 || GridSpacingBox.Value > 100)
                    return "Grid spacing must be a number from 1 to 100 mm.";
                break;
        }
        return null;
    }

    private static bool IsWhole(double value, double min, double max) =>
        !double.IsNaN(value) && value >= min && value <= max && Math.Abs(value - Math.Round(value)) < 1e-9;

    private async void Save()
    {
        if (_loading || !Session.HasProject || Session.IsReadOnly)
            return;
        string? problem = Problem();
        ProblemText.Text = problem == null ? string.Empty : problem + " It is not saved.";
        ProblemText.Visibility = problem == null ? Visibility.Collapsed : Visibility.Visible;
        if (problem != null)
            return;
        if (SupportBox.SelectedItem is not FrameInfo frame || NailLayoutBox.SelectedItem is not LayoutInfo layout
            || ImageBox.SelectedItem is not ImageItem image)
            return;

        // The interior is a target only for the placements that fill the support; it is stored false otherwise.
        bool densityOrMesh = PlacementRadios.SelectedIndex == DensityIndex || PlacementRadios.SelectedIndex == MeshIndex;
        var parameters = new ComputeNailsParams(
            frame.Id, layout.Id, image.Id, Placements[Math.Clamp(PlacementRadios.SelectedIndex, 0, Placements.Length - 1)],
            Detectors[Math.Clamp(EdgeDetectorBox.SelectedIndex, 0, Detectors.Length - 1)],
            double.IsNaN(LowThresholdBox.Value) ? 50 : (int)Math.Round(LowThresholdBox.Value),
            double.IsNaN(HighThresholdBox.Value) ? 150 : (int)Math.Round(HighThresholdBox.Value),
            DensityMethods[Math.Clamp(DensityMethodBox.SelectedIndex, 0, DensityMethods.Length - 1)],
            double.IsNaN(DensityBox.Value) ? 50 : DensityBox.Value,
            MeshMethods[Math.Clamp(MeshBox.SelectedIndex, 0, MeshMethods.Length - 1)],
            double.IsNaN(GridSpacingBox.Value) ? 10 : GridSpacingBox.Value,
            OuterCheck.IsChecked == true, InnerCheck.IsChecked == true, InteriorCheck.IsChecked == true && densityOrMesh,
            ComputedNailsBox.Text);

        (SessionResult result, string? refused) = await JobsEntry.SetComputeNailsAsync(Session, parameters);
        if (!result.Succeeded && !result.Cancelled)
        {
            string reason = refused ?? result.Reason;
            ProblemText.Text = reason + " It is not saved.";
            ProblemText.Visibility = Visibility.Visible;
            Notice.Error("Save the nail parameters", reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                         "Change the value, then try again.");
        }
    }

    // ---- the number of nails (not saved: it has no member in jobs.json) ----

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
    }

    private void NailCountBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingCount || NailCountSlider == null || double.IsNaN(args.NewValue))
            return;
        _syncingCount = true;
        NailCountSlider.Value = PositionOf(args.NewValue);
        _syncingCount = false;
    }
}
