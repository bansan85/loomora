// The Composition page (spec 007, iteration 5: T019 to T025, with T030, T033, T038 to T040 in the partial files). It holds
// the choices of a composition (support, nail layout, position, image, geometry, adjustments), its save, reopen, rename and
// delete. The stage (JobStage in LayoutMode) draws the support, the nails and the picture. No rule of the composition is
// written here: the position is checked by loomora_composition_fit_check and the saved values by loomora_jobs_validate, both
// through JobsEntry; the nails come from LayoutStore. The position is in CompositionPage.Position.cs, the geometry, the
// adjustments and their conversions in CompositionPage.Geometry.cs.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class CompositionPage : Page
{
    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string ChooseSupport = "Choose a support to start.";
    private const string NoSupport = "This project has no support yet. Add one on the Supports page.";
    private const string ChooseLayout = "Choose a nail layout for this support.";
    private const string NoLayoutForSupport = "This support has no nail layout yet. Add one on the Nail layouts page.";
    private const string NoImage = "Import an image on the Images page first.";
    private const string ChooseImage = "Choose an image for this composition.";
    private const string NameRequired = "Type a name for the composition. A name is required.";
    private const string ChooseFirst = "Choose the support, the nail layout and the image first.";
    private const string ChooseLayoutFirst = "Choose a nail layout first.";
    private const string ChooseImageFirst = "Choose an image first.";
    private const string Saved = "Composition saved";
    private const string Renamed = "Composition renamed";
    private const string Deleted = "Composition deleted";
    private const string NewName = "New composition";

    private static ProjectSession Session => ProjectState.Session;

    // True while the page sets its controls from a choice or from the project: the events of the controls change nothing.
    // It starts true, so the events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // The session handles the lists were last read for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    // The items of the project the lists show: the 2D supports and nail layouts, the pictures and the compositions.
    private List<FrameInfo> _frames = new List<FrameInfo>();
    private List<LayoutInfo> _layouts = new List<LayoutInfo>();
    private ImageItem[] _images = Array.Empty<ImageItem>();
    private List<CompositionParams> _compositions = new List<CompositionParams>();

    // The composition open in the list (null for a new one), and the outcome of the last action. An empty outcome shows
    // the guidance of the state instead.
    private CompositionParams? _open;
    private string _status = string.Empty;

    // The layout the stage shows, with its number of nails: a change of the nails of that layout is seen on the next refresh.
    private (uint Layout, long Count)? _shown;

    // The number of the last layout and picture asked for: an answer that arrives after a newer one is dropped.
    private int _shapesTicket;
    private int _pictureTicket;

    // The rail is beside the stage from this page width (px); under it, the three blocks are one under the other.
    private const double TwoColumnsMinWidth = 960;

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        RailColumn.Width = twoColumns ? new GridLength(320) : new GridLength(0);
        PageGrid.ColumnSpacing = twoColumns ? 24 : 0;
        Grid.SetColumnSpan(StageHost, twoColumns ? 1 : 2);
        Grid.SetColumnSpan(ListPanel, twoColumns ? 1 : 2);
        Grid.SetRow(ListPanel, 1);
        Grid.SetColumn(Rail, twoColumns ? 1 : 0);
        Grid.SetColumnSpan(Rail, twoColumns ? 1 : 2);
        Grid.SetRow(Rail, twoColumns ? 0 : 2);
        Grid.SetRowSpan(Rail, twoColumns ? 2 : 1);
    }

    public CompositionPage()
    {
        InitializeComponent();
        NavigationCacheMode = NavigationCacheMode.Required;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        SetRanges();
        StartAdjustments(null);
        ZoomSlider.Value = SizeScale.ToSlider(100);
        Stage.LayoutMode = true;
        Stage.FitCheck = CheckPosition;
        Stage.StoredOf = (geometry, canvas) => ToStored(geometry, canvas, Stage.PictureBox);
        Stage.MoveRefused += Stage_MoveRefused;
        Stage.LayoutOffsetCommitted += Stage_LayoutOffsetCommitted;
        Stage.GeometryChanged += Stage_GeometryChanged;
        Stage.AdjustmentsChanged += Stage_AdjustmentsChanged;
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            _ = RefreshAsync();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;
        _loading = false;
        ApplyState();
    }

    // Runs `change` with the events of the controls ignored (they set the controls from the project or from a choice).
    private void Quietly(Action change)
    {
        bool was = _loading;
        _loading = true;
        try
        {
            change();
        }
        finally
        {
            _loading = was;
        }
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        if (IsLoaded)
            _ = RefreshAsync();
    }

    // ---- the project's items ----

    // Reads the supports, the nail layouts, the pictures and the compositions of the project, and keeps the choices that still
    // exist. A new, opened or saved project replaces the handles: the choices and the open composition are then cleared.
    private async Task RefreshAsync()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        var frames = new List<FrameInfo>();
        var layouts = new List<LayoutInfo>();
        ImageItem[] images = Array.Empty<ImageItem>();
        var compositions = new List<CompositionParams>();
        if (Session.HasProject)
        {
            var store = new LayoutStore(Session);
            IReadOnlyList<FrameInfo> all = store.Frames();
            frames = all.Where(frame => !frame.Is3D).ToList();
            layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
            images = ImagesPage.Rows();
            compositions = JobsEntry.Compositions(Session).ToList();
        }

        uint? support = reload ? null : FrameChosen?.Id;
        uint? layout = reload ? null : LayoutChosen?.Id;
        uint? image = reload ? null : ImageChosen?.Id;
        uint? open = reload ? null : _open?.Id;
        if (reload)
        {
            _open = null;
            _shown = null;
        }
        _frames = frames;
        _layouts = layouts;
        _images = images;
        _compositions = compositions;
        Quietly(() =>
        {
            SupportBox.ItemsSource = frames;
            SupportBox.SelectedItem = frames.FirstOrDefault(frame => frame.Id == support);
            FillLayouts(layout);
            ImageBox.ItemsSource = images;
            ImageBox.SelectedItem = images.FirstOrDefault(item => item.Id == image);
            _open = open is uint id ? compositions.FirstOrDefault(composition => composition.Id == id) : null;
            if (reload)
            {
                // A new project: the stage drops the layout of the old one, and the form starts with a free default name.
                NameBox.Text = FreeName();
                StartAdjustments(null);
                ClearLayout();
            }
            ShowCompositions();
        });
        if (LayoutChosen is LayoutInfo chosen && (_shown == null || _shown.Value.Layout != chosen.Id ||
                                                  _shown.Value.Count != chosen.NailCount))
            await ShowLayoutAsync(centre: false);
        ApplyState();
    }

    // The layouts of the chosen support; the one with the id `keep` stays chosen when it is among them.
    private void FillLayouts(uint? keep)
    {
        uint? support = FrameChosen?.Id;
        List<LayoutInfo> own = support == null ? new List<LayoutInfo>() : _layouts.Where(layout => layout.Frame == support).ToList();
        LayoutBox.ItemsSource = own;
        LayoutBox.SelectedItem = own.FirstOrDefault(layout => layout.Id == keep);
    }

    private FrameInfo? FrameChosen => SupportBox.SelectedItem as FrameInfo;

    private LayoutInfo? LayoutChosen => LayoutBox.SelectedItem as LayoutInfo;

    private ImageItem? ImageChosen => ImageBox.SelectedItem as ImageItem;

    // ---- the list of the compositions ----

    // A row of the list: the composition, and what is missing from the project for it ("" when nothing is).
    private sealed record CompositionRow(CompositionParams Composition, string Missing)
    {
        public override string ToString() => Composition.Name + (Missing.Length == 0 ? string.Empty : " (incomplete)");
    }

    private void ShowCompositions()
    {
        uint? open = _open?.Id;
        List<CompositionRow> rows = _compositions.Select(composition => new CompositionRow(composition, MissingOf(composition)))
            .ToList();
        CompositionList.ItemsSource = rows;
        CompositionList.SelectedItem = rows.FirstOrDefault(row => row.Composition.Id == open);
        CompositionEmptyText.Visibility = rows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private async void CompositionList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || CompositionList.SelectedItem is not CompositionRow row)
            return;
        await OpenAsync(row.Composition);
    }

    // The name of what a composition names that the project no longer holds: "" when all of it is there.
    private string MissingOf(CompositionParams composition)
    {
        if (!_frames.Any(frame => frame.Id == composition.Frame))
            return "support";
        if (!_layouts.Any(layout => layout.Id == composition.Layout && layout.Frame == composition.Frame))
            return "nail layout";
        if (!_images.Any(item => item.Id == composition.Image))
            return "image";
        return string.Empty;
    }

    // Reopens a composition (FR-019): its support, layout, position, picture, geometry and adjustments, and its name.
    private async Task OpenAsync(CompositionParams composition)
    {
        _open = composition;
        Quietly(() =>
        {
            SupportBox.SelectedItem = _frames.FirstOrDefault(frame => frame.Id == composition.Frame);
            FillLayouts(composition.Layout);
            ImageBox.SelectedItem = _images.FirstOrDefault(item => item.Id == composition.Image);
            NameBox.Text = composition.Name;
            LayoutInfo? placed = _layouts.FirstOrDefault(layout => layout.Id == composition.Layout);
            _offset = placed == null ? (0.0, 0.0) : (placed.Offset.X, placed.Offset.Y);
            ShowOffset();
        });
        _status = MissingText(composition);
        await ShowLayoutAsync(centre: false);
        await ShowPictureAsync(composition);
        ApplyState();
    }

    // ---- the choices of the stage ----

    // Shows the layout of the choice: the support outline and the nails of the layout, then the position. A choice of a layout
    // (centre true) moves the layout to the centre of the support (T033); a reopened composition keeps its position.
    private async Task ShowLayoutAsync(bool centre)
    {
        int ticket = ++_shapesTicket;
        FrameInfo? frame = FrameChosen;
        LayoutInfo? layout = LayoutChosen;
        if (frame == null || layout == null)
        {
            ClearLayout();
            return;
        }
        // The editor is opened here, on the UI thread, so that the position check never waits for it (CheckPosition).
        // A light project cannot open it: the nails are still shown, only the check is then refused.
        await Session.EnsureEditorAsync();
        List<LayoutNailMm>? nails = await CompositionStage.ReadNailsAsync(Session, layout.Id);
        SupportOutlineMm zone = await CompositionStage.ReadZoneAsync(Session, frame, layout.Id);
        if (ticket != _shapesTicket)
            return;
        Stage.SetLayoutZone(zone);
        if (nails == null)
        {
            // The support is still shown: only its nails are missing.
            Stage.SetLayoutShapes(CompositionStage.OutlineOf(frame), Array.Empty<LayoutNailMm>());
            _status = "The nails of this layout cannot be read.";
            ApplyState();
            return;
        }
        Stage.SetLayoutShapes(CompositionStage.OutlineOf(frame), nails);
        _shown = (layout.Id, layout.NailCount);
        if (centre)
            MoveToCentre();
        else
            ShowOffset();
    }

    // Removes the layout from the stage: its nails go and the position goes back to the centre. The outline of the chosen
    // support stays (the stage shows the support before a layout is chosen); with no support, the stage is empty.
    private void ClearLayout()
    {
        _shapesTicket++;
        _shown = null;
        _offset = (0, 0);
        ShowOffset();
        var none = new SupportOutlineMm(Array.Empty<(double X, double Y)>());
        Stage.SetLayoutShapes(FrameChosen is FrameInfo frame ? CompositionStage.OutlineOf(frame) : none, Array.Empty<LayoutNailMm>());
        Stage.SetLayoutZone(null);
    }

    // Loads the picture of the choice on the stage, with the default geometry of a new picture. A composition to reopen has its
    // geometry read first (the stored fractions need the size of the picture after rotation), and the stage starts with that
    // geometry: it never shows the whole picture at zoom 100 % in between.
    private async Task ShowPictureAsync(CompositionParams? stored)
    {
        int ticket = ++_pictureTicket;
        ImageItem? image = ImageChosen;
        (int Width, int Height)? canvas = null;
        if (image != null && stored != null)
        {
            canvas = await CanvasOfAsync(image.Id, stored.Geometry.Rotation);
            if (ticket != _pictureTicket)
            {
                ApplyState();
                return;
            }
        }
        if (image != null)
            Stage.Start(null, ImageEdit.None, new ImageEditInput(null, Session, image.Id));
        ShowGeometry();
        // Start resets the stage's adjustments, so they are set after it (a reopened composition keeps its own).
        StartAdjustments(stored?.Adjustments);
        if (canvas != null && stored != null)
        {
            Stage.Geometry = ToStage(stored.Geometry, canvas.Value, Stage.PictureBox);
            ShowGeometry();
        }
        ApplyState();
    }

    // ---- the choices (user) ----

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        _status = string.Empty;
        Quietly(() => FillLayouts(null));
        ClearLayout();
        ApplyState();
    }

    private async void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        _status = string.Empty;
        await ShowLayoutAsync(centre: true);
        ApplyState();
    }

    private async void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        _status = string.Empty;
        await ShowPictureAsync(null);
        ApplyState();
    }

    private void NameBox_TextChanged(object sender, TextChangedEventArgs e) => ApplyState();

    // ---- save, rename, delete (T022, T025; FR-018, FR-020) ----

    private async void Save_Click(object sender, RoutedEventArgs e) => await SaveAsync();

    // Saves the choices as a composition. The composition open in the list is updated when the name is unchanged; another
    // name makes a new composition. The position is checked again here (the containment rule, FR-011), and the backend's
    // check of the saved text passes its refusal through (a duplicate name, for instance).
    private async Task SaveAsync()
    {
        string name = NameBox.Text.Trim();
        FrameInfo? frame = FrameChosen;
        LayoutInfo? layout = LayoutChosen;
        ImageItem? image = ImageChosen;
        if (name.Length == 0 || frame == null || layout == null || image == null ||
            Stage.Geometry is not CompositionGeometry stage || Session.ReadOnlyReason != null || !Session.HasProject)
        {
            ApplyState();
            return;
        }
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (!ensured.Succeeded)
        {
            _status = ensured.Reason;
            ApplyState();
            return;
        }
        CompositionFitAnswer fit = await JobsEntry.CheckFitAsync(Session, frame.Id, layout.Id);
        if (!fit.Fits)
        {
            _status = fit.Message + " It is not saved.";
            ApplyState();
            return;
        }
        (int Width, int Height)? canvas = await CanvasOfAsync(image.Id, stage.Rotation);
        if (canvas == null)
        {
            ApplyState();
            return;
        }
        uint? id = _open != null && string.Equals(_open.Name, name, StringComparison.Ordinal) ? _open.Id : null;
        var composition = new CompositionParams(id, name, frame.Id, layout.Id, image.Id,
            ToStored(stage, canvas.Value, Stage.PictureBox), CurrentAdjustments());
        // FR-031: the results computed from this composition are listed first; nothing is deleted before "Delete results".
        IReadOnlyList<ResultRecord> results = id is uint known
            ? JobsEntry.ResultsOfComposition(Session, known)
            : Array.Empty<ResultRecord>();
        if (results.Count > 0 && !await ConfirmResultsAsync(results, "Save changes"))
        {
            ApplyState();
            return;
        }
        (SessionResult result, string? problem, uint? saved) = await JobsEntry.SaveCompositionAsync(Session, composition);
        if (!result.Succeeded || saved == null)
        {
            _status = problem ?? result.Reason;
            ApplyState();
            return;
        }
        string? failure = results.Count > 0 ? await RemoveResultsAsync(results) : null;
        _status = failure ?? Saved;
        _open = composition with { Id = saved };
        await RefreshAsync();
    }

    private async void Rename_Click(object sender, RoutedEventArgs e)
    {
        if (_open == null || _open.Id is not uint id)
            return;
        string name = NameBox.Text.Trim();
        if (name.Length == 0)
        {
            _status = NameRequired;
            ApplyState();
            return;
        }
        (SessionResult result, string? problem) = await JobsEntry.RenameCompositionAsync(Session, id, name);
        if (!result.Succeeded)
        {
            _status = problem ?? result.Reason;
            ApplyState();
            return;
        }
        _status = Renamed;
        await RefreshAsync();
    }

    private async void Delete_Click(object sender, RoutedEventArgs e)
    {
        if (_open == null || _open.Id is not uint id)
            return;
        // A composition a job names is refused before anything is asked (JobsEntry.InJobReason).
        if (JobsEntry.InJobReasonFor(Session, id) is string inJob)
        {
            _status = inJob;
            ApplyState();
            return;
        }
        // The results computed from it are listed first (FR-031): "Delete results" deletes them with the composition.
        IReadOnlyList<ResultRecord> results = JobsEntry.ResultsOfComposition(Session, id);
        bool confirmed = results.Count > 0
            ? await ConfirmResultsAsync(results, "Delete composition")
            : await Notice.ConfirmAsync(XamlRoot, "Delete this composition?",
                "Delete the composition \"" + _open.Name + "\". The support, the nail layout and the picture it uses stay in the project.",
                "Delete composition");
        if (!confirmed)
            return;
        (SessionResult result, string? problem) = await JobsEntry.DeleteCompositionAsync(Session, id);
        if (!result.Succeeded)
        {
            _status = problem ?? result.Reason;
            ApplyState();
            return;
        }
        string? failure = results.Count > 0 ? await RemoveResultsAsync(results) : null;
        _open = null;
        _status = failure ?? Deleted;
        await RefreshAsync();
        // The form is for a new composition again: its name is a free default, now that the deleted one is gone from the list.
        Quietly(() => NameBox.Text = FreeName());
    }

    // The name a new composition starts with: "New composition", or else the first of "New composition 2", "New composition 3"...
    // that no composition of the project has. The backend refuses two compositions of one name (jobs.cpp, check_compositions).
    private string FreeName()
    {
        string name = NewName;
        for (int n = 2; _compositions.Any(composition => composition.Name == name); n++)
            name = NewName + " " + n.ToString(CultureInfo.InvariantCulture);
        return name;
    }

    // The confirmation of the results a change of a composition takes with it (FR-031), through the dependents dialog, in the
    // wording of contracts/ui-composition.md. Its answer "Delete results" is the confirmation; Cancel keeps everything.
    private Task<bool> ConfirmResultsAsync(IReadOnlyList<ResultRecord> results, string title)
    {
        string description = "Deleting this composition deletes " + results.Count + (results.Count == 1 ? " result" : " results")
            + " computed from it";
        var items = results.Select(result => new DependentItem(Native.KindResult, result.Id, result.Name)).ToList();
        return DependentsDialog.AskAsync(XamlRoot, description, items, title, description + ". Delete them?",
            "Delete results", "Cancel");
    }

    // Removes the results the person confirmed, after the change of the composition (a refused change removes nothing). A result
    // has no dependents. Returns the reason when the removal failed, null when it is done.
    private async Task<string?> RemoveResultsAsync(IReadOnlyList<ResultRecord> results)
    {
        SessionResult removed = await Session.EditAsync(editor =>
        {
            foreach (ResultRecord result in results)
            {
                int rc = Native.EditorRemoveItem(editor, Native.KindResult, result.Id, 1);
                if (rc != 0)
                    return rc;
            }
            return 0;
        });
        return removed.Succeeded ? null : removed.Reason;
    }

    // ---- the state of the controls and the status line (T019 to T022, FR-042) ----

    // Sets a control's enabled state: disabled while there is no project, while the project is light (read-only), or while
    // the condition is false. Its help text is the reason; an enabled control has none.
    private void Enable(Control control, bool condition, string help)
    {
        string? reason = Session.HasProject ? Session.ReadOnlyReason : NoProjectReason;
        control.IsEnabled = reason == null && condition;
        AutomationProperties.SetHelpText(control, reason ?? (condition ? string.Empty : help));
    }

    private void ApplyState()
    {
        FrameInfo? frame = FrameChosen;
        LayoutInfo? layout = LayoutChosen;
        ImageItem? image = ImageChosen;
        string name = NameBox.Text.Trim();
        bool complete = frame != null && layout != null && image != null;
        bool editable = (Session.HasProject ? Session.ReadOnlyReason : NoProjectReason) == null;

        Enable(SupportBox, _frames.Count > 0, NoSupport);
        Enable(LayoutBox, frame != null, ChooseSupport);
        Enable(XBox, layout != null, ChooseLayoutFirst);
        Enable(YBox, layout != null, ChooseLayoutFirst);
        Enable(ImageBox, layout != null && _images.Length > 0, layout == null ? ChooseLayoutFirst : NoImage);
        ApplyPictureState(image != null);
        Enable(NameBox, image != null, ChooseImageFirst);
        Enable(SaveButton, complete && name.Length > 0, name.Length == 0 ? NameRequired : ChooseFirst);
        Enable(RenameButton, _open != null && name.Length > 0 && name != _open?.Name, "Choose a composition in the list and type a new name.");
        string? inJob = _open?.Id is uint openId ? JobsEntry.InJobReasonFor(Session, openId) : null;
        Enable(DeleteButton, _open != null && inJob == null, inJob ?? "Choose a composition in the list first.");
        CompositionList.IsEnabled = Session.HasProject;
        Stage.IsEnabled = editable && layout != null;

        ShowStatusLine();
        bool noLayout = layout == null;
        EmptyText.Text = noLayout ? Guidance() : string.Empty;
        EmptyText.Visibility = noLayout ? Visibility.Visible : Visibility.Collapsed;
    }

    // The state line beside Save: the outcome of the last action, else the next step.
    private void ShowStatusLine()
    {
        string shown = _status.Length > 0 ? _status : Guidance();
        StatusText.Text = shown;
        StatusText.Visibility = shown.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    // The next step the state asks for, in the wording of contracts/ui-composition.md (FR-042).
    private string Guidance()
    {
        if (!Session.HasProject)
            return NoProjectReason;
        FrameInfo? frame = FrameChosen;
        if (frame == null)
            return _frames.Count == 0 ? NoSupport : ChooseSupport;
        if (LayoutChosen == null)
            return _layouts.Any(layout => layout.Frame == frame.Id) ? ChooseLayout : NoLayoutForSupport;
        if (_images.Length == 0)
            return NoImage;
        if (ImageChosen == null)
            return ChooseImage;
        return NameBox.Text.Trim().Length == 0 ? NameRequired : string.Empty;
    }

    private string IncompleteText(string missing) => missing switch
    {
        "support" => "This composition is missing its support. Choose a support to use it.",
        "nail layout" => "This composition is missing its nail layout. Choose a nail layout to use it.",
        _ => "This composition is missing its image. Choose an image to use it.",
    };

    // The message of a composition the project no longer completes, on reopen (contracts/ui-composition.md).
    private string MissingText(CompositionParams composition)
    {
        string missing = MissingOf(composition);
        return missing.Length == 0 ? string.Empty : IncompleteText(missing);
    }

}
