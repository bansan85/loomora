using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// The sub-tabs of the support editor, in the order of the SelectorBar (SupportsPage.xaml).
internal enum SupportTab
{
    Shape,
    FixedNails,
}

// The supports page: the frames of the open project (ProjectSession), edited through the shape module. The page
// draws; the ranges, the outline and the frame JSON come from the backend (Prototype/SupportStore.cs).
public sealed partial class SupportsPage : Page, IEditorTab, ISubWindowTab
{
    // The width of the rail of fields of both sub-tabs (px), the Width of ShapeRailColumn and FixedRailColumn in SupportsPage.xaml.
    internal const double RailWidth = 340;

    // The page width (px) from which the rail stands beside the stage. Narrower, the rail goes under the stage.
    private const double TwoColumnsMinWidth = 960;

    // The shape tiles of the picker: a tile is at least this wide (px), and a row holds at most MaxTilesPerRow tiles.
    private const double TileMinWidth = 144;
    private const int MaxTilesPerRow = 5;
    // The widest content of the picker (px), equal to the MaxWidth of its StackPanel in SupportsPage.xaml.
    private const double PickerMaxWidth = 768;
    // The padding of the picker content on each side (px), equal to the Padding of its StackPanel in SupportsPage.xaml.
    private const double PickerPadding = 24;
    // The width and the height (mm) of a new support: the default of its picker tile.
    private const double NewSupportSizeMm = 200;
    private const string FreeSilhouette = "CSV coordinates";
    private const string NoFileChosen = "No file chosen";
    private static readonly FieldRule ZoneXRule = ShapeFieldRules.ZonePosition("X (mm from the centre)");
    private static readonly FieldRule ZoneYRule = ShapeFieldRules.ZonePosition("Y (mm from the centre)");
    private const string BusyReason = "Another operation is in progress.";
    private const string RemoveHelp = "Removes the support with its fixed nail sets, Strings and results, after a confirmation that lists them.";
    private const string ColourHelp = "Opens the colour picker. The support takes the colour you confirm.";

    // The ids of the row menu, created in code (tests/ui/automation-ids.md, Supports).
    private const string EditMenuId = "supports.edit-menu-item";
    private const string RemoveMenuId = "supports.remove-menu-item";
    private const string AddLabel = "Add support";
    private const string EditLabel = "Edit";

    private static ProjectSession Session => ProjectState.Session;

    // The frames of the project, in display order (a 3D frame is a read-only row).
    private readonly ObservableCollection<SupportItem> _supports = new ObservableCollection<SupportItem>();

    // The zones of the support being edited: copies, so that the support keeps its own zones until it is saved.
    private readonly ObservableCollection<ZoneItem> _zones = new ObservableCollection<ZoneItem>();

    // The position fields of the zone being edited: a position out of range is flagged and not taken.
    private readonly FieldGate _zoneGate = new FieldGate();

    // The support being edited (null for a new one), the polyline of its free silhouette (null for another shape) and
    // the parameters it had when the editor was opened, to tell a change of the shape from a change of the name alone.
    private SupportItem? _editing;
    private double[]? _polyline;
    private string _loadedSignature = string.Empty;

    // The stores of the editor, one after the other (StoreAsync): a tab switch or a leave waits for a store in progress.
    private readonly SerialWork _stores = new SerialWork();

    // The colour of the support being edited, "#rrggbb" in lower case.
    private string _background = SupportStore.DefaultBackground;

    // True while the name is the description of the shape (ShapeSpec.Description): it then follows the shape. It is true for a
    // new support until the person types a name, and again when the person empties the name box. A support of the project follows
    // its shape too while its stored name is that description (NameFollowsShape). _writtenName is the last name the page itself wrote in the name box: TextChanged is raised
    // later, for the page's own writes as for the person's typing, and tells them apart by the text.
    private bool _nameFollowsShape;
    private string _writtenName = string.Empty;

    // The project the page shows: a change of it closes the editor.
    private string _projectKey = string.Empty;

    // True while the zone editor is filled from a zone (its changes are then not written back to the zone), while the
    // list is filled from the session, and while a change is made through the session.
    private bool _loadingZone;
    private bool _reloading;
    private bool _working;

    // The sub-tab the editor shows. _tabLoading is True while the SelectorBar is set from the page, so its change does nothing.
    private SupportTab _tab = SupportTab.Shape;
    private bool _tabLoading;

    // Ends the pending calls when the page is left. A new source starts each time the page is loaded.
    private CancellationTokenSource _lifetime = new CancellationTokenSource();

    // Ends the fixed nail runs and their stores: a removed set or another project ends them (EndFixedRuns). Leaving the page does not.
    private CancellationTokenSource _runs = new CancellationTokenSource();

    public SupportsPage()
    {
        InitializeComponent();
        InitStage();
        InitFixedNails();
        _fixedRun = new LatestRunner(RunFixedJobAsync);
        // The images of the introduction of the list (ExplodedView).
        IntroImage.Source = ExplodedView.Source(ExplodedView.SupportFile);
        IntroPlainImage.Source = ExplodedView.Source(ExplodedView.PlainFile);
        Notice.WireAll(this);
        // Reading a CSV file is not available in this version (Session/Unavailable.cs): the button is shown disabled.
        Unavailable.Apply(ChooseCsvButton, "support.csv");
        // The CSV coordinates tile of the picker: disabled, with the same reason as its help text.
        Unavailable.Apply(CsvShapeTile, "support.csv");
        SupportList.ItemsSource = _supports;
        ZoneList.ItemsSource = _zones;
        SupportShape.SpecChanged += Shape_SpecChanged;
        SupportShape.Committed += Shape_Committed;
        NameBox.TextChanged += NameBox_TextChanged;
        NameBox.LostFocus += NameBox_LostFocus;
        NameBox.KeyDown += NameBox_KeyDown;
        ZoneList.SelectionChanged += ZoneList_SelectionChanged;
        ZoneXBox.ValueChanged += ZonePosition_ValueChanged;
        ZoneYBox.ValueChanged += ZonePosition_ValueChanged;
        _zoneGate.Add(ZoneXBox, ZoneXFrame, ZoneXRule.Problem, ZoneEditorShown);
        _zoneGate.Add(ZoneYBox, ZoneYFrame, ZoneYRule.Problem, ZoneEditorShown);
        Loaded += SupportsPage_Loaded;
        Unloaded += SupportsPage_Unloaded;
        _projectKey = ProjectKey();
        Reload();
        ShowList();
        ApplyReadOnly();
    }

    // Each time the tab is opened, the highlighted layer of the introduction image blinks.
    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        ExplodedView.Blink(IntroImage, IntroPlainImage);
    }

    // The one stage of the editor, shared by the sub-tabs: Shape draws the support alone (DrawShapeStage), Fixed nails adds the
    // nailing area and the nails of the chosen set (ShowFixedStageAsync). A drag of the nailing area moves the set of Fixed nails.
    private void InitStage()
    {
        SupportStage.StageId = "supports.stage";
        SupportStage.ViewIdPrefix = "supports";
        SupportStage.Readout = StageReadout.SupportSize;
        SupportStage.ReadOnly = true;
        SupportStage.LayoutMode = true;
        // The stage starts with the state of its check box. JobStage keeps its default off, as the String page uses it.
        SupportStage.EnlargeNails = EnlargeNailsBox.IsChecked == true;
        SupportStage.LayoutOffsetCommitted += FixedStage_LayoutOffsetCommitted;
        SupportStage.NailingAreaResized += FixedStage_NailingAreaResized;
    }

    private static string ProjectKey() => Session.HasProject ? Session.Path + "|" + Session.ProjectId : string.Empty;

    // ---- the session ----

    // While changes of the session keep coming, the page is refreshed once per RefreshIntervalMs, and once after the last change. A
    // held key makes one change per step, so the page follows the hold without being reloaded at each step.
    private const int RefreshIntervalMs = 100;
    private DispatcherQueueTimer? _sessionRefresh;
    private bool _sessionRefreshWaiting;

    // A change of the session starts the wait for the refresh (RefreshAfterSessionChange), unless one is already waiting. A change
    // may be raised on a worker thread, so the wait starts on the dispatcher.
    private void Session_Changed(object? sender, EventArgs e)
    {
        if (!DispatcherQueue.TryEnqueue(StartSessionRefresh))
            RefreshAfterSessionChange();
    }

    private void StartSessionRefresh()
    {
        // A change queued before Unloaded runs after it: the refresh is not started then.
        if (!IsListeningToSession || _sessionRefreshWaiting)
            return;
        _sessionRefreshWaiting = true;
        if (_sessionRefresh == null)
        {
            _sessionRefresh = DispatcherQueue.CreateTimer();
            _sessionRefresh.Interval = TimeSpan.FromMilliseconds(RefreshIntervalMs);
            _sessionRefresh.IsRepeating = false;
            _sessionRefresh.Tick += (sender, e) =>
            {
                _sessionRefreshWaiting = false;
                RefreshAfterSessionChange();
            };
        }
        _sessionRefresh.Start();
    }

    // The frames are read again after every change of the session (an edit, an Open, a New, a Save). The editor is
    // closed when the project is another one, or when the support it shows is no longer in it.
    private void RefreshAfterSessionChange()
    {
        Reload();
        ApplyReadOnly();
        string key = ProjectKey();
        bool other = key != _projectKey;
        _projectKey = key;
        if (other)
            EndFixedRuns(FixedRunEnd.ProjectClosed);
        bool editorStale = EditorScroll.Visibility == Visibility.Visible && !_working
            && (other || (_editing != null && !_supports.Any(support => support.Id == _editing.Id)));
        bool pickerStale = PickerScroll.Visibility == Visibility.Visible && other;
        if (editorStale || pickerStale)
            ShowList();
        else if (EditorOpen && _tab == SupportTab.FixedNails)
            RefreshFixedNails();
    }

    // Counts the reloads of the list. A nail read that started for an earlier list is dropped when it ends (ReadSingleSetDotsAsync).
    private int _reloadTicket;

    private void Reload()
    {
        IReadOnlyList<LayoutInfo> sets = ReadLayouts();
        IReadOnlyList<SupportItem> rows = WithNailSets(SupportStore.Read(Session), sets);
        _reloading = true;
        try
        {
            _supports.Clear();
            foreach (SupportItem row in rows)
                _supports.Add(row);
        }
        finally
        {
            _reloading = false;
        }
        int ticket = ++_reloadTicket;
        _ = ReadSingleSetDotsAsync(rows, sets, ticket);
    }

    // The layouts of the project, which are its nail sets, with their frames. Read on the UI thread, as the editor they may come from
    // is held there. Empty without a project.
    private static IReadOnlyList<LayoutInfo> ReadLayouts()
    {
        if (!Session.HasProject)
            return Array.Empty<LayoutInfo>();
        var store = new LayoutStore(Session);
        return store.Layouts(store.Frames());
    }

    // The rows with the count of their nail sets (SupportStore.NailSetsOf).
    private static IReadOnlyList<SupportItem> WithNailSets(IReadOnlyList<SupportItem> rows, IReadOnlyList<LayoutInfo> sets) =>
        rows.Select(row => row with { NailSets = new SupportNailSets(SupportStore.NailSetsOf(row.Id, sets)) }).ToList();

    // Draws the nails of each 2D support with a single set on its thumbnail. The nails are read off the UI thread (LayoutDrawing.SampleAsync)
    // and placed as the outline is (SupportPoints.FitNails). A read that ends after another reload is dropped: its rows are not shown.
    private async Task ReadSingleSetDotsAsync(IReadOnlyList<SupportItem> rows, IReadOnlyList<LayoutInfo> sets, int ticket)
    {
        var store = new LayoutStore(Session);
        foreach (SupportItem support in rows.Where(item => item.NailSets.Count == 1))
        {
            LayoutInfo layout = sets.First(item => item.Frame == support.Id && !item.Is3D);
            List<(double X, double Y)>? nails = await SampleSetAsync(store, layout, support.Name);
            if (ticket != _reloadTicket)
                return;
            if (nails == null)
                continue;
            var points = SupportPoints.FitNails(support.StoredOutline, nails, SupportItem.ThumbnailSide);
            if (points != null)
                support.NailSets.Dots = LayoutDrawing.DotsAt(points, SupportItem.NailDotRadius);
        }
    }

    // The nails of a fixed nail set, or null when they cannot be read: the reason is logged, and the row keeps its outline.
    private async Task<List<(double X, double Y)>?> SampleSetAsync(LayoutStore store, LayoutInfo layout, string support)
    {
        string which = "fixed nail set " + layout.Name + " of support " + support;
        try
        {
            List<(double X, double Y)>? nails = await LayoutDrawing.SampleAsync(store, Session, layout);
            if (nails == null)
                Console.Error.WriteLine("loomora: the nails of " + which + " could not be read.");
            return nails;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("loomora: reading the nails of " + which + " failed: " + ex);
            return null;
        }
    }

    // True between Loaded and Unloaded. The page listens to the session only then: a page that is not shown is not refreshed.
    internal bool IsListeningToSession { get; private set; }

    // ShellWindow.ThemeChanged is static, so the page listens to it only while it is loaded. A change of theme rebuilds the rows,
    // whose outlines read the accent when they are bound, and redraws the open editor, whose preview keeps the brush it was given.
    internal void SupportsPage_Loaded(object sender, RoutedEventArgs e)
    {
        _lifetime = new CancellationTokenSource();
        ShellWindow.ThemeChanged += ShellWindow_ThemeChanged;
        Session.Changed -= Session_Changed;
        Session.Changed += Session_Changed;
        IsListeningToSession = true;
    }

    // Stops the session listener and the pending refresh: the refresh flag is cleared, so the next load starts a new one.
    internal void SupportsPage_Unloaded(object sender, RoutedEventArgs e)
    {
        ShellWindow.ThemeChanged -= ShellWindow_ThemeChanged;
        Session.Changed -= Session_Changed;
        IsListeningToSession = false;
        _sessionRefresh?.Stop();
        _sessionRefreshWaiting = false;
        _lifetime.Cancel();
    }

    // The theme itself is not needed: the outlines read the accent of the theme in use when they are drawn.
    private void ShellWindow_ThemeChanged(ElementTheme theme)
    {
        Reload();
        if (!EditorOpen)
            return;
        RedrawShape();
        if (_tab == SupportTab.FixedNails)
        {
            // The key does not hold the theme, so the stage draws again.
            _drawnStage = null;
            _ = ShowFixedStageAsync();
        }
    }

    // A light project is read-only (Session/ReadOnly.cs): every editing control is disabled, with the reason as help.
    private void ApplyReadOnly()
    {
        string? reason = ReadOnly.Apply(AddSupportButton, Session);
        ReadOnly.Apply(NameBox, Session);
        ReadOnly.Apply(ColourButton, Session, ColourHelp);
        ReadOnly.Apply(SupportShape, Session);
        ReadOnly.Apply(AddZoneButton, Session);
        ReadOnly.Apply(RemoveZoneButton, Session, "Removes the zone selected in the list.");
        ReadOnly.Apply(ZoneSupportBox, Session, "A support already defined in the list: its shape is copied to the zone.");
        ReadOnly.Apply(ZoneXBox, Session);
        ReadOnly.Apply(ZoneYBox, Session);
        SupportList.CanReorderItems = reason == null;
        SupportList.AllowDrop = reason == null;
        ZoneList.CanReorderItems = reason == null;
        ZoneList.AllowDrop = reason == null;
        ReadOnlyBar.Margin = reason != null ? new Thickness(24, 8, 24, 0) : new Thickness(0);
        ReadOnlyBar.IsOpen = reason != null;
        ReadOnlyBar.Message = reason == null ? string.Empty : reason + " The supports can be read, not changed.";
        ApplyFixedState();
    }

    // ---- the list ----

    // The "…" button of a row opens its menu. The button of a 3D support is disabled: it has no action (SupportItem.CanEdit).
    private void SupportActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: SupportItem support } anchor)
            ShowMenu(anchor, support);
    }

    // A press on the "…" button is not a click on its row (the row would open the editor too).
    private void SupportActions_Tapped(object sender, TappedRoutedEventArgs e) => e.Handled = true;

    // A click on a row opens its editor, as its Edit… item does (OpenEditor). A 3D support has no editor.
    private void SupportList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SupportItem { CanEdit: true } support)
            OpenEditor(support);
    }

    // The menu of a row: Edit… opens the editor (read-only in a light project, where the supports can be read); Remove is
    // disabled, with its reason, while the project is light or another operation runs.
    private void ShowMenu(FrameworkElement anchor, SupportItem support)
    {
        var edit = new MenuFlyoutItem { Text = "Edit…" };
        AutomationProperties.SetAutomationId(edit, EditMenuId);
        AutomationProperties.SetName(edit, "Edit");
        edit.Click += (sender, args) => OpenEditor(support);
        var remove = new MenuFlyoutItem { Text = "Remove" };
        AutomationProperties.SetAutomationId(remove, RemoveMenuId);
        AutomationProperties.SetName(remove, "Remove");
        string? busy = _working || Session.IsBusy ? BusyReason : null;
        ReadOnly.Apply(remove, Session, busy ?? RemoveHelp, otherwiseEnabled: busy == null);
        remove.Click += async (sender, args) => await RemoveAsync(support);

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(edit);
        flyout.Items.Add(remove);
        flyout.ShowAt(anchor);
    }

    // The accessible name of a row is the name of the support, with the label of a 3D one.
    private void SupportList_ContainerContentChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is SupportItem support)
            AutomationProperties.SetName(args.ItemContainer, support.RowName);
    }

    // The rows were moved by the person: the order is stored through the session (loomora_editor_set_order).
    private async void SupportList_DragItemsCompleted(ListViewBase sender, DragItemsCompletedEventArgs args)
    {
        if (_reloading || _working || Session.IsReadOnly)
            return;
        List<uint> ids = _supports.Select(support => support.Id).ToList();
        if (ids.SequenceEqual(Session.Items(Native.KindFrame)))
            return;
        _working = true;
        try
        {
            SessionResult result = await Session.EditAsync(editor => SupportStore.SetOrder(editor, ids));
            if (!result.Succeeded)
            {
                Failed("Change of the order of the supports", result);
                Reload();
            }
        }
        finally
        {
            _working = false;
        }
    }

    // The + button (Add support) opens the picker of the shape of a new 2D support.
    private void AddSupport_Click(object sender, RoutedEventArgs e) => ShowPicker();

    // A tile of the picker adds a support on its shape at once, then opens its editor (AddSupportAsync).
    private async void ShapeTile_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button { CommandParameter: string shape })
            await AddSupportAsync(shape);
    }

    // The picker is as wide as the page, up to PickerMaxWidth, and its content takes that width. The tiles are laid out in at
    // most MaxTilesPerRow columns of equal width inside the padding: as many as fit at TileMinWidth. A narrower picker holds
    // one column. The width is floored to whole pixels, so that the row holds the count it was sized for. A width of 0 or less
    // changes nothing.
    private void LayoutShapeTiles(double pickerWidth)
    {
        if (pickerWidth <= 0)
            return;
        double contentWidth = Math.Min(pickerWidth, PickerMaxWidth);
        PickerContent.Width = contentWidth;
        double rowWidth = contentWidth - 2 * PickerPadding;
        if (rowWidth > 0)
            ShapeTiles.Width = rowWidth;
        if (rowWidth <= 0)
            return;
        int perRow = Math.Clamp((int)(rowWidth / TileMinWidth), 1, MaxTilesPerRow);
        if (ShapeTiles.ItemsPanelRoot is VariableSizedWrapGrid tiles)
        {
            tiles.ItemWidth = Math.Floor(rowWidth / perRow);
            tiles.MaximumRowsOrColumns = perRow;
        }
    }

    private void PickerScroll_SizeChanged(object sender, SizeChangedEventArgs e) => LayoutShapeTiles(e.NewSize.Width);

    // The tiles may load before the picker is shown, when its width is still 0: PickerScroll_SizeChanged then sets the width.
    private void ShapeTiles_Loaded(object sender, RoutedEventArgs e) => LayoutShapeTiles(PickerScroll.ActualWidth);

    // Fills the editor with a support of the project: its shape, name, colour and zones. The shape box is shown, since the
    // shape of a support can change.
    private void OpenEditor(SupportItem support)
    {
        _editing = support;
        SupportShape.ShowShape = true;
        _polyline = support.Polyline;
        SupportShape.SetSpec(support.Spec);
        _nameFollowsShape = NameFollowsShape(support.Name, support.Spec);
        SetName(support.Name);
        _background = support.Background;
        ShowEditorContent(support.Zones);
    }

    // The default parameters of a new support on the shape of its picker tile: 200 by 200 mm and the default details.
    internal static ShapeSpec NewSupportSpec(string shape) => new ShapeSpec(shape, NewSupportSizeMm, NewSupportSizeMm, new ShapeDetails());

    // Adds a support on the shape of its picker tile, with the default parameters, named after its description and with no zone. The
    // editor of the added support then opens. A refused add keeps the picker, and the reason is shown.
    private async Task AddSupportAsync(string shape)
    {
        FillNewSupport(shape);
        uint? id = await SaveChangesAsync();
        if (id == null)
            return;
        Reload();
        ReopenEditor(id.Value);
    }

    // Fills the fields with a new support on the shape of its tile, before it is added (AddSupportAsync). The shape box is hidden,
    // because the tile chose the shape. The editor shows the support once it is added.
    private void FillNewSupport(string shape)
    {
        ShapeSpec spec = NewSupportSpec(shape);
        _editing = null;
        SupportShape.ShowShape = false;
        _polyline = null;
        SupportShape.SetSpec(spec);
        _nameFollowsShape = true;
        SetName(spec.Description);
        _background = SupportStore.DefaultBackground;
        _zones.Clear();
    }

    // The rest of the editor, once its support is loaded.
    private void ShowEditorContent(IEnumerable<ZoneItem> zones)
    {
        Shape2DPanel.Visibility = Visibility.Visible;
        Shape3DPanel.Visibility = Visibility.Collapsed;
        _zones.Clear();
        foreach (ZoneItem zone in zones)
            _zones.Add(zone.Copy());
        ZoneList.SelectedIndex = _zones.Count > 0 ? 0 : -1;
        LoadZone(SelectedZone());
        _loadedSignature = Signature();
        RefreshShape();
        ShowTab(SupportTab.Shape);
        ChooseFirstFixedSet();
        ShowEditor();
    }

    // Shows one sub-tab of the editor: the rail of Shape or of Fixed nails, and the stage drawn for it. The SelectorBar follows
    // without its change event.
    private void ShowTab(SupportTab tab)
    {
        _drawnStage = null;
        _tab = tab;
        OptionsScroll.Visibility = Show(tab == SupportTab.Shape);
        FixedHost.Visibility = Show(tab == SupportTab.FixedNails);
        ViewOptionsPanel.Visibility = Show(ViewOptionsShown(tab));
        if (tab == SupportTab.Shape)
            RedrawShape();
        else
            _ = ShowFixedStageAsync();
        _tabLoading = true;
        try
        {
            SupportTabBar.SelectedItem = tab == SupportTab.Shape ? TabShape : TabFixedNails;
        }
        finally
        {
            _tabLoading = false;
        }
    }

    // A click on a sub-tab. Fixed nails opens on the saved support (FixedNails partial); Shape shows the editor again.
    private async void SupportTabBar_SelectionChanged(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (_tabLoading || sender.SelectedItem is not SelectorBarItem { Tag: string tag }
            || !int.TryParse(tag, NumberStyles.None, CultureInfo.InvariantCulture, out int number))
            return;
        if (number == (int)SupportTab.FixedNails)
            await OpenFixedNailsAsync();
        else
            ShowTab(SupportTab.Shape);
    }

    // The picker of the shape of a new support replaces the list.
    private void ShowPicker()
    {
        _editing = null;
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Collapsed;
        PickerScroll.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
    }

    private void ShowEditor()
    {
        ListScroll.Visibility = Visibility.Collapsed;
        PickerScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
    }

    private void PageRoot_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        LayoutShapeTiles(e.NewSize.Width);
        bool besideStage = RailBesideStageAt(e.NewSize.Width);
        PlaceWorkbench(Workbench, RailColumn, StageHost, RailHost, besideStage);
    }

    // Whether the rail stands beside the stage on a page of this width (px).
    internal static bool RailBesideStageAt(double pageWidth) => pageWidth >= TwoColumnsMinWidth;

    // Places the stage and the rail in the workbench, whose grid has the column of the rail and two rows. Beside the stage, the rail
    // is RailWidth px wide in the second row. Under the stage, the stage takes the first row and the rail the second, both as
    // wide as the grid.
    private static void PlaceWorkbench(Grid grid, ColumnDefinition railColumn, FrameworkElement stage, FrameworkElement rail,
                                       bool besideStage)
    {
        railColumn.Width = besideStage ? new GridLength(RailWidth) : new GridLength(0);
        grid.ColumnSpacing = besideStage ? 24 : 0;
        Grid.SetColumn(stage, 0);
        Grid.SetColumnSpan(stage, besideStage ? 1 : 2);
        Grid.SetRow(stage, besideStage ? 1 : 0);
        Grid.SetColumn(rail, besideStage ? 1 : 0);
        Grid.SetColumnSpan(rail, besideStage ? 1 : 2);
        Grid.SetRow(rail, 1);
    }

    // ---- saving and removing ----

    // The parameters of the frame as the editor shows it now (name left out, colour included): what a change is measured against.
    private string Signature()
    {
        return SupportStore.FrameParams(string.Empty, _background, SupportShape.Spec, _polyline, _zones);
    }

    // A value of the shape panel is committed (a number field loses focus or Enter is pressed, a shape is chosen): it is stored.
    private async void Shape_Committed(object? sender, EventArgs e) => await StoreAsync("Saving the support");

    // The name is stored when its box loses focus or Enter is pressed. A keystroke only redraws the preview (NameBox_TextChanged).
    private async void NameBox_LostFocus(object sender, RoutedEventArgs e) => await StoreAsync("Saving the support");

    private async void NameBox_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (FieldGate.IsCommitKey(e.Key))
            await StoreAsync("Saving the support");
    }

    // Stores the changes of the open support, in the order they were made (SerialWork). True when they are stored, or when there are none.
    private Task<bool> StoreAsync(string operation) => _stores.Run(() => StoreChangesAsync(operation));

    // Stores the support in the project through the session. The parameters are validated by the shape module first
    // and a refusal names the field (nothing is clamped). A frame whose shape, zones and colour were not touched keeps every
    // member of the file and takes only the new name. A change that results depend on asks first (the dependents dialog).
    // Returns the identifier of the support the editor shows after the call (the added one for a new support), or null when the
    // support is not saved: the reason is shown then, and the editor keeps its input.
    private async Task<uint?> SaveAsync()
    {
        SupportItem? previous = _editing;
        // A field that holds a value out of range is not saved: the shape keeps its last valid values, so it is refused here.
        string? fieldProblem = FieldProblem();
        if (fieldProblem != null)
        {
            ShowProblem(fieldProblem);
            Notice.Error("Saving the support", fieldProblem, "The project is unchanged.", "Correct the field and save again.");
            return null;
        }
        ShapeSpec spec = SupportShape.Spec;
        string name = NameOf(spec);
        string frameParams = SupportStore.FrameParams(name, _background, spec, _polyline, _zones);

        string? problem = SupportStore.Validate(frameParams);
        string? json = null;
        bool frameKept = previous != null && Signature() == _loadedSignature;
        if (problem == null)
        {
            if (frameKept)
                json = SupportStore.WithName(previous!.Json, name);
            else
            {
                string? frame = SupportStore.FrameJson(frameParams, out problem);
                json = frame == null ? null : previous != null ? SupportStore.Merge(previous.Json, frame) : frame;
            }
        }
        if (json == null)
        {
            ShowProblem(problem);
            Notice.Error("Saving the support", problem ?? "The support is not valid.", "The project is unchanged.",
                         "Correct the field and save again.");
            return null;
        }
        if (previous != null && frameKept && name == previous.Name)
            return previous.Id; // nothing changed

        if (!Session.HasProject)
        {
            SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
            _projectKey = ProjectKey();
            if (!created.Succeeded)
            {
                Failed("Saving the support", created);
                return null;
            }
        }

        uint id = previous?.Id ?? 0;
        SessionResult result;
        if (previous == null)
            result = await Session.EditAsync(editor => SupportStore.Add(editor, json, out id));
        else
            result = await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => SupportStore.Replace(editor, previous.Id, json, confirm), Native.KindFrame, previous.Id,
                DependentsChange.Change, "Changing the support \"" + previous.Name + "\"");
        if (result.Cancelled)
            return null;
        if (!result.Succeeded)
        {
            Failed("Saving the support", result);
            return null;
        }
        return id;
    }

    // ---- the editor as a tab (IEditorTab, Navigation.cs) ----

    // The tab is left with the editor open: the changes of the support are stored first (StoreAsync). True when the tab can be left:
    // nothing to store, or stored. False keeps the editor and its input, and the reason is shown. ShowList closes the editor and the picker.
    public bool EditorOpen => EditorScroll.Visibility == Visibility.Visible;

    public Task<bool> TryLeaveEditorAsync() => CommitPendingAsync();

    // Stores the typed values of the support with the editor kept open: the boxes take their typed text, then the support and the
    // name of the fixed nail set are stored. True when both are stored or none is pending.
    public async Task<bool> CommitPendingAsync()
    {
        SupportShape.CommitTyped();
        FixedCommitTyped();
        FieldGate.TakeTypedText(ZoneXBox);
        FieldGate.TakeTypedText(ZoneYBox);
        // The save waits for the nail run that the typed values started, so that it stores the latest nails.
        try
        {
            await _fixedRun.WaitForIdleAsync(_lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the run was pending: nothing is stored.
            return false;
        }
        bool stored = await StoreAsync("Saving the support");
        // The name box of the fixed nail set is blank while Fixed nails was never shown, so it is read on that sub-tab only.
        bool named = _tab != SupportTab.FixedNails || await CommitFixedName();
        return stored && named;
    }

    // Stores the changes of the open support when there are some and they are valid. A value that is not valid, or a project that cannot
    // be changed, refuses the store: the reason is shown, and the editor keeps its input. The controls keep their values: only the support
    // that the editor holds is read again, so that the next change is measured against what the project holds.
    private async Task<bool> StoreChangesAsync(string operation)
    {
        if (!EditorOpen || _editing == null || !HasChanges())
            return true;
        string? fieldProblem = FieldProblem();
        string? refusal = EditorLeave.RefusalOf(true, fieldProblem, ReadOnly.Reason(Session) ?? (_working ? BusyReason : null));
        if (refusal != null)
        {
            ShowProblem(fieldProblem);
            Notice.Error(operation, refusal, "The project is unchanged.",
                         "Correct the value, or wait for the operation to end, then select the tab again.");
            return false;
        }
        // The parameters are read by SaveAsync before its first wait: they are the ones measured here.
        string stored = Signature();
        uint? id = await SaveChangesAsync();
        if (id == null)
            return false;
        Reload();
        SupportItem? saved = _supports.FirstOrDefault(support => support.Id == id.Value);
        if (saved == null)
        {
            ShowList();
            return true;
        }
        _editing = saved;
        _loadedSignature = stored;
        ShowProblem(FieldProblem());
        return true;
    }

    public void ShowList()
    {
        _editing = null;
        ListScroll.Visibility = Visibility.Visible;
        EditorScroll.Visibility = Visibility.Collapsed;
        PickerScroll.Visibility = Visibility.Collapsed;
        ShellWindow.Current?.RefreshHeader();
    }

    // ---- the sub-window of the page header (ISubWindowTab, Navigation.cs) ----

    // The picker is Add support, the editor of a support is Edit: a new support is added from the picker, then edited.
    public string? SubWindowName =>
        PickerScroll.Visibility == Visibility.Visible ? AddLabel
        : EditorOpen ? EditLabel
        : null;

    // The title returns to the list as a click on the tab does (EditorLeave.ReturnToListAsync): the changes are stored first, and a
    // refused change (a value not valid, or a dependents change the person cancelled) keeps the editor open with its input.
    public Task ReturnToMainAsync() => EditorLeave.ReturnToListAsync(this);

    // True when the editor differs from the project: a new support always does, a stored one when its frame or its name changed,
    // or when a field holds a typed value that is refused.
    private bool HasChanges() => _editing == null || SupportShape.HasRefusedInput || Signature() != _loadedSignature
        || NameOf(SupportShape.Spec) != _editing.Name;

    // Shows the editor of the support `id` as the project holds it now: the editor of a support just added edits it.
    private void ReopenEditor(uint id)
    {
        SupportItem? support = _supports.FirstOrDefault(item => item.Id == id);
        if (support == null)
            ShowList();
        else
            OpenEditor(support);
    }

    // Removes the support through the session, with its fixed nail sets, the Strings and the results that depend on it once the
    // dependents dialog is confirmed, then shows the list. Nothing is removed while another operation runs or the project is light.
    private async Task RemoveAsync(SupportItem support)
    {
        if (_working || Session.IsReadOnly)
            return;
        _working = true;
        try
        {
            SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => SupportStore.Remove(editor, support.Id, confirm), Native.KindFrame, support.Id,
                DependentsChange.Remove, "Removing the support \"" + support.Name + "\"");
            if (result.Cancelled)
                return;
            if (!result.Succeeded)
            {
                Failed("Removal of the support", result);
                return;
            }
            ShowList();
        }
        finally
        {
            _working = false;
        }
    }

    private static void Failed(string operation, SessionResult result)
    {
        Notice.Error(operation, result.Reason, result.Unchanged, "Correct the value and try again.");
    }

    // ---- the shape and its preview ----

    // The shape panel raises SpecChanged for each change of its fields: the preview and the CSV row follow it.
    private void Shape_SpecChanged(object? sender, EventArgs e)
    {
        RefreshShape();
    }

    // The person typed in the name box: the name no longer follows the shape, unless the box is now empty (it then takes the
    // description at the next change of the shape, and is saved as the description, never as an empty name).
    private void NameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (NameBox.Text != _writtenName)
            _nameFollowsShape = NameBox.Text.Length == 0;
        RedrawShape();
    }

    // Opens the colour picker. The colour the person confirms becomes the colour of the support (the swatch, the hex text and
    // the preview follow it), and is stored as the picker gives it.
    private async void Colour_Click(object sender, RoutedEventArgs e)
    {
        string? hex = await ColourDialog.PickAsync(XamlRoot, _background);
        if (hex == null)
            return;
        _background = hex;
        RedrawShape();
        await StoreAsync("Saving the support");
    }

    // The swatch and the hex text show the colour of the support.
    private void ShowColour()
    {
        ColourSwatch.Background = Swatch.Of(_background);
        ColourHex.Text = _background;
    }

    // The name of the support: the name box, or the description of the shape when the box is empty.
    private string NameOf(ShapeSpec spec) => NameBox.Text.Length > 0 ? NameBox.Text : spec.Description;

    // True when a name is the description of its shape, so the person has not typed it and it follows the shape.
    internal static bool NameFollowsShape(string name, ShapeSpec spec) => name == spec.Description;

    // Writes the name box, which is then not taken for a name typed by the person.
    private void SetName(string name)
    {
        _writtenName = name;
        NameBox.Text = name;
    }

    // The shape changed: the name follows it while it can, then the CSV row and the preview are drawn again.
    private void RefreshShape()
    {
        if (SupportShape != null && NameBox != null && _nameFollowsShape && NameBox.Text != SupportShape.Spec.Description)
            SetName(SupportShape.Spec.Description);
        RedrawShape();
    }

    // Shows the CSV row for CSV coordinates, and redraws the preview, from the shape panel.
    private void RedrawShape()
    {
        if (SupportShape == null || FreeCsvPanel == null || CsvNameText == null || SupportStage == null || ProblemBar == null)
            return;
        ShapeSpec spec = SupportShape.Spec;
        FreeCsvPanel.Visibility = Show(spec.Shape == FreeSilhouette);
        CsvNameText.Text = _polyline == null ? NoFileChosen : "Outline kept from the project (" + _polyline.Length / 2 + " points)";
        RedrawPreview(spec);
    }

    // Reading a CSV file is not part of this version: CSV coordinates keep the polyline of the project file.
    private void ChooseCsv_Click(object sender, RoutedEventArgs e)
    {
        Notice.Error("Choosing a CSV file", "CSV coordinates supports are not available in this version.",
                     "The outline is unchanged.", "CSV coordinates keep the outline stored in the project file.");
    }

    // Draws the support on the stage while Shape is shown, from the outline the shape module resolves. A value the module refuses
    // is shown by its field and reason, with no support drawn.
    private void RedrawPreview(ShapeSpec spec)
    {
        double[]? outline = SupportStore.Resolve(spec, _polyline, out string? problem);
        FreeShapeText.Visibility = Show(spec.Shape == FreeSilhouette && _polyline == null);
        if (_tab == SupportTab.Shape)
            DrawShapeStage(outline);
        ShowColour();
        if (outline != null)
            problem = SupportStore.Validate(SupportStore.FrameParams(NameOf(spec), _background, spec, _polyline, _zones));
        ShowProblem(FieldProblem() ?? problem);
    }

    // The stage of Shape: the support alone, filled with its colour and named after its size, read only. A drawing of Fixed
    // nails still pending is dropped (the stage ticket).
    private void DrawShapeStage(double[]? outline)
    {
        _drawnStage = null;
        _stageTicket++;
        SupportStage.Readout = StageReadout.SupportSize;
        SupportStage.ReadOnly = true;
        SupportStage.SetSupportColour(_background);
        SupportStage.SetLayoutNailingArea(null);
        SupportStage.LayoutOffsetMm = (0, 0);
        SupportStage.SetLayoutShapes(outline == null ? NoOutline : StagePointsOf(outline), Array.Empty<LayoutNailMm>(),
                                     _editing?.Id);
    }

    // The message of the first field of the editor that holds a value out of range (the shape or the zone position), or null.
    // Checking the zone position frames its fields.
    private string? FieldProblem()
    {
        string? zone = _zoneGate.Check();
        return SupportShape.Problem ?? zone;
    }

    private bool ZoneEditorShown() => ZoneEditor.Visibility == Visibility.Visible;

    private void ShowProblem(string? problem)
    {
        // A closed bar is also collapsed: it has no automation peer then, and a screen reader does not find an empty bar.
        ProblemBar.Visibility = problem != null ? Visibility.Visible : Visibility.Collapsed;
        ProblemBar.IsOpen = problem != null;
        ProblemBar.Message = problem ?? string.Empty;
    }

    // ---- the exclusion zones ----

    private ZoneItem? SelectedZone()
    {
        return ZoneList.SelectedItem as ZoneItem;
    }

    // Fills the zone editor with the zone, or hides it when no zone is selected. Nothing is written back while loading.
    private void LoadZone(ZoneItem? zone)
    {
        _loadingZone = true;
        ZoneEditor.Visibility = Show(zone != null);
        if (zone != null)
        {
            ZoneSupportBox.ItemsSource = _supports.Where(support => !support.Is3D).ToList();
            ZoneSupportBox.SelectedItem = zone.SupportId == 0
                ? null
                : _supports.FirstOrDefault(support => support.Id == zone.SupportId);
            ZoneXBox.Value = zone.X;
            ZoneYBox.Value = zone.Y;
        }
        _zoneGate.Check();
        _loadingZone = false;
    }

    private void ZoneList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        LoadZone(SelectedZone());
    }

    // The support whose shape the zone takes is chosen in the list: the zone copies its shape.
    private void ZoneSupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null || ZoneSupportBox.SelectedItem is not SupportItem support)
            return;
        zone.Bind(support);
        RedrawPreview(SupportShape.Spec);
        _ = StoreAsync("Saving the zone");
    }

    // A position out of range is flagged and not taken: the zone keeps its last valid position. A position taken is stored.
    private void ZonePosition_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null)
            return;
        if (_zoneGate.Check() == null)
        {
            zone.X = ZoneXBox.Value;
            zone.Y = ZoneYBox.Value;
        }
        RedrawPreview(SupportShape.Spec);
        _ = StoreAsync("Saving the zone");
    }

    // A new zone is a 20 mm circle at the centre of the support; its shape can be replaced by the shape of a support. It is stored at once.
    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        ZoneItem zone = new ZoneItem(0, new ShapeSpec("Circle", 20, 20, new ShapeDetails()), null, 0, 0);
        _zones.Add(zone);
        ZoneList.SelectedItem = zone;
        LoadZone(zone);
        RedrawPreview(SupportShape.Spec);
        _ = StoreAsync("Saving the zone");
    }

    private void RemoveZone_Click(object sender, RoutedEventArgs e)
    {
        int index = ZoneList.SelectedIndex;
        if (index < 0)
            return;
        _zones.RemoveAt(index);
        if (_zones.Count > 0)
            ZoneList.SelectedIndex = Math.Min(index, _zones.Count - 1);
        LoadZone(_zones.Count > 0 ? SelectedZone() : null);
        RedrawPreview(SupportShape.Spec);
        _ = StoreAsync("Saving the zone");
    }

    private static double Number(NumberBox box)
    {
        return double.IsNaN(box.Value) ? 0 : box.Value;
    }

    private static Visibility Show(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }
}
