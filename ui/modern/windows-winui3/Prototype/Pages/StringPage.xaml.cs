// The String tab (spec 014, contracts/ui.md section 4): the list of the Strings of the project, and the editor of one String with
// three sub-tabs, Data, Parameters and Run. The page holds no rule of placement, exclusivity, deletion, default lines or length:
// those come from the core through JobsEntry and FixedNailsSession. This file holds the list, the tabs and the state.
// StringPage.Data.cs holds Data, StringPage.Parameters.cs holds Parameters, StringPage.Run.cs holds Run, and StringPage.Stage.cs
// draws the stage of Data.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage : Page, IEditorTab, ISubWindowTab
{
    // The sub-window names of the page header: the editor of a new String is Add String, the editor of a saved one is Edit.
    private const string AddLabel = "Add String";
    private const string EditLabel = "Edit";
    private bool _newString;

    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string NameReason = "Enter a name for the String first.";
    private const string SupportReason = "Choose a support first.";
    private const string ImageReason = "Choose an image first.";
    private const string SpoolReason = "Choose a spool first.";
    private const string FixedNeededReason = "Choose a fixed nail set.";
    private const string AnchoredNeededReason = "Choose an anchored nail set.";
    private const string NoNailSourceReason = "The support has no fixed nail set, and the image has no anchored nail set.";
    private const string Unchanged = "The project is unchanged.";
    private const double TwoColumnsMinWidth = 960;

    // The sub-tabs in their order. The order is the Tag of the SelectorBarItem.
    internal enum Tab
    {
        Data,
        Parameters,
        Run,
    }

    // What Start needs from the String: the name, the support, the image, a spool, the parameters (the refusal of the
    // Parameters sub-tab, null when they are valid) and the nail source (the reason it has none, null when it has one).
    internal sealed record StartState(string Name, bool HasSupport, bool HasImage, bool HasSpool, string? ParametersRefusal,
        string? NailSourceRefusal);

    // The nail source of a String: a fixed nail set or an anchored set of its image, never both (the core refuses both).
    internal readonly record struct NailChoice(uint? Layout, uint? Anchored);

    private static ProjectSession Session => ProjectState.Session;

    // The Strings and the items of the project, read at each refresh.
    private IReadOnlyList<StringParams> _strings = Array.Empty<StringParams>();
    private List<SupportItem> _supports = new List<SupportItem>();
    private List<FrameInfo> _frames = new List<FrameInfo>();
    private List<LayoutInfo> _layouts = new List<LayoutInfo>();
    private IReadOnlyList<ImageItem> _images = Array.Empty<ImageItem>();
    private NailSources _sources = new NailSources(new Dictionary<uint, FrameSource>(), new Dictionary<uint, ImageSource>());

    // The session handles the lists were last read for (a new, opened or saved project replaces them).
    private int _generation = -1;
    private string? _projectId;

    // Ends the pending calls when the page is left. A new source starts each time the page is loaded.
    private CancellationTokenSource _lifetime = new CancellationTokenSource();

    // True while the page sets its controls from the String or from a choice: the events of the controls change nothing.
    // It starts true, so the events raised while the XAML is parsed are not changes.
    private bool _loading = true;

    // The editor. _stringId is null for a new String. _editing is true while the editor is shown, and _tab is the sub-tab shown.
    private bool _editing;
    private Tab _tab = Tab.Data;
    private uint? _stringId;

    // The String shown: its support, its fixed nail set, its image and its placement. The geometry and the adjustments are the
    // image's (images.<id>.geometry and images.<id>.adjustments), read when the editor opens.
    private uint? _supportId;
    private uint? _fixedSetId;
    private uint? _anchoredSetId;
    private uint? _imageId;
    private StringPlacement _placement = DefaultPlacement;
    private ImageGeometry _geometry = new ImageGeometry(0, false, false);
    private ImageAdjustments _adjustments = NoAdjustments;

    // The canvas of the image after its rotation, read with the stage: the size the placement is stored against. Null until read.
    private (int Width, int Height)? _canvas;

    // The reason the run is refused by the core for the values shown (loomora_path_validate). Null when valid. An engine refusal
    // is kept here too and shown under the engine control.
    private string? _refusal;

    // The timers of the run: the preview refresh during a run, and the validation 200 ms after a change.
    private readonly DispatcherQueueTimer _previewTimer;
    private readonly DispatcherQueueTimer _validateTimer;
    private bool _previewBusy;
    private bool _previewAgain;
    private int _previewTicket;
    private int _validationTicket;

    // The lines of the path the layer runs over (0: no path is shown), and the String of that path.
    private int _pathLines;
    private uint? _pathString;

    // The number of the last stage request: an answer that arrives after a newer one is dropped.
    private int _stageTicket;

    // The placement of a new String: at 100 %, centred, with the whole image (the same as the stage starts with).
    private static readonly StringPlacement DefaultPlacement = new StringPlacement(100, new PlacementPoint(0, 0),
        new PlacementCrop(0, 0, 1, 1));

    // The adjustments of an image with none: no tone change, no filter.
    private static readonly ImageAdjustments NoAdjustments = new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto");

    private FixedNailsSession? _fixedSession;
    private FixedNailsSession Fixed => _fixedSession ??= new FixedNailsSession(Session, XamlRoot);

    public StringPage()
    {
        InitializeComponent();
        // The decimal spin steps of the opacity, the lambda and the error threshold (SpinStep).
        SpinStep.Attach(OpacityBox, 0.05m, Opacity_ValueChanged);
        SpinStep.Attach(LambdaBox, 0.01m, Lambda_ValueChanged);
        SpinStep.Attach(ErrorThresholdBox, 0.1m, SavedNumber_ValueChanged);
        // The image of the introduction of the list (ExplodedView).
        StringIntroImage.Source = ExplodedView.Source(ExplodedView.StringsFile);
        StringIntroPlainImage.Source = ExplodedView.Source(ExplodedView.PlainFile);
        NavigationCacheMode = NavigationCacheMode.Required;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        _previewTimer = DispatcherQueue.GetForCurrentThread().CreateTimer();
        _validateTimer = DispatcherQueue.GetForCurrentThread().CreateTimer();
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
        ConfigureStage();
        ConfigureRun();
        RegisterFields();
        _loading = false;
        ApplyState();
    }

    // Each time the tab is opened, the highlighted layer of the introduction image blinks.
    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        ExplodedView.Blink(StringIntroImage, StringIntroPlainImage);
    }

    // ---- IEditorTab ----

    public bool EditorOpen => _editing;

    // Leaving the editor saves the String. A refused save keeps the editor open with the reason.
    public async Task<bool> TryLeaveEditorAsync()
    {
        if (!_editing)
            return true;
        if (!Session.HasProject || Session.IsReadOnly)
            return true;
        bool saved = await SaveAsync();
        if (saved)
            CloseEditor();
        return saved;
    }

    public void ShowList() => CloseEditor();

    // ---- the project and the list ----

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        if (IsLoaded)
            Refresh();
    }

    // Reads the Strings, the supports, the images and the nail sources of the project. A new, opened or saved project replaces
    // them: the editor then closes and its choices are cleared.
    private void Refresh()
    {
        bool reload = _generation != Session.HandleGeneration || _projectId != Session.ProjectId;
        _generation = Session.HandleGeneration;
        _projectId = Session.ProjectId;
        _supports = Session.HasProject ? SupportStore.Read(Session).Where(support => !support.Is3D).ToList() : new List<SupportItem>();
        _frames = new List<FrameInfo>();
        _layouts = new List<LayoutInfo>();
        if (Session.HasProject)
        {
            var store = new LayoutStore(Session);
            IReadOnlyList<FrameInfo> all = store.Frames();
            _frames = all.Where(frame => !frame.Is3D).ToList();
            _layouts = store.Layouts(all).Where(layout => !layout.Is3D).ToList();
        }
        _images = Session.HasProject ? ImagesPage.Rows() : Array.Empty<ImageItem>();
        _strings = Session.HasProject ? JobsEntry.Strings(Session) : Array.Empty<StringParams>();
        _sources = Session.HasProject ? JobsEntry.NailSourcesOf(Session) : _sources;
        if (reload || !Session.HasProject)
            _editing = false;
        ShowRefusal(Session.HasProject ? null : NoProjectReason);
        RefreshList();
        if (_editing)
            ShowChoices();
        ApplyState();
    }

    // Shows the rows of the Strings. The selection is cleared, so choosing a row again opens it.
    private void ShowStringList()
    {
        Quietly(() =>
        {
            StringList.ItemsSource = _strings.ToList();
            StringList.SelectedItem = null;
        });
    }

    // Shows the list and no editor, and sets its selection state.
    private void RefreshList()
    {
        ShowStringList();
        ApplyState();
    }

    private void StringList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && StringList.SelectedItem is StringParams stored)
            OpenString(stored);
    }

    // The accessible name of a row is the name of its String.
    private void StringList_ContainerContentChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is StringParams stored)
            AutomationProperties.SetName(args.ItemContainer, stored.Name);
    }

    private void Add_Click(object sender, RoutedEventArgs e) => StartNew();

    // A new String: a free name, the only support and the only image when the project has one, the defaults of the core for the
    // lines and the length, and no spool.
    private void StartNew()
    {
        _stringId = null;
        _supportId = SoleSupportId(_supports);
        _fixedSetId = FixedSetOf(_supportId);
        _imageId = SoleImageId(_images);
        // The sole image is not selected when the exclusive rule forbids it with the sole support (spec FR-020).
        if (SupportHasFixed(_supportId) && ImageIsAnchored(_imageId))
            _imageId = null;
        _anchoredSetId = AnchoredSetOfImage(_imageId);
        _placement = DefaultPlacement;
        _geometry = _imageId is uint image ? JobsEntry.ImageGeometryOf(Session, image) : new ImageGeometry(0, false, false);
        _adjustments = _imageId is uint adjusted ? JobsEntry.ImageAdjustmentsOf(Session, adjusted) : NoAdjustments;
        _canvas = null;
        _tab = Tab.Data;
        _spools = Array.Empty<uint>();
        Quietly(() => NameBox.Text = DefaultStringName(_strings.Select(stored => stored.Name)));
        ShowStringValues(ComputePathParams.Default, DefaultResultName);
        ShowCoreDefaults();
        _newString = true;
        OpenEditor();
    }

    // Edits a saved String: its support, its fixed nail set, its image, its placement and its parameters.
    private async void OpenString(StringParams stored)
    {
        // The core reads the spools of the defaults from the editor, which a project opened from its file has not created yet
        // (created on the first edit, research D4). A light project has none: its defaults stay empty.
        SessionResult ensured = await Session.EnsureEditorAsync();
        _stringId = stored.Id;
        _supportId = stored.Frame;
        _fixedSetId = stored.Layout;
        _anchoredSetId = stored.Anchored;
        _imageId = stored.Image;
        _placement = stored.Placement;
        _geometry = JobsEntry.ImageGeometryOf(Session, stored.Image);
        _adjustments = JobsEntry.ImageAdjustmentsOf(Session, stored.Image);
        _canvas = null;
        _tab = Tab.Data;
        _spools = stored.Spools;
        Quietly(() => NameBox.Text = stored.Name);
        ShowStringValues(stored.Compute, stored.ResultName);
        ShowMissingCoreDefaults(stored, ensured.Succeeded);
        _newString = false;
        OpenEditor();
    }

    // Opens the editor on its first sub-tab, with the choices of the String.
    private void OpenEditor()
    {
        _editing = true;
        _refusal = null;
        ShowRefusal(null);
        ShowChoices();
        _ = ShowStageAsync();
        ApplyState();
    }

    // Returns to the list. The editor's choices are dropped.
    private void CloseEditor()
    {
        _editing = false;
        ShowStringList();
        ApplyState();
    }

    // The sub-window of the page header (ISubWindowTab, Navigation.cs): the editor of a new String is Add String.
    public string? SubWindowName => !_editing ? null : _newString ? AddLabel : EditLabel;

    // The title returns to the list, whatever the sub-tab. The String is saved first (TryLeaveEditorAsync), as a click on the tab does.
    public Task ReturnToMainAsync() => TryLeaveEditorAsync();

    // Renames the String chosen in the list, after the person types its new name. The core checks the name (unique, 1 to 256).
    private async void Rename_Click(object sender, RoutedEventArgs e)
    {
        if (StringList.SelectedItem is not StringParams stored)
            return;
        var box = new TextBox { Text = stored.Name };
        AutomationProperties.SetName(box, "New name of the String");
        var dialog = new ContentDialog
        {
            Title = "Rename the String",
            Content = box,
            PrimaryButtonText = "Rename",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
            XamlRoot = XamlRoot,
        };
        if (await dialog.ShowAsync() != ContentDialogResult.Primary)
            return;
        (SessionResult result, string? problem) = await JobsEntry.RenameStringAsync(Session, stored.Id, box.Text);
        if (!result.Succeeded && !result.Cancelled)
            ShowRefusal(problem ?? result.Reason);
        ReloadStrings();
    }

    // Deletes the String chosen in the list. Its results stay (spec FR-043).
    private async void Delete_Click(object sender, RoutedEventArgs e)
    {
        if (StringList.SelectedItem is not StringParams stored)
            return;
        (SessionResult result, string? problem) = await JobsEntry.DeleteStringAsync(Session, stored.Id);
        if (!result.Succeeded && !result.Cancelled)
            ShowRefusal(problem ?? result.Reason);
        ReloadStrings();
    }

    // Reads the Strings again and shows the list.
    private void ReloadStrings()
    {
        _strings = Session.HasProject ? JobsEntry.Strings(Session) : Array.Empty<StringParams>();
        RefreshList();
    }

    // ---- the sub-tabs ----

    private void TabBar_SelectionChanged(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (!_loading && sender.SelectedItem is SelectorBarItem { Tag: string tag } && int.TryParse(tag, NumberStyles.None,
                CultureInfo.InvariantCulture, out int number))
            ShowTab((Tab)number);
    }

    // Shows a sub-tab. A sub-tab change saves nothing (contracts/ui.md section 4).
    private void ShowTab(Tab tab)
    {
        _tab = tab;
        if (tab == Tab.Data)
            _ = ShowStageAsync();
        // The preview of the run shows the support and the image of the String as they are now (its path is kept by RefreshPreviewAsync).
        if (tab == Tab.Run)
            _ = UpdatePreviewAsync();
        ApplyState();
    }

    // Sets the choice controls from the state of the editor.
    private void ShowChoices()
    {
        ShowSupportBox();
        ShowImageBox();
        ShowFixedSetBox();
        ShowAnchoredSetBox();
        ShowPlacement();
        ShowSpools();
        ShowParameterControls();
    }

    // ---- the state of the controls ----

    // Two columns from the page width TwoColumnsMinWidth. Below it the rail goes under the stage.
    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        RailColumn.Width = twoColumns ? new GridLength(340) : new GridLength(0);
        DataPanel.ColumnSpacing = twoColumns ? 24 : 0;
        Grid.SetColumn(StageHost, 0);
        Grid.SetColumnSpan(StageHost, twoColumns ? 1 : 2);
        Grid.SetRow(StageHost, twoColumns ? 1 : 0);
        Grid.SetColumn(RailScroll, twoColumns ? 1 : 0);
        Grid.SetColumnSpan(RailScroll, twoColumns ? 1 : 2);
        Grid.SetRow(RailScroll, 1);
    }

    // Sets the views and the actions from the state: the list or the editor, the sub-tab shown, and what the actions may do.
    private void ApplyState()
    {
        ListScroll.Visibility = VisibleIf(!_editing);
        WizardPanel.Visibility = VisibleIf(_editing);
        DataPanel.Visibility = VisibleIf(_editing && _tab == Tab.Data);
        ParamsPanel.Visibility = VisibleIf(_editing && _tab == Tab.Parameters);
        RunPanel.Visibility = VisibleIf(_editing && _tab == Tab.Run);
        ShellWindow.Current?.RefreshHeader();
        ShowTabBar();
        AddButton.IsEnabled = !_editing && Session.HasProject;
        RenameButton.IsEnabled = !_editing && StringList.SelectedItem is StringParams;
        DeleteButton.IsEnabled = !_editing && StringList.SelectedItem is StringParams;
        ApplyEditableState();
        ShowProblem();
        UpdateStop();
        UpdateJob();
    }

    // The sub-tabs: the one shown is selected. The sub-tabs are all reachable: a String is saved when the sub-tab changes.
    private void ShowTabBar()
    {
        SelectorBarItem[] tabs = { TabData, TabParameters, TabRun };
        Quietly(() =>
        {
            for (int i = 0; i < tabs.Length; i++)
                tabs[i].IsEnabled = _editing;
            TabBar.SelectedItem = tabs[(int)_tab];
        });
    }

    // Shows a refusal or a status line beside the actions. Null or empty shows nothing. The text stays in the tree, so that
    // the screen reader announces each change of it.
    private void ShowRefusal(string? text)
    {
        RefusalText.Text = text ?? string.Empty;
    }

    // Runs `change` with the events of the controls ignored (they set the controls from the String or from a choice).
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

    private static Visibility VisibleIf(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;

    // ---- the rules of the editor, as static checks (StringPageSelfTest) ----

    // The first "String <n>" that no String of the project has, so a free number is reused.
    internal static string DefaultStringName(IEnumerable<string> taken)
    {
        var names = new HashSet<string>(taken);
        int number = 1;
        while (names.Contains("String " + number.ToString(CultureInfo.InvariantCulture)))
            number++;
        return "String " + number.ToString(CultureInfo.InvariantCulture);
    }

    // The reason Start is refused, with the first missing item: name, support, image, spool, parameters, nail source. Null when
    // the String is complete.
    internal static string? StartRefusalOf(StartState state)
    {
        if (string.IsNullOrEmpty(state.Name))
            return NameReason;
        if (!state.HasSupport)
            return SupportReason;
        if (!state.HasImage)
            return ImageReason;
        if (!state.HasSpool)
            return SpoolReason;
        if (state.ParametersRefusal != null)
            return state.ParametersRefusal;
        return state.NailSourceRefusal;
    }

    // The reason a String has no nail source, or null when it has one. A support with fixed nails takes a fixed nail set, else the
    // String takes an anchored set of its image.
    internal static string? NailSourceRefusalOf(bool supportFixed, bool chosen, bool imageHasSets)
    {
        if (chosen)
            return null;
        if (supportFixed)
            return FixedNeededReason;
        return imageHasSets ? AnchoredNeededReason : NoNailSourceReason;
    }

    // The anchored sets of an image, in the order of the project. The sets of other images are left out.
    internal static IReadOnlyList<AnchoredSet> SetsOfImage(IReadOnlyList<AnchoredSet> sets, uint image) =>
        sets.Where(set => set.Image == image).ToList();

    // The nail source of a String after a choice of an anchored set: the set, and no fixed nail set.
    internal static NailChoice AfterAnchoredChoice(uint set) => new NailChoice(null, set);

    // The nail source of a String after a choice of a fixed nail set: the set, and no anchored set.
    internal static NailChoice AfterLayoutChoice(uint layout) => new NailChoice(layout, null);

    // The anchored set an image selects after a change: its only set, or none when it has several or none.
    internal static uint? AnchoredSetAfterImageChange(IReadOnlyList<AnchoredSet> sets) => sets.Count == 1 ? sets[0].Id : null;

    // The fixed nail set a support selects after a change: the only one it has, or none when it has several or none.
    internal static int? FixedSetAfterSupportChange(IReadOnlyList<int> setIds) => setIds.Count == 1 ? (int?)setIds[0] : null;

    // The support a new String starts with: the only one of the project, or none.
    internal static uint? SoleSupportId(IReadOnlyList<SupportItem> supports) => supports.Count == 1 ? (uint?)supports[0].Id : null;

    // The image a new String starts with: the only one of the project, or none.
    internal static uint? SoleImageId(IReadOnlyList<ImageItem> images) => images.Count == 1 ? (uint?)images[0].Id : null;

    // The anchored count of the run: "Anchored nails placed: <n> of <max>", with the numbers as they are.
    internal static string AnchoredCountText(int placed, int max) =>
        "Anchored nails placed: " + placed.ToString(CultureInfo.InvariantCulture) + " of " + max.ToString(CultureInfo.InvariantCulture);

    // The message of a failed save, with the reason of the core. The editor keeps its values.
    private static string SaveFailed(string reason) => reason + " It is not saved.";
}
