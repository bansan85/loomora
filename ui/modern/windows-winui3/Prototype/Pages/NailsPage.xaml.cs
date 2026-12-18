// The Nails page (spec 012, contracts/nails-page.md): the list of the nailing areas and the compositions of the project, and the editor of
// six tabs (Source, Picture, Nailing area, Fill, Options, Generate). The page holds no rule of placement or storage: the fills, their
// refusals and their storage come from NailsSession, and the names and the ranges from the core. This file holds the list, the
// tabs and the state. NailsPage.Source.cs, NailsPage.NailingArea.cs and NailsPage.Picture.cs hold the tabs of their names. NailsPage.Fills.cs
// holds the fill, the options, the run (which saves the composition first) and the rename. NailsPage.Stage.cs draws the stage.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// A row of the lists: the item, its name (the accessible name of the row) and the text it shows.
internal sealed record NailsRow(object Item, string Name, string Text);

public sealed partial class NailsPage : Page, IAddTab
{
    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string NumbersNeeded = "Type a number in every field of the editor.";
    private const string NoSupport = "Choose a support first.";
    private const string NoFill = "Choose a fill in the Fill tab.";
    private const string NewNailingAreaName = "Nailing area";
    private const double TwoColumnsMinWidth = 960;
    private const double RailWidth = 340;

    // The tabs in their order. The number is the Tag of the SelectorBarItem.
    internal enum Tab
    {
        Source,
        Picture,
        NailingArea,
        Fill,
        Options,
        Generate,
    }

    private static ProjectSession Session => ProjectState.Session;

    // The nails session of the project: the nailing areas, the compositions, the fills and their runs. It is made on first use, once the
    // page is in its window, because the session needs the XAML root of the window for its dialogs.
    private NailsSession? _nailsSession;
    private NailsSession Nails => _nailsSession ??= new NailsSession(Session, XamlRoot);

    // Ends the pending calls when the page is left. A new source starts each time the page is loaded.
    private CancellationTokenSource _lifetime = new CancellationTokenSource();

    // True while the page sets its controls from the project or from a choice: the events of the controls change nothing.
    // It starts true, so the events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // True while a run or a save is pending: the actions are off.
    private bool _busy;

    // The number of the last stage request: an answer that arrives after a newer one is dropped.
    private int _stageTicket;

    // The session handles the lists were last read for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    // The items of the project: the 2D supports, the pictures, and the nailing areas and compositions of every support.
    private List<FrameInfo> _supports = new List<FrameInfo>();
    private ImageItem[] _images = Array.Empty<ImageItem>();
    private List<NailingAreaSummary> _nailingAreas = new List<NailingAreaSummary>();
    private List<CompositionSummary> _compositions = new List<CompositionSummary>();

    // The editor. _compositionId is null for a new composition, and a saved one keeps its id. _tab is the tab shown, and _reached is the
    // last tab reached: a tab is enabled once the tab before it has been reached.
    private bool _wizardOpen;
    private Tab _tab = Tab.Source;
    private int _reached;
    private int? _compositionId;
    private uint? _frameId;
    private int? _nailingAreaId;
    private uint? _imageId;
    private string _nailingAreaName = NewNailingAreaName;
    private string _shape = ShapeRectangle;
    private string _fill = FillOutline;
    private string _densityMethod = DensityBlue;
    private string _motifPattern = MotifHatching;

    // The threshold of the picture: null while its check is off.
    private int? _threshold;

    // True when Generate nails has succeeded for the values shown. Any value change but the name clears it.
    private bool _generated;

    // The seed of the composition: drawn for a new one, read from a stored one (ADR 0034). Runs and saves send it unchanged.
    private string _seed = NewSeed();

    // The nails of the last successful run. A change keeps them. Null when none.
    private List<LayoutNailMm>? _runNails;

    // The nails of the run while they match the values shown, otherwise null.
    private List<LayoutNailMm>? MatchingRunNails => _generated ? _runNails : null;

    public NailsPage()
    {
        InitializeComponent();
        NavigationCacheMode = NavigationCacheMode.Required;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        Stage.LayoutMode = true;
        Stage.StageId = "nails.stage";
        Stage.ViewIdPrefix = "nails";
        Stage.PreviewMaxSide = NailsPreviewMaxSide;
        Stage.StoredOf = (geometry, canvas) => CompositionStage.ToStored(geometry, canvas, Stage.PictureBox);
        Stage.LayoutOffsetCommitted += Stage_LayoutOffsetCommitted;
        Stage.GeometryChanged += Stage_GeometryChanged;
        Loaded += (sender, e) =>
        {
            _lifetime = new CancellationTokenSource();
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            Refresh();
        };
        Unloaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            _lifetime.Cancel();
        };
        _loading = false;
        ApplyState();
    }

    // The support, the picture and the nailing area the editor has chosen (null when it has none).
    private FrameInfo? ChosenFrame => _supports.FirstOrDefault(frame => frame.Id == _frameId);
    private ImageItem? ChosenImage => _images.FirstOrDefault(image => image.Id == _imageId);
    private NailingAreaSummary? StoredNailingArea => _nailingAreas.FirstOrDefault(nailingArea => nailingArea.Id == _nailingAreaId);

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
            Refresh();
    }

    // Reads the supports, the pictures, the nailing areas and the compositions of the project. A new, opened or saved project replaces
    // them: the editor then closes and its choices are cleared.
    private void Refresh()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        _supports = Session.HasProject ? new LayoutStore(Session).Frames().Where(frame => !frame.Is3D).ToList() : new List<FrameInfo>();
        _images = Session.HasProject ? ImagesPage.Rows() : Array.Empty<ImageItem>();
        ReloadItems();
        if (reload || !Session.HasProject)
            _wizardOpen = false;
        ShowRefusal(Session.HasProject ? null : NoProjectReason);
        ShowLists();
        // The Source dropdowns follow the project too: a picture added on the Images page must show in an open editor.
        if (_wizardOpen)
        {
            ShowSupports();
            ShowImages();
        }
        ApplyState();
    }

    // Reads the nailing areas and the compositions of every support of the project.
    private void ReloadItems()
    {
        var nailingAreas = new List<NailingAreaSummary>();
        var compositions = new List<CompositionSummary>();
        foreach (FrameInfo support in _supports)
        {
            nailingAreas.AddRange(Nails.NailingAreasOf((int)support.Id));
            compositions.AddRange(Nails.CompositionsOf((int)support.Id));
        }
        _nailingAreas = nailingAreas;
        _compositions = compositions;
    }

    // ---- the list ----

    // Shows the rows of the compositions and of the nailing areas. The selection is cleared, so choosing a row again opens it.
    private void ShowLists()
    {
        Quietly(() =>
        {
            CompositionList.ItemsSource = _compositions
                .Select(composition => new NailsRow(composition, composition.Name, CompositionText(composition))).ToList();
            NailingAreaList.ItemsSource = _nailingAreas.Select(nailingArea => new NailsRow(nailingArea, nailingArea.Name, NailingAreaText(nailingArea))).ToList();
            CompositionList.SelectedItem = null;
            NailingAreaList.SelectedItem = null;
        });
    }

    private string CompositionText(CompositionSummary composition) =>
        $"{composition.Name}: {SupportName(composition.FrameId)}, nailing area {NailingAreaName(composition.LayoutId)}, " +
        $"{ImageName(composition.ImageId)}, fill {FillLabel(composition.Fill)}, {StorageBadge(composition.Dependent)}";

    private string NailingAreaText(NailingAreaSummary nailingArea) =>
        $"{nailingArea.Name}: {SupportName(nailingArea.FrameId)}, offset {Mm(nailingArea.OffsetXmm)} x {Mm(nailingArea.OffsetYmm)} mm, " +
        $"used by {Plural(nailingArea.UseCount, "composition")}";

    private string SupportName(int frameId) => _supports.FirstOrDefault(frame => (int)frame.Id == frameId)?.Name ?? "unknown support";

    private string NailingAreaName(int nailingAreaId) => _nailingAreas.FirstOrDefault(nailingArea => nailingArea.Id == nailingAreaId)?.Name ?? "unknown nailing area";

    private string ImageName(int? imageId) =>
        imageId is int id ? _images.FirstOrDefault(image => (int)image.Id == id)?.Name ?? "unknown picture" : "no picture";

    private void CompositionList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && CompositionList.SelectedItem is NailsRow { Item: CompositionSummary composition })
            OpenComposition(composition);
    }

    // The accessible name of a row is the name of its composition or nailing area, not the text it shows.
    private void NailsList_ContainerContentChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is NailsRow row)
            AutomationProperties.SetName(args.ItemContainer, row.Name);
    }

    private void NailingAreaList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading)
            ApplyState();
    }

    private void Add_Click(object sender, RoutedEventArgs e) => StartNew();

    // The first-run flow starts the + action on the Picture view (IAddTab): the new composition takes the only picture
    // of the project, when there is one, and the only support is the first one, as StartNew chooses it.
    public Task StartAddAsync()
    {
        StartNew();
        if (_images.Length == 1)
        {
            uint picture = _images[0].Id;
            Quietly(() => SelectEntry(ImageBox, picture));
            ChooseImage(picture);
        }
        GoTo(Tab.Picture);
        return Task.CompletedTask;
    }

    // A new composition: the first support, no picture, the fill outline, a new nailing area with the default size, and a new seed.
    private void StartNew()
    {
        _compositionId = null;
        _nailingAreaId = null;
        _frameId = _supports.FirstOrDefault()?.Id;
        _nailingAreaName = UniqueName(NewNailingAreaName, _nailingAreas.Select(nailingArea => nailingArea.Name));
        _imageId = null;
        _shape = ShapeRectangle;
        _fill = FillOutline;
        _densityMethod = DensityBlue;
        _motifPattern = MotifHatching;
        _threshold = null;
        _seed = NewSeed();
        ShowNumbers(composition: null);
        OpenEditor(saved: false);
    }

    // Edits a saved composition: its support, its nailing area (read only), its picture, its fill, its seed and its numbers.
    private void OpenComposition(CompositionSummary composition)
    {
        CompositionParams? stored = JobsEntry.Compositions(Session).FirstOrDefault(c => c.Id == (uint)composition.Id);
        _compositionId = composition.Id;
        _frameId = (uint)composition.FrameId;
        _nailingAreaId = composition.LayoutId;
        _imageId = composition.ImageId is int image ? (uint)image : (uint?)null;
        _shape = ShapeRectangle;
        _fill = composition.Fill;
        _seed = composition.Seed ?? NewSeed();
        _densityMethod = composition.DensityMethod ?? DensityBlue;
        _motifPattern = composition.MotifPattern ?? MotifHatching;
        _threshold = stored?.Adjustments.Threshold;
        ShowNumbers(composition);
        OpenEditor(saved: true);
        if (stored != null)
            _ = LoadStoredPictureAsync(stored);
    }

    // A seed of 16 lower-case hexadecimal digits (ADR 0034). The page draws it once per composition, so each run gives the same nails.
    private static string NewSeed() => Random.Shared.NextInt64().ToString("x16", CultureInfo.InvariantCulture);

    private async void DeleteNailingArea_Click(object sender, RoutedEventArgs e) => await DeleteNailingAreaAsync();

    // Deletes the nailing area chosen in the list. The session refuses it while a composition uses it, and names the compositions.
    private async Task DeleteNailingAreaAsync()
    {
        if (NailingAreaList.SelectedItem is not NailsRow { Item: NailingAreaSummary nailingArea })
            return;
        SetBusy(true);
        try
        {
            SaveResult result = await Nails.DeleteNailingAreaAsync(nailingArea.Id, _lifetime.Token);
            ShowRefusal(result.Succeeded ? null : result.Message);
            ReloadItems();
            ShowLists();
        }
        catch (OperationCanceledException)
        {
            // The page was left while the delete was pending: nothing is shown.
        }
        finally
        {
            SetBusy(false);
        }
    }

    // ---- the editor ----

    // Opens the editor on its first tab. A saved composition has every tab reached.
    private void OpenEditor(bool saved)
    {
        _wizardOpen = true;
        _tab = Tab.Source;
        _reached = saved ? (int)Tab.Generate : (int)Tab.Source;
        _generated = false;
        _runNails = null;
        ShowRefusal(null);
        ReportText.Text = string.Empty;
        ShowChoices();
        _ = ShowStageAsync();
        ApplyState();
    }

    // Returns to the list. The editor's choices are dropped.
    private void CloseEditor()
    {
        _wizardOpen = false;
        _runNails = null;
        ShowLists();
        ApplyState();
    }

    // Back is off on the first tab: the list is reached by the arrow above the tabs.
    internal static bool CanGoBack(bool wizardOpen, bool busy, Tab tab) => wizardOpen && !busy && tab != Tab.Source;

    // The stage draws the nailing area outline from the Nailing area tab on: the Source and Picture tabs show none.
    internal static bool ShowsNailingAreaOutline(Tab tab) => tab >= Tab.NailingArea;

    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (CanGoBack(_wizardOpen, _busy, _tab))
            GoTo(_tab - 1);
    }

    // The arrow under the title: back to the list of the Nails page, whatever the tab.
    private void BackToList_Click(object sender, RoutedEventArgs e) => CloseEditor();

    private void Next_Click(object sender, RoutedEventArgs e)
    {
        if (_tab != Tab.Generate)
            GoTo(_tab + 1);
    }

    private void TabBar_SelectionChanged(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (!_loading && sender.SelectedItem is SelectorBarItem { Tag: string tag } && int.TryParse(tag, NumberStyles.None,
                CultureInfo.InvariantCulture, out int number))
            GoTo((Tab)number);
    }

    // Shows a tab. The tab reached is the furthest one the person has shown, so the tab after it becomes enabled.
    private void GoTo(Tab tab)
    {
        // The stage draws the nails on the tabs after Source, and the nailing area outline from the Nailing area tab on.
        bool stageChanged = (tab == Tab.Source) != (_tab == Tab.Source) || ShowsNailingAreaOutline(tab) != ShowsNailingAreaOutline(_tab);
        _tab = tab;
        _reached = Math.Max(_reached, (int)tab);
        if (stageChanged)
            _ = ShowStageAsync();
        ApplyState();
    }

    // Sets every choice control from the state of the editor.
    private void ShowChoices()
    {
        ShowSupports();
        ShowNailingAreaBoxes();
        ShowImages();
        ShowFills();
        ShowParameters();
        ShowPicture();
    }

    // A change of a value: the nails of the last run no longer match it, so the report is cleared until the next run.
    private void Changed()
    {
        _generated = false;
        ReportText.Text = string.Empty;
        _ = ShowStageAsync();
        ApplyState();
    }

    // Shows the number boxes and the name: the stored values of a composition, or the defaults of a new one (a free name).
    private void ShowNumbers(CompositionSummary? composition)
    {
        ResetNailingAreaDefaults();
        Quietly(() =>
        {
            CountBox.Value = composition?.Count ?? DefaultCount;
            NailDiameterBox.Value = composition?.DiameterMm ?? DefaultDiameterMm;
            MinDistanceBox.Value = composition?.MinDistanceMm ?? DefaultMinDistanceMm;
            NameBox.Text = composition?.Name ?? DefaultCompositionName(_compositions.Select(item => item.Name));
        });
    }

    // ---- the layout and the state of the controls ----

    // Two columns from the page width TwoColumnsMinWidth. Below it the panel goes under the stage.
    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        RailColumn.Width = twoColumns ? new GridLength(RailWidth) : new GridLength(0);
        PageGrid.ColumnSpacing = twoColumns ? 24 : 0;
        Grid.SetColumn(StageHost, 0);
        Grid.SetColumnSpan(StageHost, twoColumns ? 1 : 2);
        Grid.SetRow(StageHost, twoColumns ? 1 : 0);
        Grid.SetColumn(RailScroll, twoColumns ? 1 : 0);
        Grid.SetColumnSpan(RailScroll, twoColumns ? 1 : 2);
        Grid.SetRow(RailScroll, 1);
    }

    // Sets the views and the actions from the state: the list or the editor, the tab shown, and what the actions may do.
    private void ApplyState()
    {
        ListScroll.Visibility = VisibleIf(!_wizardOpen);
        WizardPanel.Visibility = VisibleIf(_wizardOpen);
        SourcePanel.Visibility = VisibleIf(_tab == Tab.Source);
        NailingAreaPanel.Visibility = VisibleIf(_tab == Tab.NailingArea);
        PicturePanel.Visibility = VisibleIf(_tab == Tab.Picture);
        FillPanel.Visibility = VisibleIf(_tab == Tab.Fill);
        OptionsPanel.Visibility = VisibleIf(_tab == Tab.Options);
        GeneratePanel.Visibility = VisibleIf(_tab == Tab.Generate);
        ShowTabBar();
        string? problem = RunProblem();
        GenerateButton.IsEnabled = _wizardOpen && !_busy && problem == null;
        AutomationProperties.SetHelpText(GenerateButton, problem ?? string.Empty);
        SavedActions.Visibility = VisibleIf(_wizardOpen && _compositionId != null);
        RenameButton.IsEnabled = !_busy;
        DeleteButton.IsEnabled = !_busy;
        BackButton.IsEnabled = CanGoBack(_wizardOpen, _busy, _tab);
        BackToListButton.IsEnabled = _wizardOpen && !_busy;
        NextButton.IsEnabled = _wizardOpen && !_busy && _tab != Tab.Generate;
        AddButton.IsEnabled = !_busy && !_wizardOpen && Session.HasProject;
        DeleteNailingAreaButton.IsEnabled = !_busy && !_wizardOpen && NailingAreaList.SelectedItem is NailsRow;
        StorageText.Text = StorageNote(_fill);
    }

    // The tabs: each is enabled once the tab before it has been reached. The tab shown is selected. A disabled tab
    // gives its reason as help text (SC-004).
    private void ShowTabBar()
    {
        SelectorBarItem[] tabs = { TabSource, TabPicture, TabNailingArea, TabFill, TabOptions, TabGenerate };
        Quietly(() =>
        {
            for (int i = 0; i < tabs.Length; i++)
            {
                bool enabled = _wizardOpen && i <= _reached + 1;
                tabs[i].IsEnabled = enabled;
                AutomationProperties.SetHelpText(tabs[i], enabled ? string.Empty : TabReason(i));
            }
            TabBar.SelectedItem = tabs[(int)_tab];
        });
    }

    private static readonly string[] TabNames = { "Source", "Picture", "Nailing area", "Fill", "Options", "Generate" };

    // The reason a tab is disabled: no composition is open, or the tab before it has not been reached.
    private string TabReason(int index) =>
        !_wizardOpen ? "Open a composition first." : $"Reach the {TabNames[index - 1]} tab first.";

    // Shows a refusal or a status line beside the actions. Null or empty shows nothing. The text stays in the tree, so that
    // the screen reader announces each change of it.
    private void ShowRefusal(string? text)
    {
        RefusalText.Text = text ?? string.Empty;
    }

    private void SetBusy(bool busy)
    {
        _busy = busy;
        ApplyState();
    }

    private static Visibility VisibleIf(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;

    // A value in millimetres, with at most three decimals, as the page writes it.
    private static string Mm(double value) => value.ToString("0.###", CultureInfo.InvariantCulture);

    private static string Plural(int count, string noun) =>
        count == 1 ? $"1 {noun}" : $"{count.ToString(CultureInfo.InvariantCulture)} {noun}s";

    // The first of "<prefix> 1", "<prefix> 2", ... that no taken name has.
    private static string UniqueName(string prefix, IEnumerable<string> taken)
    {
        var names = new HashSet<string>(taken);
        int number = 1;
        while (names.Contains($"{prefix} {number.ToString(CultureInfo.InvariantCulture)}"))
            number++;
        return $"{prefix} {number.ToString(CultureInfo.InvariantCulture)}";
    }
}
