using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// The nail layouts of the open project (spec 004, T063 and T064). The page shows the layouts of the session, edits
// the name, the shape, the minimum distance, the nail diameter and the nails of one layout, and imports a nail table. The Edit
// and Delete items of the "…" menu of a row are the only way to edit or delete a layout (a click on the row does nothing). It holds
// no rule of the project: every read and change goes through Session/LayoutStore.cs (the backend decides what is
// valid, and the dependents dialog asks before a change removes results).
//
// A layout is edited as a draft: the nails are a copy in unmanaged memory (NailSet) that the table shows in blocks
// (BlockSource), and nothing reaches the project until Save. A layout of a 3D support is listed read-only.
public sealed partial class LayoutsPage : Page
{
    // The page is two columns (stage and options) from this width (px); under it, one under the other.
    private const double TwoColumnsMinWidth = 960;
    private const double StackedStageHeight = 360;
    private const double ThumbnailSize = 48;
    private const int PreviewDots = 2000;
    private const string NoFile = "No file chosen";
    private const string NoProjectReason = "No project is open. Open or create one on the Project page.";
    private const string NoSupportReason = "Add a support first: a layout belongs to a support.";
    private const string ZoneHelp = "The zone the nails of the layout must lie in. Generate nails keeps to it, and a nail outside it is refused.";
    // The ids of the row menu, created in code (tests/ui/automation-ids.md, Nail layouts).
    private const string EditMenuId = "layouts.edit-menu-item";
    private const string DeleteMenuId = "layouts.delete-menu-item";
    private const string CountHelp = "The most nails the layout allows; 0 for no limit.";
    private const string CsvShape = "CSV coordinates";
    private const string CsvHelp = "Adds the nails of a table file as a new layout of this support.";
    private const string OffsetHelp = "The position of the layout on its support, in mm from the centre: x to the right, y downwards. " +
                                      "A position that leaves a nail outside the support is refused.";

    private static ProjectSession Session => ProjectState.Session;

    // Why the menu of the row of a layout on a 3D support is disabled.
    private static string ThreeDReason => "3D, planned. " + Unavailable.Find("support.3d")?.Reason;

    private readonly LayoutStore _store = new LayoutStore(ProjectState.Session);
    private IReadOnlyList<FrameInfo> _frames = Array.Empty<FrameInfo>();
    private IReadOnlyList<LayoutInfo> _layouts = Array.Empty<LayoutInfo>();
    private string _listKey = string.Empty;
    private int _nailsGeneration; // the session's NailsGeneration when the list and the open nails were read

    // The editor: an existing layout (_editing) or a new one (null while _editorOpen), its draft nails and what the
    // table shows of them.
    private bool _editorOpen;
    private LayoutInfo? _editing;
    private NailSet? _nails;
    private BlockSource<NailEditRow>? _source;
    private Task _loading = Task.CompletedTask;
    private int _openToken;

    // The polyline of a free silhouette zone, kept as stored (the panel has no way to draw one), and the guard of the
    // two controls of the number of nails, which follow each other.
    private double[]? _zonePolyline;
    private bool _syncingMax;

    // The offset of the open layout as the project stores it (the last position stored and checked), and the guard of the two
    // offset fields, which are written when the offset is shown.
    private (double X, double Y) _storedOffset;
    private bool _syncingOffset;

    // The Maximum number of nails slider: a logarithmic scale from 5 to 100,000 nails. Its handle holds log10 of the number, so an equal
    // move of the handle is an equal ratio; the number it gives is a whole number, which the field beside it shows.
    private const int MinSliderNails = 5;
    private const int MaxSliderNails = 100000;

    // A new layout starts with its nails evenly along the contour of its zone (or of its support), as many as its
    // number of nails. They follow the support, the zone and the number until the first edit of the table (_autoNails).
    private const int DefaultNailCount = 200;
    private bool _autoNails;
    private int _fillTicket;

    // True while the name is the description of the layout's shape (ShapeSpec.Description): it then follows the shape. It is
    // true for a new layout until the person types a name, and again when the person empties the name box. A layout that is
    // already in the project keeps its own name. _writtenName is the last name the page itself wrote in the name box:
    // TextChanged is raised later, for the page's own writes as for the person's typing, and tells them apart by the text.
    private bool _nameFollowsShape;
    private string _writtenName = string.Empty;

    private bool _busy;

    // Whether the rows of the table were built as editable, that is the read-only state at that time.
    private bool _rowsEditable;

    public LayoutsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);

        // The range moves the handle (it is clamped into it): the guard keeps that move from changing the field.
        _syncingMax = true;
        NailCountSlider.Maximum = NailCountToSlider(MaxSliderNails);
        NailCountSlider.Minimum = NailCountToSlider(MinSliderNails);
        _syncingMax = false;
        NailCountSlider.ThumbToolTipValueConverter = new NailCountTooltipConverter();
        NailShapePanel.SpecChanged += Zone_SpecChanged;
        NameBox.TextChanged += NameBox_TextChanged;
        LayoutPreview.ShapeResizeStarted += Preview_ShapeResizeStarted;
        LayoutPreview.ShapeResized += Preview_ShapeResized;
        // A position of the layout (a drag, or a value typed in the offset fields) is stored and checked by CheckPosition, and a
        // refused one is reported with its reason. A committed drag shows its offset in the fields.
        LayoutPreview.FitCheck = CheckPosition;
        LayoutPreview.MoveRefused += Preview_MoveRefused;
        LayoutPreview.LayoutOffsetCommitted += Preview_LayoutOffsetCommitted;

        // The page is cached by its frame: it listens to the project state only while it is shown.
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            OnSessionChanged();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;
        Reload();
        ShowList();
    }

    // ---- the list ----

    private void ProjectState_Changed(object? sender, EventArgs e) => OnSessionChanged();

    // The session changed: the list is read again when the project, its read-only state, its handles, the identifiers of
    // its layouts or the stored content of its supports changed, or when the nails of a layout changed (a nails run stores
    // them). The editor of a change made here reads the list itself.
    private void OnSessionChanged()
    {
        if (_busy)
            return;
        if (ListKey() != _listKey || Session.NailsGeneration != _nailsGeneration)
            Reload();
        else
            ApplyState();
    }

    // What the rows show, as a key: the read-only state, the handles, the identifiers of the layouts and of the supports,
    // and the supports as stored (a rename or a new outline changes their rows).
    private string ListKey() =>
        Session.HasProject
            ? Session.IsReadOnly + "|" + Session.HandleGeneration + "|" + string.Join(",", Session.Items(Native.KindLayout)) +
              "|" + string.Join(",", Session.Items(Native.KindFrame)) +
              "|" + string.Join("\n", _store.Frames().Select(frame => frame.Json))
            : string.Empty;

    // Reads the supports and the layouts of the project again and shows them. An editor whose layout is gone, or
    // whose project was replaced, is closed.
    private void Reload()
    {
        _listKey = ListKey();
        bool nailsChanged = Session.NailsGeneration != _nailsGeneration;
        _nailsGeneration = Session.NailsGeneration;
        _frames = Session.HasProject ? _store.Frames() : Array.Empty<FrameInfo>();
        _layouts = Session.HasProject ? _store.Layouts(_frames) : Array.Empty<LayoutInfo>();

        string? readOnly = ReadOnly.Reason(Session);
        List<LayoutListRow> rows = _layouts.Select(layout =>
            new LayoutListRow(layout, Thumbnail(_frames.Find(layout.Frame)), readOnly ?? (layout.Is3D ? ThreeDReason : null))).ToList();
        LayoutList.ItemsSource = rows;
        _ = ShowDrawingsAsync(rows);

        if (_editorOpen && (_editing != null && !_layouts.Any(layout => layout.Id == _editing.Id) || !Session.HasProject))
            ShowList();
        else if (_editing != null)
            _editing = _layouts.First(layout => layout.Id == _editing.Id); // the name and the count as the project has them now
        ApplyState();
        if (nailsChanged && _editorOpen && _editing != null)
            ReloadOpenNails(_editing);
    }

    // The nails of the open layout were stored outside this editor (a nails run): its draft is read again. The name and
    // the parameters shown stay as they are, so an edit that is not saved yet is kept.
    private void ReloadOpenNails(LayoutInfo layout)
    {
        CloseNails();
        _loading = LoadNailsAsync(layout, _openToken, _store.OpenNailsAsync(layout.Id));
    }

    // The states of the controls: no project, a light (read-only) project, no support to put a layout on, and the
    // selected layout (a 3D one cannot be removed). Each disabled control gives its reason as help text.
    private void ApplyState()
    {
        string? reason = ReadOnly.Reason(Session);
        bool hasProject = Session.HasProject;
        bool hasFrame = _frames.Any(frame => !frame.Is3D);

        string? addReason = !hasProject ? NoProjectReason : reason ?? (hasFrame ? null : NoSupportReason);
        AddLayoutButton.IsEnabled = addReason == null;
        AutomationProperties.SetHelpText(AddLayoutButton, addReason ?? "Adds a layout.");

        // The editor.
        ReadOnly.Apply(NameBox, Session);
        ReadOnly.Apply(NailDiameterBox, Session, "One diameter for all the nails of the layout. Its diameter is used by the drilling and the strings.");
        ReadOnly.Apply(MinDistanceBox, Session, "Smallest distance allowed between two nails.");
        ReadOnly.Apply(AddNailButton, Session);
        ReadOnly.Apply(SaveButton, Session);
        ReadOnly.Apply(FrameBox, Session, "The support of a layout is chosen when it is added and does not change.", _editing == null);
        ShowCsvRow();

        LayoutPreview.ReadOnly = reason != null;

        // The position of the layout: stored with the layout, so a new one (not in the project yet) has none to edit.
        ReadOnly.Apply(OffsetXBox, Session, _editing == null ? NotCheckedNew : OffsetHelp, _editing != null);
        ReadOnly.Apply(OffsetYBox, Session, _editing == null ? NotCheckedNew : OffsetHelp, _editing != null);

        // The limits of the layout: its zone and the number of nails it allows.
        ReadOnly.Apply(NailShapePanel, Session, ZoneHelp);
        ReadOnly.Apply(NailCountSlider, Session, CountHelp);
        ReadOnly.Apply(NailCountBox, Session, CountHelp);

        // The rows of the table carry the read-only state they were built with: the table is rebuilt when it changed.
        if (_nails != null && _rowsEditable == Session.IsReadOnly)
            RebuildTable();

        // The bar above the list.
        if (!hasProject)
            ShowStatus(InfoBarSeverity.Informational, NoProjectReason);
        else if (reason != null)
            ShowStatus(InfoBarSeverity.Informational, reason + " You can look at its layouts, but not change them.");
        else if (!hasFrame)
            ShowStatus(InfoBarSeverity.Informational, NoSupportReason);
        else if (StatusBar.Severity == InfoBarSeverity.Informational && StatusBar.Tag as string == "state")
            StatusBar.IsOpen = false;
    }

    // The table import is offered for a CSV coordinates shape only; a light project cannot run it.
    private void ShowCsvRow()
    {
        CsvRow.Visibility = NailShapePanel.Shape == CsvShape ? Visibility.Visible : Visibility.Collapsed;
        ReadOnly.Apply(ChooseCsvButton, Session, CsvHelp);
    }

    private void ShowStatus(InfoBarSeverity severity, string message, bool state = true)
    {
        StatusBar.Severity = severity;
        StatusBar.Message = message;
        StatusBar.Tag = state ? "state" : "outcome";
        StatusBar.IsOpen = true;
    }

    // ---- the row menu ----

    private void LayoutActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: LayoutListRow row } anchor)
            ShowMenu(anchor, row);
    }

    // Opens the menu of a row: Edit… and Delete. Nothing is shown while the row's button is disabled (a light project, a layout on
    // a 3D support) or while another operation runs.
    private void ShowMenu(FrameworkElement anchor, LayoutListRow row)
    {
        if (!row.CanEdit || _busy)
            return;
        var edit = new MenuFlyoutItem { Text = "Edit…" };
        AutomationProperties.SetAutomationId(edit, EditMenuId);
        AutomationProperties.SetName(edit, "Edit");
        edit.Click += (sender, args) => OpenEditor(row.Info);
        var delete = new MenuFlyoutItem { Text = "Delete" };
        AutomationProperties.SetAutomationId(delete, DeleteMenuId);
        AutomationProperties.SetName(delete, "Delete");
        delete.Click += async (sender, args) => await DeleteLayoutAsync(row.Info);

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(edit);
        flyout.Items.Add(delete);
        flyout.ShowAt(anchor);
    }

    private void AddLayout_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Deletes a layout. The dependents dialog lists the results that go with it; Cancel changes nothing.
    private async Task DeleteLayoutAsync(LayoutInfo layout)
    {
        if (_busy || layout.Is3D)
            return;
        _busy = true;
        try
        {
            SessionResult result = await _store.RemoveAsync(XamlRoot, layout);
            if (!result.Succeeded && !result.Cancelled)
                ReportFailure("Removing the layout \"" + layout.Name + "\"", result, "Try again once the cause is fixed.");
        }
        finally
        {
            _busy = false;
        }
        ShowList();
        Reload();
    }

    // ---- the editor ----

    // Shows a layout of the project, or a new one (null: a name, a support to choose and no nails).
    private void OpenEditor(LayoutInfo? layout)
    {
        CloseNails();
        _editorOpen = true;
        _editing = layout;
        int token = ++_openToken;

        IReadOnlyList<FrameInfo> supports = _frames.Where(frame => !frame.Is3D).ToList();
        FrameBox.ItemsSource = supports;
        FrameBox.SelectedItem = layout == null ? supports.FirstOrDefault() : supports.FirstOrDefault(frame => frame.Id == layout.Frame);

        _nameFollowsShape = layout == null;
        // An existing layout shows the defaults until its parameters are read (off the UI thread, see LoadAsync).
        ShowParams(new LayoutParams(LayoutStore.DefaultMinDistanceMm, LayoutStore.DefaultNailDiameterMm, false));
        SetName(layout?.Name ?? NailShapePanel.Spec.Description);
        ShowSaveLabel(adding: layout == null);
        NailTable.ItemsSource = null;
        NoNailsText.Visibility = Visibility.Collapsed;
        LayoutPreview.ResetView();
        _storedOffset = layout == null ? (0, 0) : _store.OffsetOf(layout.Id);
        ShowOffset(_storedOffset);
        RedrawPreview();
        ShowEditor();
        ApplyState();

        _autoNails = layout == null;
        if (layout == null)
        {
            _nails = NailSet.Empty();
            AttachNails(_nails);
            _loading = Task.CompletedTask;
            ShowMax(DefaultNailCount);
            _ = FillAlongContourAsync();
        }
        else
        {
            _loading = LoadAsync(layout, token);
        }
    }

    // The save button of a new layout adds it: it shows + with the name and the tooltip Add layout. An existing layout shows Save.
    private void ShowSaveLabel(bool adding)
    {
        SaveButton.Content = adding ? "+" : "Save";
        AutomationProperties.SetName(SaveButton, adding ? "Add layout" : "Save layout");
        ToolTipService.SetToolTip(SaveButton, adding ? "Add layout" : null);
    }

    private void ShowParams(LayoutParams shown)
    {
        NailDiameterBox.Value = shown.NailDiameterMm;
        MinDistanceBox.Text = shown.MinDistanceMm.ToString("R", CultureInfo.InvariantCulture);
        ShowMax(shown.MaxNails);
        ShowZone(shown.ZoneJson);
    }

    // The parameters (compute.json) and the nails of an existing layout, both read off the UI thread; the parameters
    // are shown first, then the nails are attached.
    private async Task LoadAsync(LayoutInfo layout, int token)
    {
        // The editor is opened in the background: the position check of a move needs it, and CheckPosition refuses until it is open.
        _ = Session.EnsureEditorAsync();
        Task<NailSet?> opening = _store.OpenNailsAsync(layout.Id);
        LayoutParams shown = await _store.ParamsOfAsync(layout.Id);
        if (token == _openToken)
            ShowParams(shown);
        await LoadNailsAsync(layout, token, opening);
    }

    // The nails of the layout, read in ranges from the reader (or from what this session staged) off the UI thread.
    private async Task LoadNailsAsync(LayoutInfo layout, int token, Task<NailSet?> opening)
    {
        NailSet? set = await opening;
        if (token != _openToken)
        {
            set?.Dispose(); // another layout was opened, or the editor closed, meanwhile
            return;
        }
        if (set == null)
        {
            Notice.Error("Reading the nails of the layout \"" + layout.Name + "\"",
                "The nails could not be read.", "The layout was not changed.", "Open the layout again, or reopen the project.");
            return;
        }
        _nails = set;
        AttachNails(set);
    }

    private void AttachNails(NailSet set)
    {
        set.Edited += Nails_Edited;
        RebuildTable();
        RedrawPreview();
    }

    // The table follows the draft: a new source after nails were added or removed (a moved or relabelled nail is
    // already shown by its row).
    private void RebuildTable()
    {
        BlockSource<NailEditRow>? old = _source;
        _source = null;
        if (_nails == null)
        {
            NailTable.ItemsSource = null;
            old?.Dispose();
            return;
        }
        NailSet set = _nails;
        bool editable = !Session.IsReadOnly;
        string editHelp = ReadOnly.Reason(Session) ?? string.Empty;
        _rowsEditable = editable;
        _source = new BlockSource<NailEditRow>(set.Count, BlockSource<NailEditRow>.DefaultBlockSize,
            (first, count) => set.ReadRows(first, count, editable, editHelp), NailEditRow.Placeholder);
        NailTable.ItemsSource = _source;
        old?.Dispose();
        NoNailsText.Visibility = set.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // A hand edit of the table ends the automatic nails: the draft is the person's from then on.
    private void Nails_Edited(object? sender, EventArgs e)
    {
        _autoNails = false;
        RedrawPreview();
    }

    // Closes the editor and frees the draft (the nails are in unmanaged memory).
    private void CloseNails()
    {
        _openToken++;
        if (_nails != null)
            _nails.Edited -= Nails_Edited;
        NailTable.ItemsSource = null;
        _source?.Dispose();
        _source = null;
        _nails?.Dispose();
        _nails = null;
    }

    // The list is the first view; the editor replaces it.
    private void ShowList()
    {
        CloseNails();
        _editorOpen = false;
        _editing = null;
        ListScroll.Visibility = Visibility.Visible;
        EditorScroll.Visibility = Visibility.Collapsed;
        LayoutList.SelectedItem = null;
        ApplyState();
    }

    private void ShowEditor()
    {
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
        ApplyEditorLayout(PageRoot.ActualWidth);
    }

    private void PageRoot_SizeChanged(object sender, SizeChangedEventArgs e) => ApplyEditorLayout(e.NewSize.Width);

    // Wide: the stage on the left and the options on the right, each as high as the page (the page does not scroll, the
    // options do when they must). Narrow: the stage, then the options, and the page scrolls.
    private void ApplyEditorLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        EditorScroll.VerticalScrollBarVisibility = twoColumns ? ScrollBarVisibility.Disabled : ScrollBarVisibility.Auto;
        OptionsScroll.VerticalScrollBarVisibility = twoColumns ? ScrollBarVisibility.Auto : ScrollBarVisibility.Disabled;
        OptionsColumn.Width = twoColumns ? new GridLength(440) : new GridLength(0);
        Grid.SetColumn(OptionsScroll, twoColumns ? 1 : 0);
        Grid.SetRow(OptionsScroll, twoColumns ? 0 : 3);
        Grid.SetRowSpan(OptionsScroll, twoColumns ? 3 : 1);
        EditorGrid.ColumnSpacing = twoColumns ? 24 : 0;
        StageHost.Height = twoColumns ? double.NaN : StackedStageHeight;
        StageRow.Height = twoColumns ? new GridLength(1, GridUnitType.Star) : GridLength.Auto;
    }

    // The number of nails the layout allows (0: no maximum), on both controls. A number outside the slider's range (or none)
    // leaves the handle at the nearest end of it.
    private void ShowMax(int max)
    {
        _syncingMax = true;
        NailCountBox.Value = max;
        NailCountSlider.Value = NailCountToSlider(Math.Clamp(max, MinSliderNails, MaxSliderNails));
        _syncingMax = false;
    }

    // The logarithm of a number of nails: the value of the handle.
    private static double NailCountToSlider(double count) => Math.Log10(count);

    // The whole number of nails a handle position gives, within the range of the slider.
    private static int SliderToNailCount(double value) =>
        double.IsNaN(value) ? MinSliderNails : (int)Math.Round(Math.Clamp(Math.Pow(10, value), MinSliderNails, MaxSliderNails));

    // The handle gives a whole number of nails: the field shows it, and the handle moves to the logarithm of that number.
    private void NailCountSlider_ValueChanged(object sender, Microsoft.UI.Xaml.Controls.Primitives.RangeBaseValueChangedEventArgs e)
    {
        if (_syncingMax)
            return;
        int count = SliderToNailCount(e.NewValue);
        _syncingMax = true;
        NailCountBox.Value = count;
        NailCountSlider.Value = NailCountToSlider(count);
        _syncingMax = false;
        _ = FillAlongContourAsync();
    }

    // The handle follows the field, within the range of the slider: no number (0, no maximum) leaves it at the minimum.
    private void NailCountBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingMax)
            return;
        double typed = double.IsNaN(sender.Value) ? MinSliderNails : sender.Value;
        _syncingMax = true;
        NailCountSlider.Value = NailCountToSlider(Math.Clamp(typed, MinSliderNails, MaxSliderNails));
        _syncingMax = false;
        _ = FillAlongContourAsync();
    }

    // The thumb tooltip of the Maximum number of nails slider: the whole number of nails the handle gives.
    private sealed class NailCountTooltipConverter : Microsoft.UI.Xaml.Data.IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language) =>
            SliderToNailCount((double)value).ToString(CultureInfo.InvariantCulture);

        public object ConvertBack(object value, Type targetType, object parameter, string language) =>
            throw new NotSupportedException();
    }

    // The nails of a new layout, evenly along the contour of its zone, else of its support (the outline placement of the
    // backend, the same as Generate nails). Asked again by each change of the support, the zone or the number of nails
    // while the table has not been edited; a short delay keeps a dragged slider from running at every step. A change the
    // backend refuses (a zone out of range, a minimum distance that is not a number) leaves the nails as they are.
    private async Task FillAlongContourAsync()
    {
        if (!_autoNails || !_editorOpen || _editing != null || !Session.HasProject || Session.IsReadOnly)
            return;
        int ticket = ++_fillTicket;
        await Task.Delay(250);
        if (ticket != _fillTicket || !_autoNails || !_editorOpen || _editing != null)
            return;
        FrameInfo? frame = CurrentFrame();
        int count = MaxNails();
        if (frame == null || count < 5 || !TryNumber(MinDistanceBox.Text, out double minDistance) || double.IsNaN(NailDiameterBox.Value))
            return;

        double[] outline = frame.Outline;
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        {
            double[]? zone = SupportStore.Resolve(NailShapePanel.Spec, _zonePolyline, out _);
            if (zone == null || zone.Length < 6)
                return;
            outline = zone;
            width = Extent(zone, 0);
            height = Extent(zone, 1);
        }
        var json = new System.Text.Json.Nodes.JsonObject
        {
            ["frame"] = frame.Id,
            ["layout"] = 0,
            ["placement"] = JobsEntry.PlacementOutline,
            ["computed_name"] = Guid.NewGuid().ToString("N"),
            ["count"] = count,
            ["seed"] = JobsEntry.NewSeed(),
            ["min_distance_mm"] = minDistance,
            ["nail_diameter_mm"] = NailDiameterBox.Value,
        };
        var request = new PlacementRequest(json.ToJsonString(), width, height, outline, Array.Empty<double[]>());
        PlacementRunOutcome outcome = await Session.RunPlacementAsync(request, null, System.Threading.CancellationToken.None);
        if (!outcome.Succeeded)
            return;
        if (ticket != _fillTicket || !_autoNails || !_editorOpen || _editing != null)
        {
            outcome.Nails!.Dispose();
            return;
        }
        if (_nails != null)
            _nails.Edited -= Nails_Edited;
        _nails?.Dispose();
        _nails = outcome.Nails;
        AttachNails(_nails!);
    }

    // The zone of the layout on the shape fields: the one stored with it, else the shape of its support.
    private void ShowZone(string? zoneJson)
    {
        double[]? polyline = null;
        ShapeSpec? spec = zoneJson == null ? null : SupportStore.ShapeFromParamsJson(zoneJson, out polyline);
        if (spec == null && CurrentFrame() is FrameInfo frame && !frame.Is3D)
        {
            // The default zone of a new nail layout is a circle inside its support, whatever the shape of the support. A layout
            // of the project that stores no zone keeps the shape of its support: its nails may lie anywhere on the support,
            // and a circle would refuse them when the layout is saved (nails.outside_zone).
            SupportItem? support = SupportStore.Read(Session).FirstOrDefault(item => item.Id == frame.Id);
            double side = _editing == null && support?.Spec is { } outline ? Math.Min(outline.WidthMm, outline.HeightMm) : 0;
            if (side > 0)
            {
                spec = new ShapeSpec("Circle", side, side, new ShapeDetails());
            }
            else
            {
                spec = support?.Spec;
                polyline = support?.Polyline;
            }
        }
        _zonePolyline = polyline;
        if (spec != null)
            NailShapePanel.SetSpec(spec);
        ApplyState();
        RedrawPreview(); // the shape of the layout is drawn from the zone just shown
    }

    // The person typed in the name box: the name no longer follows the shape, unless the box is now empty (it then takes the
    // description at the next change of the shape, and is saved as the description, never as an empty name).
    private void NameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (NameBox.Text != _writtenName)
            _nameFollowsShape = NameBox.Text.Length == 0;
    }

    // The name of the layout: the name box, or the description of its shape when the box is empty.
    private string NameOf(ShapeSpec spec) => NameBox.Text.Length > 0 ? NameBox.Text : spec.Description;

    // Writes the name box, which is then not taken for a name typed by the person.
    private void SetName(string name)
    {
        _writtenName = name;
        NameBox.Text = name;
    }

    // The shape as the panel had it when a handle of the stage was pressed: a resize scales these sizes, not the ones the previous
    // move wrote, so that a drag that goes back to its start gives back the start.
    private ShapeSpec _resizeStart = new ShapeSpec("Circle", 200, 200, new ShapeDetails());

    private void Preview_ShapeResizeStarted(object? sender, EventArgs e) => _resizeStart = NailShapePanel.Spec;

    // A handle of the shape was dragged: the width and the height of the shape follow it, in the fields as in the drawing. A shape
    // that is sized by its shorter side (a circle, a square...) keeps its proportions; the scale of the axis the pointer moved most
    // is used for both. A size has at most one decimal.
    private void Preview_ShapeResized(object? sender, ShapeScale scale)
    {
        double factorX = scale.X;
        double factorY = scale.Y;
        if (ShapeConfigPanel.UsesShorterSide(_resizeStart.Shape))
            factorX = factorY = Math.Abs(scale.X - 1) >= Math.Abs(scale.Y - 1) ? scale.X : scale.Y;
        NailShapePanel.SetSize(Math.Round(_resizeStart.WidthMm * factorX, 1), Math.Round(_resizeStart.HeightMm * factorY, 1));
    }

    // The message of a position the layout cannot take: a new layout has no stored position, and the editor must be open to store one.
    private const string NotCheckedNew = "The position of a new layout cannot be checked: save the layout, then move it.";
    private const string NotCheckedYet = "The position cannot be checked yet. Open the layout again.";

    // The check of a position of the layout, in mm from the centre of the support, as the stage and the offset fields ask for it.
    // The backend checks only the offset stored with the layout, so the position is stored first, then checked by the containment
    // check of the composition (the same check as the Composition tab). A position that does not fit, or cannot be stored, is
    // refused and the stored position is kept: the stage keeps its last valid position too.
    private CompositionFitAnswer CheckPosition(double x, double y)
    {
        LayoutInfo? layout = _editing;
        if (layout == null)
            return new CompositionFitAnswer(false, string.Empty, NotCheckedNew);
        if (Session.EditorHandle == 0)
            return new CompositionFitAnswer(false, string.Empty, NotCheckedYet);
        (double X, double Y) candidate = (x, y);
        if (candidate != _storedOffset && StoreOffset(layout.Id, candidate) is { } refusal)
            return new CompositionFitAnswer(false, string.Empty, refusal);
        CompositionFitAnswer answer = JobsEntry.CheckFitAsync(Session, layout.Frame, layout.Id).GetAwaiter().GetResult();
        if (answer.Fits)
        {
            _storedOffset = candidate;
            return answer;
        }
        string? restored = StoreOffset(layout.Id, _storedOffset);
        return restored == null ? answer : new CompositionFitAnswer(false, string.Empty, restored);
    }

    // Stores an offset of the layout: the reason when the session refuses it, null when it is stored. The check of a position
    // returns at once (FitCheck is synchronous), so the store is waited for on the UI thread, as CheckFitAsync is.
    private string? StoreOffset(uint layout, (double X, double Y) offset)
    {
        SessionResult stored = _store.SetOffset(layout, offset.X, offset.Y).GetAwaiter().GetResult();
        if (stored.Succeeded)
            return null;
        return "The offset of layout " + layout.ToString(CultureInfo.InvariantCulture) + " was not stored: " + stored.Reason;
    }

    // The stage refused a move: the status line says why, and the layout keeps its stored position.
    private void Preview_MoveRefused(object? sender, string message) => RefuseMove(message.Trim());

    // A drag ended: its offset is stored and checked (ApplyOffset), and the fields show the result.
    private void Preview_LayoutOffsetCommitted(object? sender, (double X, double Y) offset) => ApplyOffset(offset);

    // A value typed in one of the offset fields is stored and checked as a drag is. A NaN (an empty field) is not a position yet.
    private void OffsetBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingOffset || _editing == null || double.IsNaN(OffsetXBox.Value) || double.IsNaN(OffsetYBox.Value))
            return;
        ApplyOffset((OffsetXBox.Value, OffsetYBox.Value));
    }

    // Stores and checks a position of the layout (CheckPosition), then shows the stored position: a refused one leaves it as it
    // was and says why, and an accepted one clears the outcome line of an earlier refusal.
    private void ApplyOffset((double X, double Y) offset)
    {
        CompositionFitAnswer answer = CheckPosition(offset.X, offset.Y);
        ShowOffset(_storedOffset);
        if (!answer.Fits)
        {
            RefuseMove(answer.Message.Length > 0 ? answer.Message : "The position does not fit the support.");
            return;
        }
        if (StatusBar.Tag as string == "outcome")
            StatusBar.IsOpen = false;
    }

    // The outcome line of a refused position: the reason, and the position the layout keeps.
    private void RefuseMove(string reason)
    {
        (double x, double y) = _storedOffset;
        ShowStatus(InfoBarSeverity.Warning, "Move refused. " + reason + " The layout stays at x " +
            x.ToString("0.0", CultureInfo.InvariantCulture) + " mm, y " + y.ToString("0.0", CultureInfo.InvariantCulture) + " mm.", false);
    }

    // Shows an offset in the two fields and on the stage. The stage's setter only moves the drawing: nothing is checked or stored.
    private void ShowOffset((double X, double Y) offset)
    {
        _syncingOffset = true;
        OffsetXBox.Value = offset.X;
        OffsetYBox.Value = offset.Y;
        _syncingOffset = false;
        LayoutPreview.LayoutOffsetMm = offset;
    }

    // The zone changed: the name follows it while it can, the preview draws the new shape, and the nails of a new layout follow it.
    private void Zone_SpecChanged(object? sender, EventArgs e)
    {
        if (_nameFollowsShape && NameBox.Text != NailShapePanel.Spec.Description)
            SetName(NailShapePanel.Spec.Description);
        ShowCsvRow();
        RedrawPreview();
        _ = FillAlongContourAsync();
    }

    // Another support for a new layout: its zone starts as the shape of that support.
    private void Frame_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        LayoutPreview.LayoutOffsetMm = (0, 0);
        RedrawPreview();
        if (_editorOpen && _editing == null)
            ShowZone(null);
        _ = FillAlongContourAsync();
    }

    // The nails are drawn at the diameter of the field.
    private void NailDiameterBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => RedrawPreview();

    // The number of nails allowed (0: no maximum) and the zone, as the page shows them, for the save.
    private int MaxNails() => double.IsNaN(NailCountBox.Value) ? 0 : (int)Math.Clamp(NailCountBox.Value, 0, 100000);

    private string? ZoneJson() => SupportStore.ShapeJson(NailShapePanel.Spec, _zonePolyline);

    private FrameInfo? CurrentFrame() => FrameBox.SelectedItem as FrameInfo;

    // ---- nails ----

    // A new nail at the first point of the outline of the support (a boundary nail inside the support by
    // construction), else at its centre; the position is then edited in the table.
    private async void AddNail_Click(object sender, RoutedEventArgs e)
    {
        await _loading;
        if (_nails == null || Session.IsReadOnly)
            return;
        // The new nail starts on the outline of the zone of the layout (its first point, the zone being what the layout
        // saves and what the placements keep to), else of its support: a nail outside the zone is refused at the save, and
        // a corner of the support is outside a round zone.
        double[]? outline = SupportStore.Resolve(NailShapePanel.Spec, _zonePolyline, out _);
        if (outline == null || outline.Length < 2)
            outline = CurrentFrame() is { } frame && frame.Outline.Length >= 2 ? frame.Outline : null;
        bool onOutline = outline != null;
        double diameter = double.IsNaN(NailDiameterBox.Value) ? LayoutStore.DefaultNailDiameterMm : NailDiameterBox.Value;
        _nails.Add(_nails.NextId(), onOutline ? outline![0] : 0, onOutline ? outline![1] : 0, diameter,
                   onOutline ? 1u : 3u); // 1 boundary, 3 interior (loomora_nail.kind)
        RebuildTable();
    }

    private void RemoveNail_Click(object sender, RoutedEventArgs e)
    {
        if (_nails == null || (sender as FrameworkElement)?.DataContext is not NailEditRow row || !row.IsEditable)
            return;
        if (_nails.Remove(row))
        {
            RebuildTable();
        }
    }

    // ---- save ----

    // Adds the layout to the project, or saves the changes of an existing one. A change that removes results asks
    // first; Cancel leaves the editor open with what was typed.
    private async void SaveLayout_Click(object sender, RoutedEventArgs e)
    {
        if (_busy)
            return;
        _busy = true;
        try
        {
            await _loading;
            if (_nails == null)
                return;
            if (!TryNumber(MinDistanceBox.Text, out double minDistance))
            {
                Notice.Error("Saving the layout", "The minimum distance (mm) must be a number.",
                             "The layout was not changed.", "Type a number, then save again.");
                return;
            }
            double diameter = NailDiameterBox.Value;
            if (double.IsNaN(diameter))
            {
                Notice.Error("Saving the layout", "The nail diameter (mm) must be a number.",
                             "The layout was not changed.", "Type a number, then save again.");
                return;
            }
            FrameInfo? frame = CurrentFrame();
            if (_editing == null && frame == null)
            {
                Notice.Error("Adding the layout", "No support is chosen.", "The layout was not added.",
                             "Choose the support of the layout, then save again.");
                return;
            }
            string name = NameOf(NailShapePanel.Spec);
            var edit = new LayoutEdit(_editing, _editing?.Frame ?? frame!.Id, name, _nails, minDistance, diameter,
                                      MaxNails(), ZoneJson());
            SessionResult result = await _store.SaveAsync(XamlRoot, edit);
            if (result.Cancelled)
                return;
            if (!result.Succeeded)
            {
                ReportFailure(_editing == null ? "Adding the layout" : "Saving the layout", result,
                              "Correct the value the message names, then save again.");
                Reload();
                return;
            }
            LayoutDrawing.Forget(_editing?.Id ?? _store.LastAddedId);
        }
        finally
        {
            _busy = false;
        }
        ShowList();
        Reload();
    }

    // ---- import ----

    // The table import of the editor: the support of the layout is the one chosen in the dialog.
    private void ChooseCsv_Click(object sender, RoutedEventArgs e)
    {
        if (CurrentFrame() is { } support)
            _ = ImportAsync(support);
    }

    // Picks a nail table (CSV, TSV, JSON, SVG or DXF), checks it and adds its nails as a new layout of the support given,
    // selected in the dialog. The dialog stays open on an error and lists every error with its line and its reason: nothing
    // is imported unless the whole file is valid.
    private async Task ImportAsync(FrameInfo support)
    {
        List<FrameInfo> supports = _frames.Where(frame => !frame.Is3D).ToList();
        if (_busy || supports.Count == 0 || Session.IsReadOnly)
            return;
        _busy = true;
        try
        {
            ComboBox frameBox = new ComboBox { Header = "Support", MinWidth = 240, ItemsSource = supports, SelectedItem = supports.Find(frame => frame.Id == support.Id) };
            AutomationProperties.SetName(frameBox, "Support of the imported layout");
            AutomationProperties.SetAutomationId(frameBox, "layouts.import-frame-combo");
            TextBlock fileText = new TextBlock { Text = NoFile };
            AutomationProperties.SetAutomationId(fileText, "layouts.import-file-text");
            const string chooseText = "Choose table file…";
            Button choose = new Button { Content = chooseText };
            AutomationProperties.SetName(choose, chooseText);
            AutomationProperties.SetAutomationId(choose, "layouts.import-file-button");
            TextBlock summary = new TextBlock { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed };
            AutomationProperties.SetAutomationId(summary, "layouts.import-summary-text");
            StackPanel issues = new StackPanel { Spacing = 4 };
            AutomationProperties.SetAutomationId(issues, "layouts.import-issues-list");
            AutomationProperties.SetName(issues, "Errors of the file");

            string? path = null;
            choose.Click += async (s, a) =>
            {
                nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
                string[] types = { ".csv", ".tsv", ".json", ".svg", ".dxf" };
                string? picked = await Pickers.PickOpenFileAsync(handle, types);
                if (picked == null)
                    return;
                path = picked;
                fileText.Text = Path.GetFileName(picked);
                summary.Visibility = Visibility.Collapsed;
                issues.Children.Clear();
            };

            StackPanel content = new StackPanel { Spacing = 16 };
            content.Children.Add(new TextBlock
            {
                Text = "A CSV or TSV table needs a header with x and y (id, label, diameter and kind are optional). JSON, SVG and DXF files are read too. Units are millimetres.",
                TextWrapping = TextWrapping.Wrap,
                Opacity = 0.7,
            });
            content.Children.Add(frameBox);
            StackPanel file = new StackPanel { Spacing = 8 };
            file.Children.Add(choose);
            file.Children.Add(fileText);
            content.Children.Add(file);
            content.Children.Add(summary);
            content.Children.Add(new ScrollViewer { MaxHeight = 220, Content = issues });

            ContentDialog dialog = new ContentDialog
            {
                XamlRoot = XamlRoot,
                Title = "Import table",
                Content = content,
                PrimaryButtonText = "Import",
                CloseButtonText = "Cancel",
                DefaultButton = ContentDialogButton.Primary,
            };
            dialog.Opened += (s, a) =>
            {
                UnsavedPrompt.Name(dialog, "PrimaryButton", "layouts.import-confirm-button", "Import");
                UnsavedPrompt.Name(dialog, "CloseButton", "layouts.import-cancel-button", "Cancel");
            };

            ImportOutcome? imported = null;
            FrameInfo? target = null;
            dialog.PrimaryButtonClick += async (s, args) =>
            {
                ContentDialogButtonClickDeferral deferral = args.GetDeferral();
                try
                {
                    args.Cancel = true; // the dialog closes only when the file was read without an error
                    issues.Children.Clear();
                    if (path == null || frameBox.SelectedItem is not FrameInfo frame)
                    {
                        ShowSummary(summary, "Choose a file first.");
                        return;
                    }
                    int format = LayoutStore.FormatOf(path);
                    if (format == 0)
                    {
                        ShowSummary(summary, "This file type cannot be imported. Choose a CSV, TSV, JSON, SVG or DXF file.");
                        return;
                    }
                    ShowSummary(summary, "Reading the file…");
                    ImportOutcome outcome = await _store.ImportAsync(path, format, frame, LayoutStore.DefaultMinDistanceMm);
                    if (!outcome.Succeeded)
                    {
                        int errors = outcome.Issues.Count(issue => issue.IsError);
                        ShowSummary(summary, (errors > 0
                            ? errors + (errors == 1 ? " error" : " errors") + " in the file. "
                            : outcome.Reason + " ") + "Nothing was imported. Correct the file, choose it again, then import.");
                        foreach (SessionIssue issue in outcome.Issues.Where(issue => issue.IsError))
                            issues.Children.Add(new TextBlock { Text = issue.Message, TextWrapping = TextWrapping.Wrap });
                        Notice.Error("Importing \"" + Path.GetFileName(path) + "\"", outcome.Reason,
                                     "Nothing was imported and the project was not changed.", "Correct the file, then import it again.");
                        return;
                    }
                    imported = outcome;
                    target = frame;
                    args.Cancel = false;
                }
                finally
                {
                    deferral.Complete();
                }
            };

            ContentDialogResult answer = await dialog.ShowAsync();
            if (answer != ContentDialogResult.Primary || imported?.Nails == null || target == null || path == null)
            {
                imported?.Nails?.Dispose();
                return;
            }
            await AddImportedAsync(imported, target, Path.GetFileNameWithoutExtension(path));
        }
        finally
        {
            _busy = false;
        }
    }

    private static void ShowSummary(TextBlock summary, string text)
    {
        summary.Text = text;
        summary.Visibility = Visibility.Visible;
    }

    // Adds the nails of a valid import as a layout named after the file; the warnings of the check are shown.
    private async Task AddImportedAsync(ImportOutcome imported, FrameInfo frame, string name)
    {
        NailSet nails = imported.Nails!;
        try
        {
            int count = nails.Count;
            var edit = new LayoutEdit(null, frame.Id, name, nails, LayoutStore.DefaultMinDistanceMm, LayoutStore.DefaultNailDiameterMm);
            SessionResult result = await _store.SaveAsync(XamlRoot, edit);
            if (!result.Succeeded)
            {
                if (!result.Cancelled)
                    ReportFailure("Importing \"" + name + "\"", result, "Correct the file, then import it again.");
                return;
            }
            int warnings = imported.Issues.Count(issue => !issue.IsError);
            string message = "Imported " + count.ToString(CultureInfo.InvariantCulture) + (count == 1 ? " nail" : " nails") +
                " into the new layout \"" + name + "\"" +
                (warnings == 0 ? "." : " with " + warnings + (warnings == 1 ? " warning: " : " warnings: ") +
                 string.Join(" ", imported.Issues.Where(issue => !issue.IsError).Take(3).Select(issue => issue.Message)));
            ShowList();
            Reload();
            ShowStatus(InfoBarSeverity.Success, message, false);
            ShellWindow.Current?.Notify(message);
        }
        finally
        {
            nails.Dispose();
        }
    }

    // ---- messages ----

    private static void ReportFailure(string operation, SessionResult result, string nextStep)
    {
        string step = result.Code == ProjectSession.ErrRefused
            ? "Wait for the other operation to finish, then try again."
            : nextStep;
        Notice.Error(operation, result.Reason, result.Unchanged, step);
    }

    // A number typed in the page: the invariant form first, then the form of the current culture.
    private static bool TryNumber(string text, out double value) =>
        double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out value) ||
        double.TryParse(text, NumberStyles.Float, CultureInfo.CurrentCulture, out value);

    // ---- the drawings ----

    // The drawings of the editor's stage: the outline of the support (solid), the shape of the layout (its zone as the panel shows
    // it, dashed) and its nails (dots). At most PreviewDots nails are drawn, evenly spread.
    private void RedrawPreview()
    {
        if (LayoutPreview == null || PreviewHint == null)
            return;
        FrameInfo? frame = CurrentFrame();
        SupportOutlineMm? support = null;
        SupportOutlineMm? shape = null;
        IReadOnlyList<(double X, double Y)> dots = Array.Empty<(double, double)>();
        if (frame != null)
        {
            support = CompositionStage.OutlineOf(frame);
            double[]? zone = SupportStore.Resolve(NailShapePanel.Spec, _zonePolyline, out _);
            shape = zone == null ? null : SupportStage.OutlineOf(zone);
            if (_nails != null)
                dots = _nails.Sample(PreviewDots);
        }
        double diameter = double.IsNaN(NailDiameterBox.Value) ? LayoutStore.DefaultNailDiameterMm : NailDiameterBox.Value;
        LayoutPreview.SetSupportColour(SupportColourOf(frame));
        LayoutPreview.Show(support, shape, dots, diameter);

        long count = _nails?.Count ?? _editing?.NailCount ?? 0;
        LayoutPreview.NailCount = count;
        PreviewHint.Text = frame == null
            ? "Choose a support to see its outline."
            : count == 0
                ? "No nails yet. Add nails in the table, or import them."
                : count + " nails in the " + frame.WidthMm.ToString("0.##", CultureInfo.InvariantCulture) + " × " +
                  frame.HeightMm.ToString("0.##", CultureInfo.InvariantCulture) + " mm support.";
    }

    // The colour of a support as its editor keeps it (SupportItem.Background, "#rrggbb"): SupportStore.DefaultBackground when the
    // support has none, and for no support.
    private string SupportColourOf(FrameInfo? frame) =>
        frame == null
            ? SupportStore.DefaultBackground
            : (SupportStore.Read(Session).FirstOrDefault(item => item.Id == frame.Id)?.Background ?? SupportStore.DefaultBackground);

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

    // The drawings of each layout of the list, in its 48 px thumbnail, read off the UI thread one layout after the other: the
    // shape of the layout (its zone, else the outline of its support) and its nails (at most ThumbnailDots, evenly spread).
    private const int ThumbnailDots = 150;
    private int _dotsTicket;

    private async Task ShowDrawingsAsync(List<LayoutListRow> rows)
    {
        int ticket = ++_dotsTicket;
        foreach (LayoutListRow row in rows)
        {
            if (ticket != _dotsTicket)
                return;
            LayoutInfo layout = row.Info;
            FrameInfo? frame = _frames.Find(layout.Frame);
            if (layout.Is3D || frame == null)
                continue;
            LayoutParams parameters = await _store.ParamsOfAsync(layout.Id);
            if (ticket != _dotsTicket)
                return;
            row.Shape = LayoutDrawing.ShapeGeometry(frame, LayoutDrawing.ZoneOf(parameters.ZoneJson), ThumbnailSize);
            if (layout.NailCount == 0)
                continue;
            List<(double X, double Y)>? nails = await LayoutDrawing.SampleAsync(_store, Session, layout);
            if (nails == null || ticket != _dotsTicket)
                continue;
            int stride = Math.Max(1, (nails.Count + ThumbnailDots - 1) / ThumbnailDots);
            row.Dots = LayoutDrawing.Dots(frame, nails.Where((_, index) => index % stride == 0), ThumbnailSize, 1);
        }
    }

    // The thumbnail of a layout in the list: the outline of its support in 48 px, not filled.
    private static Geometry? Thumbnail(FrameInfo? frame) => frame == null ? null : LayoutDrawing.Outline(frame, ThumbnailSize);
}

// A layout as the list shows it: its name, "3D, planned" for a layout of a 3D support (nothing for the others), and
// the outline of its support. ToString is the name, which is what assistive technology reads for the row.
internal sealed class LayoutListRow : System.ComponentModel.INotifyPropertyChanged
{
    internal LayoutListRow(LayoutInfo info, Geometry? thumbnail, string? blocked)
    {
        Info = info;
        Thumbnail = thumbnail;
        Blocked = blocked;
    }

    public LayoutInfo Info { get; }

    public string Name => Info.Name;

    // The support the layout belongs to, then whether that support is 3D (planned, read-only).
    public string Summary => "Support: " + Info.SupportName + (Info.Is3D ? ", 3D, planned" : string.Empty);

    public Geometry? Thumbnail { get; }

    // Why the menu of the row cannot open (a light project, a layout on a 3D support); null when it can.
    private string? Blocked { get; }

    public bool CanEdit => Blocked == null;

    public string ActionsName => "Edit or delete " + Name;

    public string ActionsHelp => Blocked ?? "Edits or deletes this layout.";

    // The "..." button of the row: the identifier of the layout is in its id.
    public string ActionsId => "layouts.layout" + Info.Id.ToString(CultureInfo.InvariantCulture) + "-actions-button";

    // The styles of the drawings, from DrawingStyle: the thickness of the support, the brush, thickness and dashes of the layout's
    // shape, and the brush of the nails. Each row holds its own objects, as the bindings of the item template need.
    public double SupportThickness => DrawingStyle.SupportThickness;

    public Brush ShapeBrush { get; } = DrawingStyle.Brush(DrawingStyle.ShapeColor);

    public double ShapeThickness => DrawingStyle.ShapeThickness;

    public DoubleCollection ShapeDashes { get; } = DrawingStyle.ShapeDashes();

    public Brush DotBrush { get; } = DrawingStyle.Brush(DrawingStyle.NailColor);

    private Geometry? shape;

    // The shape of the layout (its zone, else the outline of its support) drawn dashed in the thumbnail, set when it is read.
    public Geometry? Shape
    {
        get => shape;
        set
        {
            shape = value;
            PropertyChanged?.Invoke(this, new System.ComponentModel.PropertyChangedEventArgs(nameof(Shape)));
        }
    }

    private Geometry? dots;

    // The nails of the layout drawn on the outline, set when they are read.
    public Geometry? Dots
    {
        get => dots;
        set
        {
            dots = value;
            PropertyChanged?.Invoke(this, new System.ComponentModel.PropertyChangedEventArgs(nameof(Dots)));
        }
    }

    public event System.ComponentModel.PropertyChangedEventHandler? PropertyChanged;

    public override string ToString() => Name;
}
