// The Fixed nails sub-tab of the support editor (spec 014, contracts/ui.md section 2, spec FR-004 to FR-008, FR-043): the fixed
// nail sets of the support, in a dropdown with + and -. A set that a String uses is read only, with a note that names those
// Strings. A set takes a name, a nailing area shape, an offset, a fill (Outline or Interior) and its options. The nails are computed
// in real time: each change of a value starts a run of the fill (LatestRunner), and a successful run stores the set with its
// nails. The name is stored on commit. The sets and their storage come from FixedNailsSession. This file holds the page side only.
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
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// What a finished run does with its result: a newer change made it stale (Drop), a refused run shows its reason (Refuse), and a
// successful latest run stores its nails (Store).
internal enum RunOutcomeAction
{
    Drop,
    Refuse,
    Store,
}

// What can end a fixed nail run in progress: the person leaves the Supports page, the set of the run is removed, or the project
// is another one (closed or replaced).
internal enum FixedRunEnd
{
    PageLeft,
    SetRemoved,
    ProjectClosed,
}

public sealed partial class SupportsPage
{
    // The fills of a fixed nail set, by their names in the core: the two fills of the nailing area.
    private const string FillOutline = "outline";
    private const string FillInterior = "interior";
    internal static readonly IReadOnlyList<string> FixedFills = new[] { FillOutline, FillInterior };
    // The interior placements, in the order of the Placement dropdown: Delaunay, then grid.
    internal static readonly IReadOnlyList<string> FixedPlacements = new[] { LayoutStore.MethodDelaunay, LayoutStore.MethodGrid };

    // The range of the maximum number of nails of a fixed nail set, and its value for a new set.
    internal const int NailCountMin = 5;
    internal const int NailCountMax = 100000;
    internal const int NailCountDefault = 500;

    // The range as the fields show it in their help text.
    internal static string NailCountRange => string.Format(CultureInfo.InvariantCulture, "{0} to {1:N0}, default {2}",
        NailCountMin, NailCountMax, NailCountDefault);

    // The maximum number of nails is a whole number in its range: a decimal is refused (FixedProblem), and its spin step is 1.
    internal static readonly FieldRule NailCountRule = new FieldRule("Maximum number of nails", NailCountMin, NailCountMax, Whole: true);

    private const string ShapeRectangle = "rectangle";
    private const string ShapeCsv = "free";
    private const string CsvLabel = "CSV coordinates";
    private const string CsvReason = "Reading a CSV file is not available in this version.";
    private const string UsedSetReason = "A String uses this set, so it is read only.";
    private const string NewSetLabel = "New fixed nail set";
    // The key of the New fixed nail set entry of the dropdown of the sets (a stored set has its identifier as its key).
    private const string NewSetKey = "new";
    private const string NumbersNeeded = "Type a number in every field of Fixed nails.";
    private const string NotListed = "The fixed nail set was saved, but the list of fixed nail sets does not show it.";
    private const double DefaultNailingAreaSizeMm = 200;
    private const double DefaultNailingAreaHeightMm = 150;
    // The grid spacing of a new set: 1 cm, a multiple of the default minimum distance, so the Grid placement is valid.
    internal const double DefaultGridSpacingMm = LayoutStore.DefaultGridSpacingMm;
    private const double DefaultDiameterMm = 1;
    // The minimum distance between the centres of two nails of a new set: 1 cm.
    internal const double DefaultMinDistanceMm = 10;
    // The check box Combine with outline of a new set is checked. A stored set takes its stored member (an absent member: unchecked).
    internal const bool DefaultOutline = true;
    // The interior placement of a new set is Delaunay. A stored set takes its stored member (an absent member: grid).
    internal const string DefaultMethod = LayoutStore.MethodDelaunay;
    // The label, the accessible name and the help text of the minimum distance. The help text gives its meaning: the distance is measured
    // between nail centres, and from a nail centre to the support edge.
    internal const string FixedMinDistanceLabel = "Minimum distance (mm)";
    internal const string FixedMinDistanceName = "Minimum distance in millimetres";
    internal const string FixedMinDistanceHelp =
        "The smallest distance between the centres of two nails, and between a nail centre and the edge of the support, in millimetres.";
    private const double ThumbnailSize = 40;
    private const double ThumbnailMargin = 2;
    // The line of a nailing area thumbnail (px).
    private const double ThumbnailStroke = 1.5;
    private const double FillIconSize = 36;

    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // The Fixed nails service of the project, made on first use: it needs the XAML root of the window for its dialogs.
    private FixedNailsSession? _fixedNails;
    private FixedNailsSession Fixed => _fixedNails ??= new FixedNailsSession(Session, XamlRoot);

    // The fixed nail sets of the support being edited, as last read.
    private IReadOnlyList<FixedSetSummary> _sets = Array.Empty<FixedSetSummary>();
    // The entries the dropdown of the sets lists, as last built (ReadFixedSets).
    private List<(object Key, string Name)> _listedSets = new();

    // Whether a set is shown (_setOpen), and which: null for a new one. No set is shown while the support has none and + was
    // not pressed: _setId is then null too (ChooseFixedSet, ShowNoFixedSet). The fill and the shape token of a new set.
    private bool _setOpen;
    private int? _setId;
    private string _fill = FillOutline;
    private string _shape = ShapeRectangle;
    // The interior placement of the set shown (LayoutStore.MethodDelaunay or MethodGrid).
    private string _method = DefaultMethod;

    // The description last shown as the name of the set, or null when the dropdown shows a typed or a stored name (FollowShapeName).
    private string? _shownDescription;

    // The runs of the set shown: one at a time, and the latest values win (LatestRunner). Made in the constructor (InitFixedNails).
    private readonly LatestRunner _fixedRun;

    // The stage of the set shown (outline, no-nail zone and nails) is drawn at most once per StageIntervalMs while the value or the
    // session changes, and once after its last change. The runs and their stores are not delayed.
    private const int StageIntervalMs = 100;
    private DispatcherQueueTimer? _stageLater;
    private bool _stageWaiting;

    // The blocks of the fields of a set (Layout, Size and position, Nails): one open at a time, the first when a set is chosen.
    private Accordion? _fixedBlocks;

    // True while the Fixed nails controls are set from the state: their events then change nothing.
    private bool _fixedLoading;

    // The number of the last stage request (of either sub-tab): an answer that arrives after a newer one is dropped.
    private int _stageTicket;

    // The inputs of the last stage draw of the Fixed nails tab (FixedStageKey): a draw with the same inputs is skipped.
    private FixedStageKey? _drawnStage;

    // ---- the sub-tab and the controls ----

    // Sets the controls that do not change with the project: the shapes of the Nailing area dropdown, the fills, the range of the
    // maximum number of nails.
    private void InitFixedNails()
    {
        FixedAreaShape.SetIdPrefix("supports.fixed-area-");
        foreach (string token in NailingAreaKeys)
            FixedAreaBox.Items.Add(ShapeEntryOf(token));
        foreach (string fill in FixedFills)
        {
            string label = FillLabel(fill);
            FixedFillBox.Items.Add(EntryOf(fill, label, RowOf(FillIcon(IconIndexOf(fill)), label), "supports.fixed-fill-" + fill, null));
        }
        foreach (string method in FixedPlacements)
        {
            string label = PlacementLabel(method);
            FixedPlacementBox.Items.Add(EntryOf(method, label, new TextBlock { Text = label }, "supports.fixed-placement-" + method, null));
        }
        FixedCountBox.Minimum = NailCountMin;
        FixedCountBox.Maximum = NailCountMax;
        AutomationProperties.SetHelpText(FixedCountBox, NailCountRange);
        FixedMinDistanceBox.Header = FixedMinDistanceLabel;
        AutomationProperties.SetName(FixedMinDistanceBox, FixedMinDistanceName);
        // The decimal boxes take their spin steps of 0.1 (SpinStep). Their changes reach FixedNumber_ValueChanged once per value.
        SpinStep.Attach(FixedOffsetXBox, 0.1m, FixedNumber_ValueChanged);
        SpinStep.Attach(FixedOffsetYBox, 0.1m, FixedNumber_ValueChanged);
        SpinStep.Attach(FixedDiameterBox, 0.1m, FixedNumber_ValueChanged);
        SpinStep.Attach(FixedMinDistanceBox, 0.1m, FixedNumber_ValueChanged);
        _fixedBlocks = new Accordion(FixedLayoutBlock, FixedSizeBlock, FixedNailsBlock);
        // Enter and the loss of focus of the text box of the dropdown store the name typed in it: that box exists once the dropdown is loaded.
        FixedSetBox.Loaded += (_, _) => HookSetNameBox();
    }

    // Hooks Enter and the loss of focus of the text box of the dropdown (CommitFixedName). Each hook is removed before it is added, so a
    // second load of the dropdown keeps one hook.
    private void HookSetNameBox()
    {
        if (FindSetNameBox(FixedSetBox) is not { } box)
            return;
        box.KeyDown -= FixedSetBox_KeyDown;
        box.KeyDown += FixedSetBox_KeyDown;
        box.LostFocus -= FixedSetBox_LostFocus;
        box.LostFocus += FixedSetBox_LostFocus;
    }

    // The shape tokens of the Nailing area dropdown, in the order of the support picker (CSV coordinates last, disabled).
    internal static IReadOnlyList<string> NailingAreaKeys => FixedNailsSession.NailingAreaShapes;

    // The Fixed nails sub-tab opens on the support as stored (StoreAsync). When the support cannot be stored, the editor stays on Shape,
    // with the reason shown (spec FR-004).
    private async Task OpenFixedNailsAsync()
    {
        if (!await StoreAsync("Opening Fixed nails"))
        {
            ShowTab(SupportTab.Shape);
            return;
        }
        ShowTab(SupportTab.FixedNails);
        RefreshFixedNails();
    }

    // Saves the support with the busy flag set, so that another operation waits for it. Returns the saved support, or null.
    private async Task<uint?> SaveChangesAsync()
    {
        _working = true;
        try
        {
            return await SaveAsync();
        }
        finally
        {
            _working = false;
        }
    }

    // Shows the chosen set, on its first block: a new set takes the defaults until CreateFixedSetAsync stores it, a stored one shows its
    // values and its stored nails (no run: a run would compute new nails).
    private void ChooseFixedSet(int? setId)
    {
        _setOpen = true;
        _setId = setId;
        _fixedBlocks?.OpenFirst();
        ShowFixedReport(string.Empty);
        ReadFixedSets();
        FillFixedFields();
        ApplyFixedState();
        _ = ShowFixedStageAsync();
    }

    // Reads the sets again after a change of the session. The fields are filled again only when the set shown changed: a store of
    // the page raises this change too, and the values the person typed meanwhile must stay. The stage is requested, not drawn, so a
    // store and a value change share one wait (ShowStageLater).
    private void RefreshFixedNails()
    {
        int? previous = _setId;
        ReadFixedSets();
        if (previous != _setId)
            FillFixedFields();
        ApplyFixedState();
        ShowStageLater();
    }

    // Shows the first set of the support, or no set when it has none: the dropdown is then empty and + starts a set.
    private void ChooseFirstFixedSet()
    {
        int? first = _editing is SupportItem support && Session.HasProject
            ? Fixed.FixedSetsOf((int)support.Id).FirstOrDefault()?.Id
            : null;
        if (first != null)
            ChooseFixedSet(first);
        else
            ShowNoFixedSet();
    }

    // Shows no set: the dropdown empty, no field, and + as the main action. No run starts until a set is made.
    private void ShowNoFixedSet()
    {
        _setOpen = false;
        _setId = null;
        ShowFixedReport(string.Empty);
        ReadFixedSets();
        ApplyFixedState();
        _ = ShowFixedStageAsync();
    }

    // Reads the sets of the support, and fills the dropdown: the sets, then New fixed nail set while a new set is made. A set that is
    // gone leaves the selection on the first set, or on no set when none is left.
    private void ReadFixedSets()
    {
        if (_editing is not SupportItem support || !Session.HasProject)
            _sets = Array.Empty<FixedSetSummary>();
        else
            _sets = Fixed.FixedSetsOf((int)support.Id);
        if (_setId != null && !_sets.Any(set => set.Id == _setId))
        {
            _setId = _sets.FirstOrDefault()?.Id;
            _setOpen = _setId != null;
        }
        _fixedLoading = true;
        try
        {
            // The dropdown is editable: the text typed in it stays, as the selection and the list change would replace it.
            string typed = FixedSetBox.Text;
            var listed = new List<(object Key, string Name)>();
            foreach (FixedSetSummary set in _sets)
                listed.Add((set.Id, set.Name));
            if (_setOpen && _setId == null)
                listed.Add((NewSetKey, NewSetLabel));
            // The items are rebuilt only when the list changed: a rebuild while the dropdown is choosing one of its items breaks it.
            if (!listed.SequenceEqual(_listedSets))
            {
                FixedSetBox.Items.Clear();
                foreach ((object key, string name) in listed)
                    FixedSetBox.Items.Add(EntryOf(key, name, name, null, null));
                _listedSets = listed;
            }
            SelectEntry(FixedSetBox, !_setOpen ? null : _setId is int id ? id : NewSetKey);
            FixedSetBox.Text = _setOpen ? typed : string.Empty;
        }
        finally
        {
            _fixedLoading = false;
        }
    }

    // Fills the fields from the chosen set. A stored set shows its name, its nailing area, its offset, its fill and its options, with its
    // note while a String uses it. A new set takes the defaults and a free name. With no
    // set shown, the fields are hidden and keep their values. Filling starts no run.
    private void FillFixedFields()
    {
        if (!_setOpen)
            return;
        FixedSetSummary? stored = _sets.FirstOrDefault(set => set.Id == _setId);
        ShapeSpec? spec = stored == null ? null : Fixed.ShapeOfFixedSet(stored.Id);
        _fixedLoading = true;
        try
        {
            if (stored == null)
                FillNewSetFields();
            else
                FillStoredSetFields(stored, spec);
        }
        finally
        {
            _fixedLoading = false;
        }
    }

    private void FillNewSetFields()
    {
        _fill = FillOutline;
        _shape = ShapeRectangle;
        SelectEntry(FixedAreaBox, _shape);
        FixedAreaShape.SetSpec(DefaultSpecOf(_shape));
        FixedOffsetXBox.Value = 0;
        FixedOffsetYBox.Value = 0;
        SelectEntry(FixedFillBox, _fill);
        SelectEntry(FixedPlacementBox, _method);
        FixedGridSpacingBox.Value = DefaultGridSpacingMm;
        FixedGridSpacingBox.Visibility = Show(_fill == FillInterior);
        FixedCountBox.Value = NailCountDefault;
        FixedDiameterBox.Value = DefaultDiameterMm;
        FixedMinDistanceBox.Value = DefaultMinDistanceMm;
        FixedOutlineBox.IsChecked = DefaultOutline;
        _method = DefaultMethod;
        FixedNoteText.Text = string.Empty;
        ShowDescriptionName();
    }

    private void FillStoredSetFields(FixedSetSummary stored, ShapeSpec? spec)
    {
        string? token = spec == null ? null : FixedNailsSession.TokenOfShape(spec.Shape);
        LayoutParams options = Fixed.OptionsOfFixedSet(stored.Id);
        _fill = options.Fill;
        _shape = token ?? ShapeRectangle;
        _shownDescription = null;
        FixedSetBox.Text = stored.Name;
        SelectEntry(FixedAreaBox, token);
        FixedAreaShape.SetSpec(spec ?? DefaultSpecOf(_shape));
        FixedOffsetXBox.Value = stored.OffsetXmm;
        FixedOffsetYBox.Value = stored.OffsetYmm;
        SelectEntry(FixedFillBox, _fill);
        FixedGridSpacingBox.Value = options.GridSpacingMm;
        FixedGridSpacingBox.Visibility = Show(_fill == FillInterior);
        FixedCountBox.Value = options.MaxNails > 0 ? options.MaxNails : NailCountDefault;
        FixedDiameterBox.Value = options.NailDiameterMm;
        FixedMinDistanceBox.Value = options.MinDistanceMm;
        FixedOutlineBox.IsChecked = options.Outline;
        _method = options.Method;
        SelectEntry(FixedPlacementBox, _method);
        FixedNoteText.Text = StoredSetNote(stored);
    }

    // The stored set shown, or null for a new set.
    private FixedSetSummary? ShownSet() => _sets.FirstOrDefault(set => set.Id == _setId);

    // The enabled state of the Fixed nails controls. A set that a String uses is read only, a light project is read only, and a
    // pending operation turns the controls off. A new set and a stored set in no use are editable, and their runs show the reason
    // a run cannot start in FixedReason. The controls stay usable while a run is pending. With no set shown, only the dropdown and +
    // (the main action) are shown.
    private void ApplyFixedState()
    {
        FixedSetSummary? set = ShownSet();
        bool stored = set != null;
        bool light = Session.IsReadOnly;
        bool usedSet = !FixedSetIsEditable(set, lightProject: false);
        bool editable = FixedFieldsEditable(set, light, _working);
        string? problem = !_setOpen || usedSet ? null : FixedProblem();
        string offReason = FieldsOffReason(usedSet) ?? string.Empty;
        SetFieldEnabled(FixedAreaBox, editable, offReason);
        SetFieldEnabled(FixedAreaShape, editable, offReason);
        SetFieldEnabled(FixedOffsetXBox, editable, offReason);
        SetFieldEnabled(FixedOffsetYBox, editable, offReason);
        SetFieldEnabled(FixedFillBox, editable, offReason);
        SetFieldEnabled(FixedPlacementBox, editable, offReason);
        SetFieldEnabled(FixedGridSpacingBox, editable, offReason);
        SetFieldEnabled(FixedCountBox, editable, offReason, NailCountRange);
        SetFieldEnabled(FixedDiameterBox, editable, offReason);
        SetFieldEnabled(FixedMinDistanceBox, editable, offReason, FixedMinDistanceHelp);
        SetFieldEnabled(FixedOutlineBox, editable, offReason);
        FixedFillBox.Visibility = Show(!usedSet);
        FixedPlacementBox.Visibility = Show(!usedSet && InteriorOptionsShown(_fill));
        FixedOutlineBox.Visibility = Show(!usedSet && InteriorOptionsShown(_fill));
        FixedLayoutBlock.Visibility = Show(_setOpen);
        FixedSizeBlock.Visibility = Show(_setOpen);
        FixedNailsBlock.Visibility = Show(_setOpen && !usedSet);
        FixedNoteText.Visibility = Show(usedSet);
        FixedReason.Text = problem ?? string.Empty;
        FixedReason.Visibility = Show(problem != null);
        // The dropdown lists the stored sets and the new set being made, and it is empty with no set. + starts a new set from a stored
        // one or from no set (a new set is already open otherwise), and - deletes the stored set shown. With no set shown, + is the
        // main action of the rail, in the accent colour.
        FixedSetBox.IsEnabled = FixedSetBoxEnabled(_working, _sets.Count > 0, _setOpen && _setId == null);
        FixedSetBox.IsEditable = SetNameEditable(_setOpen, light);
        FixedAddSetButton.IsEnabled = (stored || !_setOpen) && !light && !_working;
        FixedRemoveSetButton.IsEnabled = stored && !light && !_working;
        SetAccent(FixedAddSetButton, !_setOpen);
    }

    // Gives a button the accent style of the main action of its view, or the default style.
    private static void SetAccent(Button button, bool accent) =>
        button.Style = accent ? (Style)Application.Current.Resources["AccentButtonStyle"] : null;

    // Shows the report of the last successful run of the set shown. An empty text hides it, so that it takes no space.
    private void ShowFixedReport(string text)
    {
        FixedReportText.Text = text;
        FixedReportText.Visibility = Show(text.Length > 0);
    }

    // The reason the fields of the set are off: a light project, a pending operation, or a set that a String uses (read only). Null
    // when they are on.
    private string? FieldsOffReason(bool usedSet) =>
        ReadOnly.Reason(Session) ?? (_working ? BusyReason : usedSet ? UsedSetReason : null);

    // Turns a field of the set on, with its own help text, or off with the reason as its help text (the accessible description
    // of a field that is off).
    private static void SetFieldEnabled(Control field, bool enabled, string offReason, string onHelp = "")
    {
        field.IsEnabled = enabled;
        AutomationProperties.SetHelpText(field, enabled ? onHelp : offReason);
    }

    // The reason a run of the set cannot start, or null when it can: a light project, a nailing area out of range, a number that is not
    // filled in, a maximum number of nails that is not a whole number, or a grid spacing that breaks its rule. A blank name is not a
    // reason: it falls back to the description (NameOfDraft).
    private string? FixedProblem() =>
        FixedValuesProblem() ?? GridSpacingReason(_fill, _method, FixedGridSpacingBox.Value, FixedMinDistanceBox.Value);

    // The first refusal of the fields of the set that a stored value cannot pass: the project, the nailing area, the numbers and the count.
    private string? FixedValuesProblem()
    {
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (FixedAreaShape.Problem is string shapeProblem)
            return shapeProblem;
        if (!NumbersFilled())
            return NumbersNeeded;
        return NailCountRule.Problem(FixedCountBox.Value);
    }

    // Whether every number of the new set holds a number. The grid spacing counts only for the Interior fill.
    private bool NumbersFilled() =>
        new[] { FixedOffsetXBox.Value, FixedOffsetYBox.Value, FixedCountBox.Value, FixedDiameterBox.Value, FixedMinDistanceBox.Value }
            .All(value => !double.IsNaN(value))
        && (_fill != FillInterior || !double.IsNaN(FixedGridSpacingBox.Value));

    // A change of a value of the set shown: the refusal goes, the stage and the controls follow, and the nails are computed again.
    // The report of the last run stays until the next run replaces it.
    private void FixedChanged()
    {
        if (_fixedLoading)
            return;
        ShowFixedRefusal(null);
        FollowShapeName();
        ApplyFixedState();
        ShowStageLater();
        StoreFixedValues();
        RequestFixedRun();
    }

    // Stores the values of the set shown when one changes, as typed: one edit holds them with the offset, and the nails stay (a run
    // stores its own). A value the fields refuse is not stored, and its reason is shown.
    private void StoreFixedValues()
    {
        if (_editing is not SupportItem support || _setId is null || !_setOpen || !FixedSetIsEditable(ShownSet(), Session.IsReadOnly))
            return;
        if (FixedValuesProblem() is string problem)
        {
            ShowFixedRefusal(problem);
            return;
        }
        FixedSetDraft draft = DraftOf(support);
        _ = _stores.Run(() => StoreFixedValuesAsync(draft));
    }

    // Stores the values of a draft of the set, in the queue of the stores. A refusal shows its reason, and the fields keep their values.
    private async Task<bool> StoreFixedValuesAsync(FixedSetDraft draft)
    {
        SaveResult saved;
        try
        {
            saved = await Fixed.SaveFixedSetAsync(WithStoredName(draft), null, _lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the store was pending: nothing is shown.
            return false;
        }
        if (!saved.Succeeded)
            ShowFixedRefusal(saved.Message);
        return saved.Succeeded;
    }

    // + makes a set with the defaults and stores it at once, with its name and values and no nails. The page is busy until the set
    // is stored, so its fields cannot change a set that does not exist yet. Then the set is shown and its first run starts.
    private async Task CreateFixedSetAsync()
    {
        if (_editing is not SupportItem support)
            return;
        FixedSetDraft draft = DraftOf(support) with { Name = FixedSetNameFor(DescriptionNow(), _sets.Select(set => set.Name)) };
        SaveResult? created = null;
        SetFixedBusy(true);
        try
        {
            await _stores.Run(async () =>
            {
                created = await Fixed.SaveFixedSetAsync(draft, Array.Empty<Native.LoomoraNail>(), _lifetime.Token);
                return created.Succeeded;
            });
        }
        catch (OperationCanceledException)
        {
            // The page was left while the set was made: nothing is shown.
            return;
        }
        finally
        {
            SetFixedBusy(false);
        }
        if (created is not { Succeeded: true, Id: int id })
        {
            ShowFixedRefusal(created?.Message);
            return;
        }
        FixedSetBox.Text = draft.Name;
        ChooseFixedSet(id);
        SelectSetName();
        RequestFixedRun();
    }

    private void ShowFixedRefusal(string? text) => FixedRefusalText.Text = text ?? string.Empty;

    // ---- the handlers ----

    // The dropdown of the sets: the choice of a stored set shows it. New fixed nail set is the set being made, already shown.
    private void FixedSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_fixedLoading || FixedSetBox.SelectedItem is not ComboBoxItem { Tag: int id } || id == _setId)
            return;
        ShowFixedRefusal(null);
        ChooseFixedSet(id);
    }

    // + starts a new set with the defaults, which is stored at once (CreateFixedSetAsync).
    private void FixedAddSet_Click(object sender, RoutedEventArgs e)
    {
        ShowFixedRefusal(null);
        ChooseFixedSet(null);
        _ = CreateFixedSetAsync();
    }

    // A shape of the Nailing area dropdown: a new set takes the default box of the shape. CSV coordinates is disabled, so never chosen.
    private void FixedAreaBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_fixedLoading || FixedAreaBox.SelectedItem is not ComboBoxItem { Tag: string token } || token == ShapeCsv)
            return;
        _shape = token;
        _fixedLoading = true;
        try
        {
            FixedAreaShape.SetSpec(DefaultSpecOf(token));
        }
        finally
        {
            _fixedLoading = false;
        }
        FixedChanged();
    }

    private void FixedAreaShape_SpecChanged(object? sender, EventArgs e) => FixedChanged();

    private void FixedFillBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_fixedLoading || FixedFillBox.SelectedItem is not ComboBoxItem { Tag: string fill })
            return;
        _fill = fill;
        FixedGridSpacingBox.Visibility = Show(_fill == FillInterior);
        FixedChanged();
    }

    // The placement of the Interior fill: Delaunay or grid. A change starts a run of the set shown (FixedChanged).
    private void FixedPlacementBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_fixedLoading || FixedPlacementBox.SelectedItem is not ComboBoxItem { Tag: string method })
            return;
        _method = method;
        FixedChanged();
    }

    private void FixedNumber_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => FixedChanged();

    private void FixedOutlineBox_Click(object sender, RoutedEventArgs e) => FixedChanged();

    // A view option under the stage (Show fixed nail area, Show nails): the stage is drawn again. The set and its fields do not change.
    private void ViewOptionBox_Click(object sender, RoutedEventArgs e) => _ = ShowFixedStageAsync();

    // Enlarge nails: the stage draws each nail at least 5 px across. The set and its fields do not change.
    private void EnlargeNailsBox_Click(object sender, RoutedEventArgs e) => SupportStage.EnlargeNails = EnlargeNailsBox.IsChecked == true;

    // The name in the dropdown is stored when the dropdown loses focus or Enter is pressed (CommitFixedName).
    private void FixedSetBox_LostFocus(object sender, RoutedEventArgs e) => _ = CommitFixedName();

    private void FixedSetBox_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (FieldGate.IsCommitKey(e.Key))
            _ = CommitFixedName();
    }

    // Stores the name typed in the dropdown. A blank name falls back to the description, which is shown again. The name of a new set is
    // stored by its first run, so its commit starts one. A stored set is renamed when the name is not the one it has. The set and the
    // name are read now, as a store waits its turn in the queue (_stores), and the dropdown may show another set by then. The core
    // refuses a name another set uses, and that refusal is shown.
    private Task<bool> CommitFixedName()
    {
        if (_fixedLoading || !_setOpen)
            return Task.FromResult(true);
        if (string.IsNullOrWhiteSpace(FixedSetBox.Text))
            ShowDescriptionName();
        if (ShownSet() is not { } set)
        {
            RequestFixedRun();
            return Task.FromResult(true);
        }
        string name = FixedSetBox.Text;
        return name == set.Name ? Task.FromResult(true) : _stores.Run(() => RenameFixedAsync(set.Id, name));
    }

    // Takes the typed text of the number boxes of the set. A value that changes starts its run, as a commit of the box does.
    internal void FixedCommitTyped()
    {
        foreach (NumberBox box in new[] { FixedOffsetXBox, FixedOffsetYBox, FixedCountBox, FixedDiameterBox, FixedMinDistanceBox, FixedGridSpacingBox })
            FieldGate.TakeTypedText(box);
    }

    // A drag (of a nail, or inside the box of the nailing area) or a keyboard nudge of the stage moves the nailing area of an
    // editable set: its offset goes to the boxes. A set that a String uses is read only, and the stage of Shape has no nailing area.
    private void FixedStage_LayoutOffsetCommitted(object? sender, (double X, double Y) offset)
    {
        if (!_setOpen || !FixedSetIsEditable(ShownSet(), Session.IsReadOnly) || _tab != SupportTab.FixedNails)
            return;
        _fixedLoading = true;
        try
        {
            FixedOffsetXBox.Value = offset.X;
            FixedOffsetYBox.Value = offset.Y;
        }
        finally
        {
            _fixedLoading = false;
        }
        FixedChanged();
    }

    // A drag of a handle of the nailing area resizes it on the stage: its sizes and its position go to the fields, to 0.1 mm. A shape
    // with one size keeps its ratio on the stage, so its one size follows the scale (ShapeConfigPanel.SetSize).
    private void FixedStage_NailingAreaResized(object? sender, NailingAreaResize resize)
    {
        if (!_setOpen || !FixedSetIsEditable(ShownSet(), Session.IsReadOnly) || _tab != SupportTab.FixedNails)
            return;
        ShapeSpec spec = FixedAreaShape.Spec;
        _fixedLoading = true;
        try
        {
            FixedAreaShape.SetSize(Math.Round(spec.WidthMm * resize.ScaleX, 1), Math.Round(spec.HeightMm * resize.ScaleY, 1));
            FixedOffsetXBox.Value = Math.Round(resize.OffsetMm.X, 1);
            FixedOffsetYBox.Value = Math.Round(resize.OffsetMm.Y, 1);
        }
        finally
        {
            _fixedLoading = false;
        }
        FixedChanged();
    }

    // How the stage lets the pointer edit the nailing area: not at all on a set that is not editable, keeping the ratio of a shape
    // with one size (ShapeConfigPanel.UsesShorterSide), each edge on its own otherwise.
    internal static NailingAreaHandles AreaHandlesOf(bool editable, string shape) =>
        !editable ? NailingAreaHandles.None
        : ShapeConfigPanel.UsesShorterSide(shape) ? NailingAreaHandles.KeepRatio
        : NailingAreaHandles.Free;

    // Starts a run of the set shown with its values now, or makes the waiting run start again with the newest values (LatestRunner).
    private void RequestFixedRun() => _ = _fixedRun.RequestAsync();

    // Draws the stage of the set shown at the next StageIntervalMs tick, unless one is already waiting: the changes meanwhile share it.
    private void ShowStageLater()
    {
        if (_stageWaiting)
            return;
        _stageWaiting = true;
        if (_stageLater == null)
        {
            _stageLater = DispatcherQueue.CreateTimer();
            _stageLater.Interval = TimeSpan.FromMilliseconds(StageIntervalMs);
            _stageLater.IsRepeating = false;
            _stageLater.Tick += (sender, e) =>
            {
                _stageWaiting = false;
                _ = ShowFixedStageAsync();
            };
        }
        _stageLater.Start();
    }

    // One run of the set shown, with the values it has when it starts. A run that a newer change made stale is dropped, a refused
    // run shows its reason, and a successful run stores its nails (StoreRunAsync). LatestRunner calls it again for a newer request.
    private async Task RunFixedJobAsync(LatestRunner run)
    {
        if (_editing is not SupportItem support
            || !RunStarts(_setId != null, FixedSetIsEditable(ShownSet(), Session.IsReadOnly), FixedProblem()))
            return;
        FixedSetDraft draft = DraftOf(support);
        FillRunResult result;
        try
        {
            result = await Fixed.RunFixedFillAsync(draft, _runs.Token);
        }
        catch (OperationCanceledException)
        {
            // The run ended (its set removed or its project replaced) while it was pending: its result is dropped.
            return;
        }
        switch (ActionOf(run.Superseded, result.Succeeded))
        {
            case RunOutcomeAction.Refuse:
                ShowFixedRefusal(result.Report);
                break;
            case RunOutcomeAction.Store:
                await _stores.Run(() => StoreRunAsync(run, draft, result));
                break;
        }
    }

    // Stores the nails of a successful run, in the queue of the stores (_stores). A stored set keeps the name it holds when its turn
    // comes, unless the run carries the description of its values: that name follows the shape (FollowShapeName). A typed name is
    // stored on commit only, so a run never takes back a name committed meanwhile. A run that a newer change made stale stores
    // nothing. True when the set is stored.
    private async Task<bool> StoreRunAsync(LatestRunner run, FixedSetDraft draft, FillRunResult result)
    {
        if (run.Superseded)
            return false;
        FixedSetDraft current = WithStoredName(draft);
        SaveResult saved;
        try
        {
            saved = await Fixed.SaveFixedSetAsync(current, result.Nails, _runs.Token);
        }
        catch (OperationCanceledException)
        {
            // The run ended (its set removed or its project replaced) while the store was pending: nothing is shown.
            return false;
        }
        if (!saved.Succeeded)
        {
            ShowFixedRefusal(saved.Message);
            return false;
        }
        ShowRunStored(current, result.Report);
        return true;
    }

    // Shows a stored run. A new set takes its identifier, so the dropdown lists it and the stage reads its nails. When the set of the
    // run is still the set shown, its report is shown too. The fields are not read again: they hold what the person typed meanwhile.
    private void ShowRunStored(FixedSetDraft stored, string report)
    {
        int? id = stored.Id ?? Fixed.FixedSetsOf(stored.FrameId).FirstOrDefault(set => set.Name == stored.Name)?.Id;
        if (id is not int saved)
        {
            ShowFixedRefusal(NotListed);
            return;
        }
        if (_setId == stored.Id)
        {
            _setId = saved;
            ShowFixedRefusal(null);
            ShowFixedReport(report);
        }
        ReadFixedSets();
        ApplyFixedState();
    }

    // The draft of the set shown as its fields show it: a new set (no identifier) or a stored one. Internal for SupportsPageSelfTest.
    internal FixedSetDraft DraftOf(SupportItem support) => new FixedSetDraft(
        _setId, (int)support.Id, NameOfDraft(), FixedAreaShape.Spec, Number(FixedOffsetXBox), Number(FixedOffsetYBox), _fill,
        Number(FixedGridSpacingBox), Whole(FixedCountBox), Number(FixedDiameterBox), Number(FixedMinDistanceBox),
        FixedOutlineBox.IsChecked == true, _method);

    // The name a run carries: the text of the dropdown. A new set with a blank text takes the description.
    private string NameOfDraft() => _setId == null ? NameOrDescription(FixedSetBox.Text, DescriptionNow()) : FixedSetBox.Text;

    // The draft with the name the stored set holds, when the name is typed: a typed name is stored on commit only (CommitFixedName).
    // A name that is the description of the shape follows the shape, so it is stored with the values.
    private FixedSetDraft WithStoredName(FixedSetDraft draft) =>
        draft.Id is int id && draft.Name != draft.Shape.Description
            ? draft with { Name = Fixed.FixedSetsOf(draft.FrameId).FirstOrDefault(set => set.Id == id)?.Name ?? draft.Name }
            : draft;

    // Renames a stored set (a set that a String uses can change its name only). The core refuses an empty name and a name another set
    // uses. The dropdown shows the stored name after the rename. True when the name is stored.
    private async Task<bool> RenameFixedAsync(int id, string name)
    {
        SaveResult renamed;
        try
        {
            renamed = await Fixed.RenameFixedSetAsync(id, name, _lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the rename was pending: nothing is shown.
            return false;
        }
        if (renamed.Succeeded)
        {
            ReadFixedSets();
            ApplyFixedState();
        }
        ShowFixedRefusal(renamed.Succeeded ? null : renamed.Message);
        return renamed.Succeeded;
    }

    private async void FixedRemoveSet_Click(object sender, RoutedEventArgs e) => await DeleteFixedAsync();

    // Deletes the stored set (- beside the dropdown). The dependents dialog of the session lists the Strings and the results it
    // removes, and its Cancel deletes nothing. The first set left is then shown, or a new set when none is left.
    private async Task DeleteFixedAsync()
    {
        if (_setId is not int id || _working)
            return;
        // The run of the set ends before the set is removed, so that no nails are stored for a removed set.
        EndFixedRuns(FixedRunEnd.SetRemoved);
        SetFixedBusy(true);
        SaveResult deleted;
        try
        {
            deleted = await Fixed.DeleteFixedSetAsync(id, _lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the delete was pending: nothing is shown.
            return;
        }
        finally
        {
            SetFixedBusy(false);
        }
        ShowFixedRefusal(deleted.Succeeded ? null : deleted.Message);
        if (deleted.Succeeded)
            ChooseFixedSet(_setId);
        else
            RequestFixedRun(); // the run ended for a removal that did not happen: the nails are computed again
    }

    private void SetFixedBusy(bool busy)
    {
        _working = busy;
        ApplyFixedState();
    }

    // ---- the stage ----

    // Draws the support, the nailing area of the set and its nails, while Fixed nails is shown. A set that a String uses draws its
    // stored shape at its stored offset. An editable set draws the shape and the offset of its fields. A stored set draws its nails
    // read from the project, and a new set draws none until its first run stores it. The view options hide the nailing area and the
    // nails each on its own (ShowFixedAreaBox, ShowNailsBox).
    private async Task ShowFixedStageAsync()
    {
        int ticket = ++_stageTicket;
        if (_tab != SupportTab.FixedNails)
            return;
        if (_editing is not SupportItem support)
        {
            _drawnStage = null;
            SupportStage.SetLayoutShapes(NoOutline, Array.Empty<LayoutNailMm>(), null);
            SupportStage.SetLayoutNailingArea(null);
            return;
        }
        FixedSetSummary? stored = ShownSet();
        bool usedSet = !FixedSetIsEditable(stored, lightProject: false);
        // With no set shown, the stage draws the support alone.
        SupportOutlineMm? area = null;
        var nails = new List<LayoutNailMm>();
        (double X, double Y) offset = (0, 0);
        if (_setOpen && !usedSet)
        {
            area = NewSetArea();
            offset = (Number(FixedOffsetXBox), Number(FixedOffsetYBox));
        }
        else if (_setOpen)
        {
            ShapeSpec? spec = Fixed.ShapeOfFixedSet(stored!.Id);
            double[]? flat = spec == null ? null : SupportStore.Resolve(spec, null, out _);
            area = flat == null ? null : StagePointsOf(flat);
            offset = (stored.OffsetXmm, stored.OffsetYmm);
        }
        if (stored != null && ShowNailsBox.IsChecked == true)
            nails = await ReadNailsAsync((uint)stored.Id) ?? new List<LayoutNailMm>();
        if (ticket != _stageTicket || _tab != SupportTab.FixedNails)
            return;
        var key = new FixedStageKey(support.Id, support.Background, support.StoredOutline, usedSet || Session.IsReadOnly,
                                    AreaHandlesOf(_setOpen && !usedSet, FixedAreaShape.Shape), area?.Points.ToArray(), offset,
                                    FixedMinDistanceBox.Value, ShowFixedAreaBox.IsChecked == true, nails.ToArray());
        if (_drawnStage is { } drawn && drawn.SameAs(key))
            return;
        _drawnStage = key;
        SupportStage.BeginUpdate();
        try
        {
            SupportStage.Readout = StageReadout.LayoutOffset;
            SupportStage.ReadOnly = usedSet || Session.IsReadOnly;
            SupportStage.AreaHandles = AreaHandlesOf(_setOpen && !usedSet, FixedAreaShape.Shape);
            SupportStage.SetSupportColour(support.Background);
            SupportStage.SetLayoutShapes(StagePointsOf(support.StoredOutline), nails, support.Id);
            SupportStage.SetLayoutNailingArea(ShowFixedAreaBox.IsChecked == true ? area : null);
            SupportStage.LayoutMinDistanceMm = FixedMinDistanceBox.Value;
            SupportStage.LayoutOffsetMm = offset;
        }
        finally
        {
            SupportStage.EndUpdate();
        }
    }

    // The nailing area of an editable set, as its fields give it, outlined at the origin of the stage. Null while the shape fields
    // hold a value out of range.
    private SupportOutlineMm? NewSetArea()
    {
        if (FixedAreaShape.Problem != null)
            return null;
        double[]? flat = SupportStore.Resolve(FixedAreaShape.Spec, null, out _);
        return flat == null ? null : StagePointsOf(flat);
    }

    // The nails of a stored set, read from its file: X to the right and Y up in mm, the frame of the placement. Null when they
    // cannot be read.
    private async Task<List<LayoutNailMm>?> ReadNailsAsync(uint layout)
    {
        using NailSet? set = await new LayoutStore(Session).OpenNailsAsync(layout);
        return set == null ? null : NailListOf(set);
    }

    private static unsafe List<LayoutNailMm> NailListOf(NailSet set)
    {
        int count = set.Count;
        var list = new List<LayoutNailMm>(count);
        Native.LoomoraNail* items = set.Pointer;
        for (int i = 0; i < count; i++)
            list.Add(new LayoutNailMm((int)items[i].Id, items[i].X, items[i].Y, items[i].Diameter));
        return list;
    }

    // A flat list of x, y pairs of the core (y up, as the nails are) in the frame of the stage: the same frame, no flip.
    internal static SupportOutlineMm StagePointsOf(double[] flat) => new SupportOutlineMm(PointsOf(flat));

    // The points of a flat list of x, y pairs (mm). Empty for no list.
    private static List<(double X, double Y)> PointsOf(double[]? flat)
    {
        var points = new List<(double X, double Y)>();
        if (flat == null)
            return points;
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return points;
    }

    // ---- the rules and the names ----

    // The reason the grid spacing of the Interior fill breaks its rule, or null when it does not. On Grid the spacing is a whole multiple
    // of the minimum distance, so the grid is regular. On Delaunay it is at least the minimum distance. Both are compared in whole
    // micrometres, rounded from the millimetres. A non-positive value is left to the number checks.
    internal static string? GridSpacingReason(string fill, string method, double gridSpacingMm, double minDistanceMm)
    {
        if (fill != FillInterior || !double.IsFinite(gridSpacingMm) || !double.IsFinite(minDistanceMm))
            return null;
        double spacingUm = Math.Round(gridSpacingMm * 1000, MidpointRounding.AwayFromZero);
        double minUm = Math.Round(minDistanceMm * 1000, MidpointRounding.AwayFromZero);
        if (spacingUm <= 0 || minUm <= 0)
            return null;
        string minimum = (minUm / 1000).ToString("0.###", CultureInfo.InvariantCulture) + " mm";
        if (method == LayoutStore.MethodGrid)
            return spacingUm % minUm == 0 ? null : "The grid spacing must be a multiple of the minimum distance, " + minimum + ".";
        if (method == LayoutStore.MethodDelaunay)
            return spacingUm >= minUm ? null : "The grid spacing must be at least the minimum distance, " + minimum + ".";
        return null;
    }

    // Whether a run of the set shown starts: a set is shown, the set is editable (a set that a String uses is not), and no reason
    // refuses it (FixedProblem).
    internal static bool RunStarts(bool setShown, bool editable, string? problem) => setShown && editable && problem == null;

    // What a finished run does with its result: a newer change made it stale, so it is dropped whatever it holds. Otherwise a refused
    // run shows its reason and a successful one is stored.
    internal static RunOutcomeAction ActionOf(bool superseded, bool succeeded) =>
        superseded ? RunOutcomeAction.Drop : succeeded ? RunOutcomeAction.Store : RunOutcomeAction.Refuse;

    // Whether an event ends the fixed nail run in progress. Leaving the page does not: the run finishes and stores its nails.
    internal static bool CancelsFixedRun(FixedRunEnd end) => end != FixedRunEnd.PageLeft;

    // Ends the fixed nail runs and their stores when the event ends them (CancelsFixedRun). The next run gets a new token.
    private void EndFixedRuns(FixedRunEnd end)
    {
        if (!CancelsFixedRun(end))
            return;
        _runs.Cancel();
        _runs = new CancellationTokenSource();
    }

    // A set that a String uses is read only, and so is every set of a light project. A new set (null) and a stored set that no
    // String uses are editable otherwise.
    internal static bool FixedSetIsEditable(FixedSetSummary? set, bool lightProject) =>
        !lightProject && (set == null || set.UsedBy.Count == 0);

    // Whether the fields of the set shown are editable: a set that a String uses, a light project and a pending operation turn them off.
    internal static bool FixedFieldsEditable(FixedSetSummary? set, bool lightProject, bool working) =>
        FixedSetIsEditable(set, lightProject) && !working;

    // The note of a stored set that Strings use: it is read only, and it names those Strings. Empty for a set in no use.
    internal static string StoredSetNote(FixedSetSummary set)
    {
        if (set.UsedBy.Count == 0)
            return string.Empty;
        string users = set.UsedBy.Count == 1
            ? "the String " + JoinQuoted(set.UsedBy) + " uses it"
            : "the Strings " + JoinQuoted(set.UsedBy) + " use it";
        return "\"" + set.Name + "\" is read only: " + users + ".";
    }

    // "A", "A and B", "A, B and C", each name in quotes.
    private static string JoinQuoted(IReadOnlyList<string> names)
    {
        string[] quoted = names.Select(name => "\"" + name + "\"").ToArray();
        return quoted.Length switch
        {
            0 => string.Empty,
            1 => quoted[0],
            _ => string.Join(", ", quoted.Take(quoted.Length - 1)) + " and " + quoted[^1],
        };
    }

    // The name the dropdown shows after a change of the shape: the description follows the shape while the dropdown shows the description
    // it had (shownDescription). A typed name, or a stored name (shownDescription null), is kept.
    internal static string NameAfterShapeChange(string shown, string? shownDescription, string description) =>
        shown == shownDescription ? description : shown;

    // The name of a set when the dropdown is blank: the description. A typed name is kept.
    internal static string NameOrDescription(string typed, string description) =>
        string.IsNullOrWhiteSpace(typed) ? description : typed;

    // The name is typed in the dropdown of the sets while a set is shown, on a project that is not light (a light project is read only).
    // The name a new fixed nail set takes: its description, or the description with the lowest number from 2 that no set of the support
    // holds.
    internal static string FixedSetNameFor(string description, IEnumerable<string> usedNames)
    {
        var used = new HashSet<string>(usedNames, StringComparer.Ordinal);
        if (!used.Contains(description))
            return description;
        for (int number = 2; ; number++)
        {
            string name = description + " " + number.ToString(CultureInfo.InvariantCulture);
            if (!used.Contains(name))
                return name;
        }
    }

    internal static bool SetNameEditable(bool setShown, bool lightProject) => setShown && !lightProject;

    // The dropdown of the fixed nail sets is off while an operation is pending, and with no set to choose: no stored set and no new set open.
    internal static bool FixedSetBoxEnabled(bool working, bool supportHasSets, bool newSetOpen) => !working && (supportHasSets || newSetOpen);

    // The description of the nailing area as its fields give it now: the name of the shape and its size, as ShapeSpec.Description gives it.
    private string DescriptionNow() => FixedAreaShape.Spec.Description;

    // Shows the description as the name of the new set, and remembers it: the name follows the shape while the dropdown still shows it.
    private void ShowDescriptionName()
    {
        _shownDescription = DescriptionNow();
        FixedSetBox.Text = _shownDescription;
    }

    // A change of the shape moves the name to the new description, while the dropdown shows the description. A typed name
    // or a stored name is kept, and the description stops following the shape.
    private void FollowShapeName()
    {
        string shown = FixedSetBox.Text;
        string description = DescriptionNow();
        string next = NameAfterShapeChange(shown, _shownDescription, description);
        _shownDescription = shown == _shownDescription ? description : null;
        if (next != shown)
            FixedSetBox.Text = next;
    }

    // + gives the focus to the dropdown of the sets, with its whole name selected, so that the person sees that a name is expected.
    private void SelectSetName()
    {
        if (FindSetNameBox(FixedSetBox) is not { } box)
            return;
        box.Focus(FocusState.Programmatic);
        box.SelectAll();
    }

    // The text box that edits the dropdown (its template part EditableText), or null when the template has none.
    private static TextBox? FindSetNameBox(DependencyObject parent)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(parent, i);
            if (child is TextBox { Name: "EditableText" } box)
                return box;
            if (FindSetNameBox(child) is { } found)
                return found;
        }
        return null;
    }

    // The name of a fill in the Fill dropdown (its accessible name too). The interior fill is shown as Interior, the antonym of Outline.
    internal static string FillLabel(string fill) => fill switch
    {
        FillOutline => "Outline",
        FillInterior => "Interior",
        _ => fill,
    };

    // The check box Combine with outline and the placement are shown for the Interior fill only: they apply to the interior fill.
    internal static bool InteriorOptionsShown(string fill) => fill == FillInterior;

    // The view options under the stage (the nailing area and the nails) are shown on Fixed nails only: Shape draws the support alone.
    internal static bool ViewOptionsShown(SupportTab tab) => tab == SupportTab.FixedNails;

    // The name of an interior placement in its dropdown (and its accessible name): Delaunay or Grid.
    internal static string PlacementLabel(string method) => method switch
    {
        LayoutStore.MethodDelaunay => "Delaunay",
        LayoutStore.MethodGrid => "Grid",
        _ => method,
    };

    // The icon of a fill in the placement icons (PlacementIcons.Fill): Outline 0, Interior 3.
    internal static int IconIndexOf(string fill) => fill switch
    {
        FillOutline => 0,
        FillInterior => 3,
        _ => throw new ArgumentOutOfRangeException(nameof(fill), fill, "There is no icon for this fill."),
    };

    // The box a shape is drawn in, in mm: a circle and a square take one side, the other shapes the default width and height.
    internal static (double Width, double Height) ShapeBoxOf(string token) => token is "circle" or "square"
        ? (DefaultNailingAreaSizeMm, DefaultNailingAreaSizeMm)
        : (DefaultNailingAreaSizeMm, DefaultNailingAreaHeightMm);

    // The default parameters of a new set of a shape token: its box (ShapeBoxOf) and the default details of the support picker.
    internal static ShapeSpec DefaultSpecOf(string token)
    {
        (double width, double height) = ShapeBoxOf(token);
        return new ShapeSpec(ShapeNameOfToken(token), width, height, new ShapeDetails());
    }

    private static string ShapeNameOfToken(string token) =>
        FixedNailsSession.ShapeNameOf(token) ?? throw new ArgumentException($"\"{token}\" is not the token of a nailing area shape.", nameof(token));

    // ---- dropdown entries and thumbnails ----

    // The entry of a dropdown: its key, its accessible name, its content, and a disabled entry with its reason as help text.
    // A string content is the text that an editable dropdown shows in its box once the entry is chosen.
    private static ComboBoxItem EntryOf(object key, string name, object content, string? automationId, string? disabledReason)
    {
        var item = new ComboBoxItem { Tag = key, Content = content, IsEnabled = disabledReason == null };
        AutomationProperties.SetName(item, name);
        AutomationProperties.SetHelpText(item, disabledReason ?? string.Empty);
        if (automationId != null)
            AutomationProperties.SetAutomationId(item, automationId);
        return item;
    }

    // Selects the entry of a dropdown whose Tag is the key. Nothing is selected when no entry has it.
    private static void SelectEntry(ComboBox box, object? key) =>
        box.SelectedItem = box.Items.OfType<ComboBoxItem>().FirstOrDefault(item => Equals(item.Tag, key));

    // A thumbnail and a text in a dropdown entry. The thumbnail has the column of ThumbnailSize, so the text starts at the same x in
    // every entry.
    private static Grid RowOf(UIElement thumbnail, string text)
    {
        var row = new Grid { ColumnSpacing = 12 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(ThumbnailSize) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.Children.Add(thumbnail);
        var label = new TextBlock { Text = text, TextTrimming = TextTrimming.CharacterEllipsis, VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(label, 1);
        row.Children.Add(label);
        return row;
    }

    // The entry of a shape in the Nailing area dropdown: its outline thumbnail and its name. CSV coordinates is disabled with its reason.
    private static ComboBoxItem ShapeEntryOf(string token)
    {
        string label = token == ShapeCsv ? CsvLabel : ShapeNameOfToken(token);
        return EntryOf(token, label, RowOf(ShapeThumbnail(token), label), "supports.fixed-shape-" + token.Replace('_', '-'),
            token == ShapeCsv ? CsvReason : null);
    }

    // The outline of a shape in its thumbnail box, as the shape is drawn when it is chosen. CSV coordinates has a text instead.
    internal static UIElement ShapeThumbnail(string token)
    {
        if (token == ShapeCsv)
            return TextThumbnail("CSV");
        double[]? flat = SupportStore.Resolve(DefaultSpecOf(token), null, out _);
        return OutlineThumbnail(PointsOf(flat));
    }

    // An outline in a square of ThumbnailSize pixels, with its proportions and centred, drawn as the stage draws a nailing area:
    // the outline only, dashed, in the nailing area colour. An outline of fewer than three points is empty.
    private static UIElement OutlineThumbnail(IReadOnlyList<(double X, double Y)> points)
    {
        var canvas = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        if (points.Count < 3)
            return canvas;
        var polygon = new Polygon
        {
            Stroke = DrawingStyle.Brush(DrawingStyle.NailingAreaColor),
            StrokeThickness = ThumbnailStroke,
            StrokeDashArray = DrawingStyle.NailingAreaDashes(),
        };
        foreach (Point point in ShapeThumbnails.FitPoints(points, ThumbnailSize, ThumbnailMargin))
            polygon.Points.Add(point);
        canvas.Children.Add(polygon);
        return canvas;
    }

    // A square frame in the nailing area colour, with a text in it.
    private static UIElement TextThumbnail(string text) => new Border
    {
        Width = ThumbnailSize,
        Height = ThumbnailSize,
        BorderThickness = new Thickness(1),
        BorderBrush = DrawingStyle.Brush(DrawingStyle.NailingAreaColor),
        Child = new TextBlock
        {
            Text = text,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
        },
    };

    // The icon of a fill, centred on white in the thumbnail square: the support and its nails, no shape (FixedSetFill).
    private static UIElement FillIcon(int placement)
    {
        var icon = new Canvas { Width = FillIconSize, Height = FillIconSize, Background = new SolidColorBrush(Microsoft.UI.Colors.White) };
        PlacementIcons.FixedSetFill(icon, placement);
        var frame = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        Canvas.SetLeft(icon, (ThumbnailSize - FillIconSize) / 2);
        Canvas.SetTop(icon, (ThumbnailSize - FillIconSize) / 2);
        frame.Children.Add(icon);
        return frame;
    }

    // The whole number of a number box, clamped to the int range. The fields are checked by NumbersFilled before a run.
    private static int Whole(NumberBox box) => (int)Math.Round(Math.Clamp(box.Value, int.MinValue, int.MaxValue));
}
