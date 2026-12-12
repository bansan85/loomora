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
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// A row of a list: the item it stands for, and the text it shows.
// A row of the lists: the item, its name (the accessible name of the row) and the text it shows.
internal sealed record NailsRow(object Item, string Name, string Text);

// A row of the image box: a picture of the project, or no picture (ImageId null). ToString is the name, which is what assistive
// technology reads for the row.
internal sealed record ImageChoice(uint? ImageId, string Name, ImageSource? Thumbnail)
{
    public override string ToString() => Name;
}

public sealed partial class NailsPage : Page
{
    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string NumbersNeeded = "Type a number in every field of the wizard.";
    private const string NoSupport = "Choose a support first.";
    private const string NoFill = "Choose a fill in the Fill step.";
    private const string NoImage = "No image";
    private const string NewZoneName = "Zone";
    private const double TwoColumnsMinWidth = 960;
    private const double DefaultWidthMm = 200;
    private const double DefaultHeightMm = 150;
    private const int DefaultCount = 500;
    private const double DefaultDiameterMm = 1;
    private const double DefaultMinDistanceMm = 1;
    private const double DefaultGridSpacingMm = 5;
    private const double DefaultMotifStepMm = 5;

    // The steps of the wizard. The number is the Tag of the step button (nails.step-<number>).
    private enum WizardStep
    {
        Support = 1,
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

    // The items of the project: the 2D supports (as the stage reads them), the same supports with their thumbnails (the support
    // box), the pictures, and the zones and compositions of every support.
    private List<FrameInfo> _supports = new List<FrameInfo>();
    private List<SupportItem> _supportItems = new List<SupportItem>();
    private ImageItem[] _images = Array.Empty<ImageItem>();
    private List<ZoneSummary> _zones = new List<ZoneSummary>();
    private List<CompositionSummary> _compositions = new List<CompositionSummary>();

    // The wizard and the composition it makes. A null zone id is a new zone, drawn from the boxes of step 2 and saved with the
    // first run or save. The name of a new zone is chosen when the wizard starts.
    private bool _wizardOpen;
    private WizardStep _step = WizardStep.Support;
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

    // The support the wizard uses, the picture and the stored zone it has chosen (null when it has none).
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
        _supportItems = Session.HasProject ? SupportStore.Read(Session).Where(support => !support.Is3D).ToList() : new List<SupportItem>();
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
        _picture = PictureOfChosenImage();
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
        _step = WizardStep.Support;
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

    private void BackToNails_Click(object sender, RoutedEventArgs e) => CloseWizard();

    private void Step_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: string tag } && int.TryParse(tag, NumberStyles.None, CultureInfo.InvariantCulture, out int number))
            GoTo((WizardStep)number);
    }

    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (_step != WizardStep.Support)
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
        ShowSupports();
        ShowZoneOptions();
        ShowImages();
        ShowFills();
        ShowParameters();
        ShowZoneStep();
    }

    // The zones of a support, in the order of the list.
    private IEnumerable<ZoneSummary> ZonesOfSupport(uint? frameId) => _zones.Where(zone => zone.FrameId == (int?)frameId);

    // The support box lists the 2D supports with their thumbnails and names, and selects the chosen one.
    private void ShowSupports()
    {
        Quietly(() =>
        {
            SupportBox.ItemsSource = _supportItems;
            SupportBox.SelectedItem = _supportItems.FirstOrDefault(support => support.Id == _frameId);
            SupportBox.IsEnabled = _supportItems.Count > 0;
        });
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && SupportBox.SelectedItem is SupportItem support)
            ChooseSupport(support.Id);
    }

    // The support chosen: its zone is a new one, with the default size and an unused name. The stage and the zone step follow.
    private void ChooseSupport(uint frameId)
    {
        _frameId = frameId;
        _zoneId = null;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        ShowZoneOptions();
        ShowZoneBoxes(zone: null);
        DraftChanged();
    }

    // The zone of the chosen support: New zone first (enabled when a support is chosen), then a radio button per zone the support has.
    private void ShowZoneOptions()
    {
        List<ZoneSummary> zones = ZonesOfSupport(_frameId).ToList();
        Quietly(() =>
        {
            while (ZoneOptions.Children.Count > 1)
                ZoneOptions.Children.RemoveAt(1);
            ZoneNewRadio.IsChecked = _zoneId == null;
            ZoneNewRadio.IsEnabled = ChosenFrame != null;
            foreach (ZoneSummary zone in zones)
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

    // The New zone radio button sets a new zone (Tag "new", so no id). A stored zone sets its id and shows its offset.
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

    // The image box lists "No image" and then the pictures of the project, each with its thumbnail, and selects the chosen one.
    private void ShowImages()
    {
        ImageChoice[] choices = new[] { new ImageChoice(null, NoImage, null) }
            .Concat(_images.Select(image => new ImageChoice(image.Id, image.Name, image.Thumbnail)))
            .ToArray();
        Quietly(() =>
        {
            ImageBox.ItemsSource = choices;
            ImageBox.SelectedItem = choices.FirstOrDefault(choice => choice.ImageId == _imageId);
        });
        ShowPictureType();
    }

    // The picture type of the chosen image, read only, under the image box.
    private void ShowPictureType() => PictureTypeText.Text = PictureTypeLabel();

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && ImageBox.SelectedItem is ImageChoice choice)
            ChooseImage(choice.ImageId);
    }

    // The image chosen: its picture kind is the type it has on the Images page. A fill the kind does not allow goes back to
    // outline, and the page says so.
    private void ChooseImage(uint? imageId)
    {
        _imageId = imageId;
        _picture = PictureOfChosenImage();
        string previous = _fill;
        string? reason = FillRefusal(_fill);
        if (reason != null)
            _fill = FillOutline;
        ShowPictureType();
        ShowFills();
        ShowParameters();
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

    // The draft changed: the nails of the last run no longer match it, so the stage and the wizard follow the new choices.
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
        SupportStep.Visibility = VisibleIf(_step == WizardStep.Support);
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
        BackToNailsButton.IsEnabled = _wizardOpen && !_busy;
        BackButton.IsEnabled = _wizardOpen && !_busy && _step != WizardStep.Support;
        NextButton.IsEnabled = _wizardOpen && !_busy && _step != WizardStep.Generate;
        AddButton.IsEnabled = !_busy && !_wizardOpen && Session.HasProject;
        DeleteZoneButton.IsEnabled = !_busy && !_wizardOpen && ZoneList.SelectedItem is NailsRow;
        StorageText.Text = StorageNote(_fill);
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
