// The Nails page (spec 011, ADR 0044): the list of the zones and the compositions of the project, and the wizard that makes one
// of them. The page holds no rule of placement or storage: the fills, their refusals and their storage come from NailsSession.
// This file holds the list, the steps and the state. NailsPage.Stage.cs draws the stage. NailsPage.Fills.cs holds the fills,
// their parameters, and the run and the save.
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
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// A row of a list: the item it stands for, and the text it shows.
// A row of the lists: the item, its name (the accessible name of the row) and the text it shows.
internal sealed record NailsRow(object Item, string Name, string Text);

public sealed partial class NailsPage : Page
{
    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string NumbersNeeded = "Type a number in every field of the wizard.";
    private const string NoSupport = "Choose a support first.";
    private const string NoFill = "Choose a fill in step 3.";
    private const string NoPictureOfKind = "The Images page has no picture of this kind.";
    private const string NewZoneName = "Zone";
    private const double TwoColumnsMinWidth = 960;
    private const double DefaultWidthMm = 200;
    private const double DefaultHeightMm = 150;
    private const int DefaultCount = 500;
    private const double DefaultDiameterMm = 1;
    private const double DefaultMinDistanceMm = 1;
    private const double DefaultGridSpacingMm = 5;
    private const double DefaultMotifStepMm = 5;

    // The steps of the wizard. The number is the one on the step button (nails.step-<number>).
    private enum WizardStep
    {
        Source = 1,
        Zone,
        Fill,
        Options,
        Generate,
    }

    private static ProjectSession Session => ProjectState.Session;

    // The nails session of the project: the zones, the compositions, the fills and their runs. It is made on first use, once the
    // page is in its window, because the session needs the XAML root of the window for its save dialogs.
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

    // The items of the project: the 2D supports, the pictures, and the zones and compositions of every support.
    private List<FrameInfo> _supports = new List<FrameInfo>();
    private ImageItem[] _images = Array.Empty<ImageItem>();
    private List<ZoneSummary> _zones = new List<ZoneSummary>();
    private List<CompositionSummary> _compositions = new List<CompositionSummary>();

    // The wizard and the composition it makes. A null zone id is a new zone, drawn from the boxes of step 2 and saved with the
    // first run or save. The name of a new zone is chosen when the wizard starts.
    private bool _wizardOpen;
    private WizardStep _step = WizardStep.Source;
    private uint? _frameId;
    private int? _zoneId;
    private int? _compositionId;
    private string _zoneName = NewZoneName;
    private PictureKind _picture = PictureKind.None;
    private uint? _imageId;
    private string _shape = ShapeRectangle;
    private string _fill = FillOutline;
    private string _densityMethod = DensityBlue;
    private string _motifPattern = MotifHatching;

    // The seed of the composition: drawn for a new one, read from a stored one (ADR 0034). Runs and saves send it unchanged.
    private string _seed = NewSeed();

    // The nails of the last run, shown until a choice changes. Null when none is shown.
    private List<LayoutNailMm>? _runNails;

    public NailsPage()
    {
        InitializeComponent();
        NavigationCacheMode = NavigationCacheMode.Required;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        Stage.LayoutMode = true;
        Stage.StageId = "nails.stage";
        Stage.ViewIdPrefix = "nails";
        Stage.LayoutOffsetCommitted += Stage_LayoutOffsetCommitted;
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

    // The support the wizard uses, and the picture and the stored zone it has chosen (null when it has none).
    private FrameInfo? ChosenFrame => _supports.FirstOrDefault(frame => frame.Id == _frameId);
    private ImageItem? ChosenImage => _images.FirstOrDefault(image => image.Id == _imageId);
    private ZoneSummary? StoredZone => _zones.FirstOrDefault(zone => zone.Id == _zoneId);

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

    // Reads the supports, the pictures, the zones and the compositions of the project. A new, opened or saved project replaces
    // them: the wizard then closes and its choices are cleared.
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
        ApplyState();
    }

    // Reads the zones and the compositions of every support of the project.
    private void ReloadItems()
    {
        var zones = new List<ZoneSummary>();
        var compositions = new List<CompositionSummary>();
        foreach (FrameInfo support in _supports)
        {
            zones.AddRange(Nails.ZonesOf((int)support.Id));
            compositions.AddRange(Nails.CompositionsOf((int)support.Id));
        }
        _zones = zones;
        _compositions = compositions;
    }

    // ---- the list ----

    // Shows the rows of the compositions and of the zones. The selection is cleared, so choosing a row again opens it.
    private void ShowLists()
    {
        Quietly(() =>
        {
            CompositionList.ItemsSource = _compositions
                .Select(composition => new NailsRow(composition, composition.Name, CompositionText(composition))).ToList();
            ZoneList.ItemsSource = _zones.Select(zone => new NailsRow(zone, zone.Name, ZoneText(zone))).ToList();
            CompositionList.SelectedItem = null;
            ZoneList.SelectedItem = null;
        });
    }

    private string CompositionText(CompositionSummary composition) =>
        $"{composition.Name}: {SupportName(composition.FrameId)}, zone {ZoneName(composition.LayoutId)}, " +
        $"{ImageName(composition.ImageId)}, fill {FillLabel(composition.Fill)}, {StorageBadge(composition.Dependent)}";

    private string ZoneText(ZoneSummary zone) =>
        $"{zone.Name}: {SupportName(zone.FrameId)}, offset {Mm(zone.OffsetXmm)} x {Mm(zone.OffsetYmm)} mm, " +
        $"used by {Plural(zone.UseCount, "composition")}";

    private string SupportName(int frameId) => _supports.FirstOrDefault(frame => (int)frame.Id == frameId)?.Name ?? "unknown support";

    private string ZoneName(int zoneId) => _zones.FirstOrDefault(zone => zone.Id == zoneId)?.Name ?? "unknown zone";

    private string ImageName(int? imageId) =>
        imageId is int id ? _images.FirstOrDefault(image => (int)image.Id == id)?.Name ?? "unknown picture" : "no picture";

    private void CompositionList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && CompositionList.SelectedItem is NailsRow { Item: CompositionSummary composition })
            OpenComposition(composition);
    }

    // The accessible name of a row is the name of its composition or zone, not the text it shows.
    private void NailsList_ContainerContentChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is NailsRow row)
            AutomationProperties.SetName(args.ItemContainer, row.Name);
    }

    private void ZoneList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading)
            ApplyState();
    }

    private void Add_Click(object sender, RoutedEventArgs e) => StartNew();

    // A new composition: the first support, no picture, the fill outline, a new zone with the default size, and a new seed.
    private void StartNew()
    {
        _compositionId = null;
        _zoneId = null;
        _frameId = _supports.FirstOrDefault()?.Id;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        _picture = PictureKind.None;
        _imageId = null;
        _shape = ShapeRectangle;
        _fill = FillOutline;
        _densityMethod = DensityBlue;
        _motifPattern = MotifHatching;
        _seed = NewSeed();
        ShowNumbers(zone: null);
        OpenWizard();
    }

    // Edits a composition: its support, its zone (read only), its picture, its fill, its seed and its numbers. The stored zone
    // offset is shown.
    private void OpenComposition(CompositionSummary composition)
    {
        _compositionId = composition.Id;
        _frameId = (uint)composition.FrameId;
        _zoneId = composition.LayoutId;
        _imageId = composition.ImageId is int image ? (uint)image : (uint?)null;
        _picture = ChosenImage is ImageItem picture ? KindOf(picture) : PictureKind.None;
        _shape = ShapeRectangle;
        _fill = composition.Fill;
        _seed = composition.Seed ?? NewSeed();
        _densityMethod = composition.DensityMethod ?? DensityBlue;
        _motifPattern = composition.MotifPattern ?? MotifHatching;
        ShowNumbers(StoredZone, composition);
        OpenWizard();
    }

    // A seed of 16 lower-case hexadecimal digits (ADR 0034). The page draws it once per composition, so each run gives the same nails.
    private static string NewSeed() => Random.Shared.NextInt64().ToString("x16", CultureInfo.InvariantCulture);

    private async void DeleteZone_Click(object sender, RoutedEventArgs e) => await DeleteZoneAsync();

    // Deletes the zone chosen in the list. The session refuses it while a composition uses it, and names the compositions.
    private async Task DeleteZoneAsync()
    {
        if (ZoneList.SelectedItem is not NailsRow { Item: ZoneSummary zone })
            return;
        SetBusy(true);
        try
        {
            SaveResult result = await Nails.DeleteZoneAsync(zone.Id, _lifetime.Token);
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

    // ---- the wizard ----

    private void OpenWizard()
    {
        _wizardOpen = true;
        _step = WizardStep.Source;
        _runNails = null;
        ShowRefusal(null);
        ReportText.Text = string.Empty;
        ShowChoices();
        ShowPicture();
        _ = ShowStageAsync();
        ApplyState();
    }

    // Returns to the list. The wizard's choices are dropped.
    private void CloseWizard()
    {
        _wizardOpen = false;
        _runNails = null;
        ShowLists();
        ApplyState();
    }

    private void Step_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: string tag } && int.TryParse(tag, NumberStyles.None, CultureInfo.InvariantCulture, out int number))
            GoTo((WizardStep)number);
    }

    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (_step == WizardStep.Source)
            CloseWizard();
        else
            GoTo((WizardStep)((int)_step - 1));
    }

    private void Next_Click(object sender, RoutedEventArgs e)
    {
        if (_step != WizardStep.Generate)
            GoTo((WizardStep)((int)_step + 1));
    }

    private void GoTo(WizardStep step)
    {
        _step = step;
        ApplyState();
    }

    // Sets every choice control from the state of the wizard.
    private void ShowChoices()
    {
        Quietly(() =>
        {
            SupportA.Content = SupportLabel(0);
            SupportB.Content = SupportLabel(1);
            SupportA.IsEnabled = _supports.Count > 0;
            SupportB.IsEnabled = _supports.Count > 1;
            SupportA.IsChecked = _supports.Count > 0 && _frameId == _supports[0].Id;
            SupportB.IsChecked = _supports.Count > 1 && _frameId == _supports[1].Id;
        });
        ShowZoneOptions();
        ShowPictureOptions();
        ShowFills();
        ShowParameters();
        ShowZoneStep();
    }

    private string SupportLabel(int index) => index < _supports.Count ? _supports[index].Name : "No support";

    // The zone options of the chosen support: the new zone (in the markup), then each zone the support has.
    private void ShowZoneOptions()
    {
        Quietly(() =>
        {
            while (ZoneOptions.Children.Count > 1)
                ZoneOptions.Children.RemoveAt(1);
            ZoneNewRadio.IsChecked = _zoneId == null;
            ZoneNewRadio.IsEnabled = ChosenFrame != null;
            foreach (ZoneSummary zone in _zones.Where(candidate => candidate.FrameId == (int?)_frameId))
            {
                var radio = new RadioButton
                {
                    GroupName = "Zone",
                    Content = $"{zone.Name}, used by {Plural(zone.UseCount, "composition")}",
                    Tag = zone.Id,
                    IsChecked = _zoneId == zone.Id,
                };
                radio.Checked += Zone_Checked;
                AutomationProperties.SetName(radio, zone.Name);
                AutomationProperties.SetAutomationId(radio, "nails.zone-option-" + zone.Id.ToString(CultureInfo.InvariantCulture));
                ZoneOptions.Children.Add(radio);
            }
        });
    }

    private void Support_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        FrameInfo? support = ReferenceEquals(sender, SupportB) ? _supports.ElementAtOrDefault(1) : _supports.FirstOrDefault();
        if (support == null)
            return;
        _frameId = support.Id;
        _zoneId = null;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        ShowZoneOptions();
        ShowZoneBoxes(zone: null);
        DraftChanged();
    }

    private void Zone_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: var tag })
            return;
        _zoneId = tag as int?;
        if (_zoneId == null)
        {
            _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
            ShowZoneBoxes(zone: null);
        }
        else
        {
            ShowZoneBoxes(StoredZone);
        }
        DraftChanged();
    }

    private void Shape_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: string shape })
            return;
        _shape = shape;
        ShowZoneStep();
        DraftChanged();
    }

    private void Picture_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: string tag })
            return;
        ChoosePicture(PictureOf(tag));
    }

    // The picture kind chosen: the first picture of that kind on the Images page is used. A fill the kind does not allow goes
    // back to outline, and the page says so.
    private void ChoosePicture(PictureKind kind)
    {
        _picture = kind;
        _imageId = kind == PictureKind.None ? null : FirstImageOf(kind)?.Id;
        string previous = _fill;
        string? reason = FillRefusal(_fill);
        if (reason != null)
            _fill = FillOutline;
        ShowPictureOptions();
        ShowFills();
        ShowPicture();
        DraftChanged();
        if (reason != null)
            ShowRefusal($"{FillLabel(previous)} is not available for this picture: {reason}. The fill is outline.");
    }

    private void Number_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (!_loading)
            DraftChanged();
    }

    private void Brightness_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        ApplyAdjustments();
        DraftChanged();
    }

    // The draft changed: the nails of the last run no longer match it, so the stage and the summary follow the new choices.
    private void DraftChanged()
    {
        _runNails = null;
        ShowZoneStep();
        _ = ShowStageAsync();
        ApplyState();
    }

    // Shows the number boxes: the stored count, nail diameter, minimum distance and brightness of a composition, or the
    // defaults of a new one. The zone's offset comes from the zone when one is given.
    private void ShowNumbers(ZoneSummary? zone, CompositionSummary? composition = null)
    {
        ShowZoneBoxes(zone);
        Quietly(() =>
        {
            CountBox.Value = composition?.Count ?? DefaultCount;
            DiameterBox.Value = composition?.DiameterMm ?? DefaultDiameterMm;
            MinDistanceBox.Value = composition?.MinDistanceMm ?? DefaultMinDistanceMm;
            GridSpacingBox.Value = DefaultGridSpacingMm;
            MotifStepBox.Value = DefaultMotifStepMm;
            BrightnessSlider.Value = composition?.Brightness ?? 0;
        });
    }

    // The size and the offset of the zone boxes: the defaults for a new zone, the offset of the zone for a stored one.
    private void ShowZoneBoxes(ZoneSummary? zone)
    {
        Quietly(() =>
        {
            WidthBox.Value = DefaultWidthMm;
            HeightBox.Value = DefaultHeightMm;
            OffsetXBox.Value = zone?.OffsetXmm ?? 0;
            OffsetYBox.Value = zone?.OffsetYmm ?? 0;
        });
    }

    // Step 2: a stored zone is read only, and its size is not shown. A new zone is drawn from the boxes.
    private void ShowZoneStep()
    {
        ZoneSummary? stored = StoredZone;
        bool isNew = _zoneId == null;
        Quietly(() =>
        {
            ZoneNote.Text = stored == null
                ? "A new zone is saved with the first Generate or Save."
                : $"A stored zone, used by {Plural(stored.UseCount, "composition")}. Its shape and size are read only.";
            ShapeRectangleRadio.IsChecked = _shape == ShapeRectangle;
            ShapeCircleRadio.IsChecked = _shape == ShapeCircle;
            ShapeRectangleRadio.IsEnabled = isNew;
            ShapeCircleRadio.IsEnabled = isNew;
            WidthBox.Header = _shape == ShapeCircle ? "Diameter (mm)" : "Width (mm)";
            WidthBox.Visibility = VisibleIf(isNew);
            HeightBox.Visibility = VisibleIf(isNew && _shape != ShapeCircle);
            OffsetXBox.IsEnabled = isNew;
            OffsetYBox.IsEnabled = isNew;
            Stage.ReadOnly = !isNew;
            BrightnessSlider.IsEnabled = _picture != PictureKind.None;
        });
    }

    // Lets each picture kind choose itself when the Images page has a picture of that kind.
    private void ShowPictureOptions()
    {
        Quietly(() =>
        {
            PicturePhotographRadio.IsEnabled = FirstImageOf(PictureKind.Photograph) != null;
            PictureSolidRadio.IsEnabled = FirstImageOf(PictureKind.SolidShapes) != null;
            AutomationProperties.SetHelpText(PicturePhotographRadio,
                PicturePhotographRadio.IsEnabled ? string.Empty : NoPictureOfKind);
            AutomationProperties.SetHelpText(PictureSolidRadio,
                PictureSolidRadio.IsEnabled ? string.Empty : NoPictureOfKind);
            PictureNoneRadio.IsChecked = _picture == PictureKind.None;
            PicturePhotographRadio.IsChecked = _picture == PictureKind.Photograph;
            PictureSolidRadio.IsChecked = _picture == PictureKind.SolidShapes;
        });
    }

    // A drag or a keyboard nudge of the stage moves a new zone: the offset goes to its boxes. A stored zone is read only.
    private void Stage_LayoutOffsetCommitted(object? sender, (double X, double Y) offset)
    {
        if (_zoneId != null)
            return;
        Quietly(() =>
        {
            OffsetXBox.Value = offset.X;
            OffsetYBox.Value = offset.Y;
        });
        DraftChanged();
    }

    // ---- the layout and the state of the controls ----

    // Two columns from the page width TwoColumnsMinWidth. Below it the rail goes under the stage.
    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        RailColumn.Width = twoColumns ? new GridLength(340) : new GridLength(0);
        PageGrid.ColumnSpacing = twoColumns ? 24 : 0;
        Grid.SetColumnSpan(StageHost, twoColumns ? 1 : 2);
        Grid.SetColumn(Rail, twoColumns ? 1 : 0);
        Grid.SetColumnSpan(Rail, twoColumns ? 1 : 2);
        Grid.SetRow(Rail, twoColumns ? 0 : 1);
    }

    // Sets the views and the actions from the state: the list or the wizard, the step shown, and what the actions may do.
    private void ApplyState()
    {
        ListScroll.Visibility = VisibleIf(!_wizardOpen);
        WizardScroll.Visibility = VisibleIf(_wizardOpen);
        SourceStep.Visibility = VisibleIf(_step == WizardStep.Source);
        ZoneStep.Visibility = VisibleIf(_step == WizardStep.Zone);
        FillStep.Visibility = VisibleIf(_step == WizardStep.Fill);
        OptionsStep.Visibility = VisibleIf(_step == WizardStep.Options);
        GenerateStep.Visibility = VisibleIf(_step == WizardStep.Generate);
        bool ready = _wizardOpen && !_busy && RunProblem() == null;
        GenerateButton.IsEnabled = ready;
        SaveButton.IsEnabled = ready;
        string help = ready ? string.Empty : RunProblem() ?? string.Empty;
        AutomationProperties.SetHelpText(GenerateButton, help);
        AutomationProperties.SetHelpText(SaveButton, help);
        string back = _step == WizardStep.Source ? "Back to the list" : "Back";
        BackButton.Content = back;
        AutomationProperties.SetName(BackButton, back);
        BackButton.IsEnabled = _wizardOpen && !_busy;
        NextButton.IsEnabled = _wizardOpen && !_busy && _step != WizardStep.Generate;
        AddButton.IsEnabled = !_busy && !_wizardOpen && Session.HasProject;
        DeleteZoneButton.IsEnabled = !_busy && !_wizardOpen && ZoneList.SelectedItem is NailsRow;
        SummaryText.Text = _wizardOpen ? SummaryOf() : string.Empty;
        StorageText.Text = StorageNote(_fill);
    }

    // The summary line: the support, the zone, the picture, the fill and the offset chosen so far.
    private string SummaryOf()
    {
        FrameInfo? support = ChosenFrame;
        if (support == null)
            return "Choose a support to start.";
        string zone = _zoneId is int id ? $"zone {ZoneName(id)}" : $"new zone {_zoneName}";
        string picture = ChosenImage is ImageItem image ? $"picture {image.Name}" : "no picture";
        return $"{support.Name}, {zone}, {picture}, fill {FillLabel(_fill)}.";
    }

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
