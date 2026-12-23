// The Fixed nails sub-tab of the support editor (spec 014, contracts/ui.md section 2, spec FR-004 to FR-008, FR-043): the fixed
// nail sets of the support, in a dropdown with + and -. A set that a String uses is read only, with a note that names those
// Strings. A set takes a name, a nailing area shape, an offset, a fill (Outline or Grid) and its options. Generate runs the fill,
// then stores the set with its nails, and OK stores what changed. The sets and their storage come from FixedNailsSession, the
// Strings that block a support come from JobsEntry.NailSourcesOf. This file holds the page side only.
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
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// What OK stores for the set shown, against its values when it was shown: nothing, its name or its position alone (its nails stay),
// or its nails too, computed again, when its shape, its sizes, its fill or its options changed.
internal enum FixedSetChange
{
    None,
    NameOrPosition,
    Nails,
}

public sealed partial class SupportsPage
{
    // The fills of a fixed nail set, by their names in the core: the two fills of the nailing area.
    private const string FillOutline = "outline";
    private const string FillGrid = "grid";
    internal static readonly IReadOnlyList<string> FixedFills = new[] { FillOutline, FillGrid };

    // The range of the maximum number of nails of a fixed nail set, and its value for a new set.
    internal const int NailCountMin = 5;
    internal const int NailCountMax = 100000;
    internal const int NailCountDefault = 500;

    // The range as the fields show it in their help text.
    internal static string NailCountRange => string.Format(CultureInfo.InvariantCulture, "{0} to {1:N0}, default {2}",
        NailCountMin, NailCountMax, NailCountDefault);

    private const string ShapeRectangle = "rectangle";
    private const string ShapeCsv = "free";
    private const string CsvLabel = "CSV coordinates";
    private const string CsvReason = "Reading a CSV file is not available in this version.";
    private const string UsedSetReason = "A String uses this set, so it is read only.";
    private const string NewSetLabel = "New fixed nail set";
    // The key of the New fixed nail set entry of the dropdown of the sets (a stored set has its identifier as its key).
    private const string NewSetKey = "new";
    private const string NewSetName = "Fixed nail set";
    private const string NameMissing = "The name is missing.";
    private const string NumbersNeeded = "Type a number in every field of Fixed nails.";
    private const string SetSaved = "Fixed nail set saved.";
    private const double DefaultNailingAreaSizeMm = 200;
    private const double DefaultNailingAreaHeightMm = 150;
    private const double DefaultGridSpacingMm = 5;
    private const double DefaultDiameterMm = 1;
    private const double DefaultMinDistanceMm = 1;
    private const double ThumbnailSize = 40;
    private const double ThumbnailMargin = 2;
    // The line of a nailing area thumbnail (px).
    private const double ThumbnailStroke = 1.5;
    private const double FillIconSize = 36;

    private static readonly SupportOutlineMm NoOutline = new SupportOutlineMm(Array.Empty<(double X, double Y)>());

    // The Fixed nails service of the project, made on first use: it needs the XAML root of the window for its dialogs.
    private FixedNailsSession? _fixedNails;
    private FixedNailsSession Fixed => _fixedNails ??= new FixedNailsSession(Session, XamlRoot);

    // The fixed nail sets of the support being edited, as last read, and the Strings that block it (null when none does).
    private IReadOnlyList<FixedSetSummary> _sets = Array.Empty<FixedSetSummary>();
    private string? _blockReason;

    // Whether a set is shown (_setOpen), and which: null for a new one. No set is shown while the support has none and + was
    // not pressed: _setId is then null too (ChooseFixedSet, ShowNoFixedSet). The fill and the shape token of a new set.
    private bool _setOpen;
    private int? _setId;
    private string _fill = FillOutline;
    private string _shape = ShapeRectangle;

    // The set shown as its fields showed it when it was chosen (null before the editor shows a support): what OK measures a change
    // against.
    private FixedSetDraft? _fixedLoadedDraft;

    // The blocks of the fields of a set (Dimension and position, Nails): one open at a time, the first when a set is chosen.
    private Accordion? _fixedBlocks;

    // True while the Fixed nails controls are set from the state: their events then change nothing.
    private bool _fixedLoading;

    // The number of the last stage request (of either sub-tab): an answer that arrives after a newer one is dropped.
    private int _stageTicket;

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
        FixedCountBox.Minimum = NailCountMin;
        FixedCountBox.Maximum = NailCountMax;
        AutomationProperties.SetHelpText(FixedCountBox, NailCountRange);
        _fixedBlocks = new Accordion(FixedAreaBlock, FixedNailsBlock);
    }

    // The shape tokens of the Nailing area dropdown, in the order of the support picker (CSV coordinates last, disabled).
    internal static IReadOnlyList<string> NailingAreaKeys => FixedNailsSession.NailingAreaShapes;

    // The Fixed nails sub-tab opens on the support as saved (SaveShapeAsync). When the support cannot be saved, the editor stays on Shape.
    private async Task OpenFixedNailsAsync()
    {
        if (!await SaveShapeAsync("Opening Fixed nails") || _editing == null)
        {
            ShowTab(SupportTab.Shape);
            return;
        }
        ShowTab(SupportTab.FixedNails);
        RefreshFixedNails();
    }

    // Saves the support when it has changes, as the editor saves it when it is left. A support that cannot be saved keeps the editor
    // and its input, and the reason is shown under the operation (spec FR-004). A new support that is saved continues the first-run
    // flow when the editor closes (CloseEditorToList). True when the support is saved, or has no change to save.
    private async Task<bool> SaveShapeAsync(string operation)
    {
        if (!HasChanges())
            return true;
        bool adding = _editing == null;
        int countBefore = _supports.Count;
        string? fieldProblem = FieldProblem();
        string? refusal = EditorLeave.RefusalOf(true, fieldProblem, ReadOnly.Reason(Session) ?? (_working ? BusyReason : null));
        if (refusal != null)
        {
            ShowProblem(fieldProblem);
            Notice.Error(operation, refusal, "The project is unchanged.",
                         "Correct the value, or wait for the operation to end, then select the tab again.");
            return false;
        }
        uint? id = await SaveChangesAsync();
        if (id == null)
            return false;
        Reload();
        ReopenEditor(id.Value);
        if (adding && _editing != null)
            _firstRunCount = countBefore;
        return true;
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

    // Shows the chosen set, on its first block: a new set takes the defaults, a stored one shows its values.
    private void ChooseFixedSet(int? setId)
    {
        _setOpen = true;
        _setId = setId;
        _fixedBlocks?.OpenFirst();
        ReadFixedSets();
        FillFixedFields();
        ApplyFixedState();
        _ = ShowFixedStageAsync();
    }

    // Reads the sets again after a change of the session. The values typed in a new set are kept. A stored set, and a set
    // that is gone, show their values again.
    private void RefreshFixedNails()
    {
        int? previous = _setId;
        ReadFixedSets();
        if (previous != _setId || _setId != null)
            FillFixedFields();
        ApplyFixedState();
        _ = ShowFixedStageAsync();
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

    // Shows no set: the dropdown empty, no field, and + as the main action. OK then closes the editor and stores nothing.
    private void ShowNoFixedSet()
    {
        _setOpen = false;
        _setId = null;
        ReadFixedSets();
        _fixedLoadedDraft = null;
        ApplyFixedState();
        _ = ShowFixedStageAsync();
    }

    // Reads the sets of the support and the Strings that block it, and fills the dropdown: the sets, then New fixed nail set while
    // a new set is made. A set that is gone leaves the selection on the first set, or on no set when none is left.
    private void ReadFixedSets()
    {
        if (_editing is not SupportItem support || !Session.HasProject)
        {
            _sets = Array.Empty<FixedSetSummary>();
            _blockReason = null;
        }
        else
        {
            _sets = Fixed.FixedSetsOf((int)support.Id);
            _blockReason = GenerateBlockReason(JobsEntry.NailSourcesOf(Session), support.Id);
        }
        if (_setId != null && !_sets.Any(set => set.Id == _setId))
        {
            _setId = _sets.FirstOrDefault()?.Id;
            _setOpen = _setId != null;
        }
        _fixedLoading = true;
        try
        {
            FixedSetBox.Items.Clear();
            foreach (FixedSetSummary set in _sets)
                FixedSetBox.Items.Add(EntryOf(set.Id, set.Name, new TextBlock { Text = set.Name }, null, null));
            if (_setOpen && _setId == null)
                FixedSetBox.Items.Add(EntryOf(NewSetKey, NewSetLabel, new TextBlock { Text = NewSetLabel }, null, null));
            SelectEntry(FixedSetBox, !_setOpen ? null : _setId is int id ? id : NewSetKey);
        }
        finally
        {
            _fixedLoading = false;
        }
    }

    // Fills the fields from the chosen set. A stored set shows its name, its nailing area, its offset and its options, with its note
    // while a String uses it. Its fill is not stored, so it shows Outline. A new set takes the defaults and a free name. With no
    // set shown, the fields are hidden and keep their values.
    private void FillFixedFields()
    {
        if (!_setOpen)
        {
            _fixedLoadedDraft = null;
            return;
        }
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
        _fixedLoadedDraft = _editing is SupportItem support ? DraftOf(support) : null;
    }

    private void FillNewSetFields()
    {
        _fill = FillOutline;
        _shape = ShapeRectangle;
        FixedNameBox.Text = DefaultSetName(AllSetNames());
        SelectEntry(FixedAreaBox, _shape);
        FixedAreaShape.SetSpec(DefaultSpecOf(_shape));
        FixedOffsetXBox.Value = 0;
        FixedOffsetYBox.Value = 0;
        SelectEntry(FixedFillBox, _fill);
        FixedGridSpacingBox.Value = DefaultGridSpacingMm;
        FixedGridSpacingBox.Visibility = Show(_fill == FillGrid);
        FixedCountBox.Value = NailCountDefault;
        FixedDiameterBox.Value = DefaultDiameterMm;
        FixedMinDistanceBox.Value = DefaultMinDistanceMm;
        FixedNoteText.Text = string.Empty;
    }

    private void FillStoredSetFields(FixedSetSummary stored, ShapeSpec? spec)
    {
        string? token = spec == null ? null : FixedNailsSession.TokenOfShape(spec.Shape);
        (double diameter, double minDistance, int maxNails) = Fixed.OptionsOfFixedSet(stored.Id);
        _fill = FillOutline;
        _shape = token ?? ShapeRectangle;
        FixedNameBox.Text = stored.Name;
        SelectEntry(FixedAreaBox, token);
        FixedAreaShape.SetSpec(spec ?? DefaultSpecOf(_shape));
        FixedOffsetXBox.Value = stored.OffsetXmm;
        FixedOffsetYBox.Value = stored.OffsetYmm;
        SelectEntry(FixedFillBox, _fill);
        FixedGridSpacingBox.Value = DefaultGridSpacingMm;
        FixedGridSpacingBox.Visibility = Show(false);
        FixedCountBox.Value = maxNails > 0 ? maxNails : NailCountDefault;
        FixedDiameterBox.Value = diameter;
        FixedMinDistanceBox.Value = minDistance;
        FixedNoteText.Text = StoredSetNote(stored);
    }

    // The stored set shown, or null for a new set.
    private FixedSetSummary? ShownSet() => _sets.FirstOrDefault(set => set.Id == _setId);

    // The names of the sets of every support: a fixed nail set name is unique in the project.
    private IEnumerable<string> AllSetNames() =>
        _supports.SelectMany(support => Fixed.FixedSetsOf((int)support.Id)).Select(set => set.Name);

    // The enabled state of the Fixed nails controls. A set that a String uses is read only, a light project is read only, and a
    // pending operation turns the controls off. A new set and a stored set in no use are editable: Generate computes their nails,
    // and shows why it is off in FixedGenerateReason. With no set shown, only the dropdown, + (the main action) and OK are shown.
    private void ApplyFixedState()
    {
        FixedSetSummary? set = ShownSet();
        bool stored = set != null;
        bool light = Session.IsReadOnly;
        bool usedSet = !FixedSetIsEditable(set, lightProject: false);
        bool editable = FixedSetIsEditable(set, light) && !_working;
        string? problem = usedSet ? null : GenerateProblem();
        string offReason = FieldsOffReason(usedSet) ?? string.Empty;
        FixedNameBox.IsEnabled = !light && !_working;
        SetFieldEnabled(FixedAreaBox, editable, offReason);
        SetFieldEnabled(FixedAreaShape, editable, offReason);
        SetFieldEnabled(FixedOffsetXBox, editable, offReason);
        SetFieldEnabled(FixedOffsetYBox, editable, offReason);
        SetFieldEnabled(FixedFillBox, editable, offReason);
        SetFieldEnabled(FixedGridSpacingBox, editable, offReason);
        SetFieldEnabled(FixedCountBox, editable, offReason, NailCountRange);
        SetFieldEnabled(FixedDiameterBox, editable, offReason);
        SetFieldEnabled(FixedMinDistanceBox, editable, offReason);
        ShowFixedActions(generateShown: _setOpen && !usedSet);
        FixedFillBox.Visibility = Show(!usedSet);
        FixedNameBox.Visibility = Show(_setOpen);
        FixedAreaBlock.Visibility = Show(_setOpen);
        FixedNailsBlock.Visibility = Show(_setOpen && !usedSet);
        FixedNoteText.Visibility = Show(usedSet);
        bool canGenerate = _setOpen && !usedSet && problem == null && _editing != null;
        FixedGenerateButton.IsEnabled = canGenerate;
        AutomationProperties.SetHelpText(FixedGenerateButton, problem ?? string.Empty);
        FixedGenerateReason.Text = problem ?? string.Empty;
        FixedOkButton.IsEnabled = !_working;
        // The dropdown is enabled while it lists a set: a stored one, or the new set being made. + starts a new set from a stored one or
        // from no set (a new set is already open otherwise), and - deletes the stored set shown. With no set shown, + is the main
        // action of the rail, in the accent colour in place of OK.
        FixedSetBox.IsEnabled = FixedSetBox.Items.Count > 0 && !_working;
        FixedAddSetButton.IsEnabled = (stored || !_setOpen) && !light && !_working;
        FixedRemoveSetButton.IsEnabled = stored && !light && !_working;
        SetAccent(FixedAddSetButton, !_setOpen);
        SetAccent(FixedOkButton, _setOpen);
    }

    // Gives a button the accent style of the main action of its view, or the default style.
    private static void SetAccent(Button button, bool accent) =>
        button.Style = accent ? (Style)Application.Current.Resources["AccentButtonStyle"] : null;

    // Shows Generate, its reason and its report with OK beside it, each button in one half of the row, or hides them, and OK then
    // takes the whole row.
    private void ShowFixedActions(bool generateShown)
    {
        FixedGenerateReason.Visibility = Show(generateShown);
        FixedGenerateButton.Visibility = Show(generateShown);
        FixedReportText.Visibility = Show(generateShown);
        Grid.SetColumn(FixedOkButton, generateShown ? 1 : 0);
        Grid.SetColumnSpan(FixedOkButton, generateShown ? 1 : 2);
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

    // The reason Generate is off, or null when it can run: a light project, a pending operation, a support that Strings block, a
    // missing name, a nailing area out of range, or a number that is not filled in.
    private string? GenerateProblem()
    {
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (_working)
            return BusyReason;
        if (_blockReason != null)
            return _blockReason;
        if (string.IsNullOrWhiteSpace(FixedNameBox.Text))
            return NameMissing;
        if (FixedAreaShape.Problem is string shapeProblem)
            return shapeProblem;
        return NumbersFilled() ? null : NumbersNeeded;
    }

    // Whether every number of the new set holds a number. The grid spacing counts only for the Grid fill.
    private bool NumbersFilled() =>
        new[] { FixedOffsetXBox.Value, FixedOffsetYBox.Value, FixedCountBox.Value, FixedDiameterBox.Value, FixedMinDistanceBox.Value }
            .All(value => !double.IsNaN(value))
        && (_fill != FillGrid || !double.IsNaN(FixedGridSpacingBox.Value));

    // A change of a field of a new set: the report of the last run no longer matches, and the stage and the controls follow.
    private void FixedChanged()
    {
        if (_fixedLoading)
            return;
        ShowFixedRefusal(null);
        FixedReportText.Text = string.Empty;
        ApplyFixedState();
        _ = ShowFixedStageAsync();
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

    // + starts a new set with the defaults.
    private void FixedAddSet_Click(object sender, RoutedEventArgs e)
    {
        ShowFixedRefusal(null);
        ChooseFixedSet(null);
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
        FixedGridSpacingBox.Visibility = Show(_fill == FillGrid);
        FixedChanged();
    }

    private void FixedNumber_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => FixedChanged();

    // The name is typed: it changes no stage, only the state of Generate.
    private void FixedNameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (!_fixedLoading)
            ApplyFixedState();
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

    private async void FixedGenerate_Click(object sender, RoutedEventArgs e) => await GenerateFixedAsync();

    // Runs the fill of the set shown, then stores the set with its nails (spec FR-007): a new set is added, a stored set in no use
    // takes its new values and nails. A run that fails stores nothing, and its report is shown. The stored set is then shown. True
    // when the set is stored.
    private async Task<bool> GenerateFixedAsync()
    {
        if (!_setOpen || _editing is not SupportItem support || !FixedSetIsEditable(ShownSet(), Session.IsReadOnly))
            return false;
        if (GenerateProblem() is string problem)
        {
            ShowFixedRefusal(problem);
            return false;
        }
        FixedSetDraft draft = DraftOf(support);
        string report = string.Empty;
        int? savedId = null;
        SetFixedBusy(true);
        try
        {
            FillRunResult run = await Fixed.RunFixedFillAsync(draft, _lifetime.Token);
            if (!run.Succeeded)
            {
                ShowFixedRefusal(run.Report);
                return false;
            }
            SaveResult saved = await Fixed.SaveFixedSetAsync(draft, run.Nails, _lifetime.Token);
            if (!saved.Succeeded)
            {
                ShowFixedRefusal(saved.Message);
                return false;
            }
            report = run.Report;
            savedId = draft.Id ?? Fixed.FixedSetsOf((int)support.Id).FirstOrDefault(set => set.Name == draft.Name)?.Id;
        }
        catch (OperationCanceledException)
        {
            // The page was left while the run was pending: its result is dropped.
            return false;
        }
        finally
        {
            SetFixedBusy(false);
        }
        if (savedId == null)
        {
            ShowFixedRefusal("The fixed nail set was saved, but the list of fixed nail sets does not show it.");
            return false;
        }
        ChooseFixedSet(savedId);
        FixedReportText.Text = report;
        ShowFixedRefusal(SetSaved);
        return true;
    }

    // The draft of the set shown as its fields show it: a new set (no identifier) or a stored one.
    private FixedSetDraft DraftOf(SupportItem support) => new FixedSetDraft(
        _setId, (int)support.Id, FixedNameBox.Text, FixedAreaShape.Spec, Number(FixedOffsetXBox), Number(FixedOffsetYBox), _fill,
        Number(FixedGridSpacingBox), Whole(FixedCountBox), Number(FixedDiameterBox), Number(FixedMinDistanceBox));

    // What changed in a set between `loaded` and `current`: the nails are computed again when anything but the name and the position
    // changed.
    internal static FixedSetChange ChangeOf(FixedSetDraft loaded, FixedSetDraft current)
    {
        if (loaded == current)
            return FixedSetChange.None;
        static FixedSetDraft Placement(FixedSetDraft draft) => draft with { Name = string.Empty, OffsetXmm = 0, OffsetYmm = 0 };
        return Placement(loaded) == Placement(current) ? FixedSetChange.NameOrPosition : FixedSetChange.Nails;
    }

    private async void FixedOk_Click(object sender, RoutedEventArgs e) => await OkFixedAsync();

    // OK stores what changed in the set shown, then returns to the supports (CloseEditorToList). A set that a String uses can change
    // its name only. A new set that was not touched is not created. A refused change keeps the editor open, with its reason.
    private async Task OkFixedAsync()
    {
        if (_working || _editing is not SupportItem support)
            return;
        FixedSetChange change = _fixedLoadedDraft == null ? FixedSetChange.None : ChangeOf(_fixedLoadedDraft, DraftOf(support));
        bool stored = change switch
        {
            FixedSetChange.None => true,
            _ when _setId != null && !FixedSetIsEditable(ShownSet(), lightProject: false) => await RenameFixedAsync(),
            FixedSetChange.Nails => await GenerateFixedAsync(),
            _ when _setId == null => await GenerateFixedAsync(),
            _ => await SaveFixedPlacementAsync(support),
        };
        if (stored)
            CloseEditorToList();
    }

    // Stores the name and the position of the stored set shown, with the nails it holds. True when they are stored.
    private async Task<bool> SaveFixedPlacementAsync(SupportItem support)
    {
        SetFixedBusy(true);
        SaveResult saved;
        try
        {
            saved = await Fixed.SaveFixedSetAsync(DraftOf(support), Array.Empty<Native.LoomoraNail>(), _lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the save was pending: nothing is shown.
            return false;
        }
        finally
        {
            SetFixedBusy(false);
        }
        ShowFixedRefusal(saved.Succeeded ? null : saved.Message);
        return saved.Succeeded;
    }

    // Renames the stored set to the name of the Name box. The core refuses an empty name and a name another set uses. True when the
    // name is stored.
    private async Task<bool> RenameFixedAsync()
    {
        if (_setId is not int id || _working)
            return false;
        SetFixedBusy(true);
        SaveResult renamed;
        try
        {
            renamed = await Fixed.RenameFixedSetAsync(id, FixedNameBox.Text, _lifetime.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was left while the rename was pending: nothing is shown.
            return false;
        }
        finally
        {
            SetFixedBusy(false);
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
    }

    private void SetFixedBusy(bool busy)
    {
        _working = busy;
        ApplyFixedState();
    }

    // ---- the stage ----

    // Draws the support, the nailing area of the set and its nails, while Fixed nails is shown. A set that a String uses draws its
    // stored shape at its stored offset. An editable set draws the shape and the offset of its fields. A stored set draws its nails
    // read from the project, and a new set draws none until Generate stores it.
    private async Task ShowFixedStageAsync()
    {
        int ticket = ++_stageTicket;
        if (_tab != SupportTab.FixedNails)
            return;
        if (_editing is not SupportItem support)
        {
            SupportStage.SetLayoutShapes(NoOutline, Array.Empty<LayoutNailMm>());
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
        if (stored != null)
            nails = await ReadNailsAsync((uint)stored.Id) ?? new List<LayoutNailMm>();
        if (ticket != _stageTicket || _tab != SupportTab.FixedNails)
            return;
        SupportStage.Readout = StageReadout.LayoutOffset;
        SupportStage.ReadOnly = usedSet || Session.IsReadOnly;
        SupportStage.AreaHandles = AreaHandlesOf(_setOpen && !usedSet, FixedAreaShape.Shape);
        SupportStage.SetSupportColour(support.Background);
        SupportStage.SetLayoutShapes(StagePointsOf(support.StoredOutline), nails);
        SupportStage.SetLayoutNailingArea(area);
        SupportStage.LayoutOffsetMm = offset;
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

    // A flat list of x, y pairs of the core (y down) in the frame of the stage (y up), as the nails are.
    internal static SupportOutlineMm StagePointsOf(double[] flat)
    {
        var points = PointsOf(flat).Select(point => (point.X, -point.Y)).ToList();
        return new SupportOutlineMm(points);
    }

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

    // The reason Generate is off for a support: the Strings that use it with an image that has anchored nails (spec FR-007). Null
    // when no String blocks it.
    internal static string? GenerateBlockReason(NailSources sources, uint supportId)
    {
        if (!sources.Frames.TryGetValue(supportId, out FrameSource? source) || source.BlockedBy.Count == 0)
            return null;
        string names = JoinQuoted(source.BlockedBy.Select(blocked => blocked.Name).ToList());
        string usage = source.BlockedBy.Count == 1 ? "the String " + names + " uses" : "the Strings " + names + " use";
        return "Generate is off: " + usage + " this support with an image that has anchored nails.";
    }

    // A set that a String uses is read only, and so is every set of a light project. A new set (null) and a stored set that no
    // String uses are editable otherwise.
    internal static bool FixedSetIsEditable(FixedSetSummary? set, bool lightProject) =>
        !lightProject && (set == null || set.UsedBy.Count == 0);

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

    // The name of a new fixed nail set: the first "Fixed nail set <n>" that none of the taken names has.
    internal static string DefaultSetName(IEnumerable<string> taken)
    {
        var names = new HashSet<string>(taken);
        int number = 1;
        while (names.Contains(NewSetName + " " + number.ToString(CultureInfo.InvariantCulture)))
            number++;
        return NewSetName + " " + number.ToString(CultureInfo.InvariantCulture);
    }

    // The fill of a stored or a new set in the Fill dropdown and in the run.
    private static string FillLabel(string fill) => fill switch
    {
        FillOutline => "Outline",
        FillGrid => "Grid",
        _ => fill,
    };

    // The icon of a fill in the placement icons (PlacementIcons.Fill): Outline 0, Grid 3.
    internal static int IconIndexOf(string fill) => fill switch
    {
        FillOutline => 0,
        FillGrid => 3,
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
    private static ComboBoxItem EntryOf(object key, string name, UIElement content, string? automationId, string? disabledReason)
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

    // The icon of a fill, centred in the thumbnail square, as PlacementIcons draws it on white.
    private static UIElement FillIcon(int placement)
    {
        var icon = new Canvas { Width = FillIconSize, Height = FillIconSize, Background = new SolidColorBrush(Microsoft.UI.Colors.White) };
        PlacementIcons.Fill(icon, placement);
        var frame = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        Canvas.SetLeft(icon, (ThumbnailSize - FillIconSize) / 2);
        Canvas.SetTop(icon, (ThumbnailSize - FillIconSize) / 2);
        frame.Children.Add(icon);
        return frame;
    }

    // The whole number of a number box, clamped to the int range. The fields are checked by NumbersFilled before a run.
    private static int Whole(NumberBox box) => (int)Math.Round(Math.Clamp(box.Value, int.MinValue, int.MaxValue));
}
