using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// One row of the list of spools: a spool of the project (SpoolItems) and what the list shows of it. `blocked` is why the
// menu of the row cannot open (a light project), or null.
internal sealed class SpoolItem
{
    public SpoolItem(SpoolRecord record, string? blocked = null)
    {
        Record = record;
        Blocked = blocked;
    }

    public SpoolRecord Record { get; }

    public uint Id => Record.Id;

    public string Name => Record.Name;

    private string? Blocked { get; }

    public bool CanEdit => Blocked == null;

    public string ActionsName => "Edit or delete " + Name;

    public string ActionsHelp => Blocked ?? "Edits or deletes this spool.";

    // The "..." button of the row: the identifier of the spool is in its id.
    public string ActionsId => "spools.spool" + Id.ToString(CultureInfo.InvariantCulture) + "-actions-button";

    // The accessible name of the row (the name the list items peer reports): the text name of the colour.
    public override string ToString() => Record.Name;

    // The string of the spool in its real colour (grey when the colour cannot be read).
    public Brush Fill
    {
        get
        {
            try
            {
                return Swatch.Of(Record.Colour);
            }
            catch (Exception ex) when (ex is FormatException || ex is OverflowException || ex is ArgumentException)
            {
                return Swatch.Of("#808080");
            }
        }
    }

    public string Summary
    {
        get
        {
            string diameter = Record.DiameterMm.ToString("0.0##", CultureInfo.InvariantCulture) + " mm";
            string length = Record.AvailableLengthMm.HasValue
                ? (Record.AvailableLengthMm.Value / SpoolItems.MillimetresPerMetre).ToString("0.###", CultureInfo.InvariantCulture) + " m"
                : "no length set";
            return Record.Colour + ", " + diameter + ", " + length;
        }
    }
}

// The Spools page on the open project: the list is the spools of the project (read from the session), every
// change goes through the session (add, replace, remove, set_order) and, for a change or a removal that
// results depend on, through its dependents confirmation. A click on a row and the Edit item of its "…" menu open the
// editor. Delete is an item of the menu only.
public sealed partial class SpoolsPage : Page, IEditorTab, ISubWindowTab
{
    // The sub-window names of the page header: the editor of a new spool is Add spool, the editor of a spool of the list is Edit.
    private const string AddLabel = "Add spool";
    private const string EditLabel = "Edit";

    // A project holds at most this many spools (the requirements, section 7.1).
    private const int MaxSpools = 12;

    // The ids of the row menu, created in code (tests/ui/automation-ids.md, Spools).
    private const string EditMenuId = "spools.edit-menu-item";
    private const string DeleteMenuId = "spools.delete-menu-item";
    private const string ColourHelp = "Opens the colour picker. The spool takes the colour you confirm.";
    private const string LengthHelp = "The weaving stops when this length is used up.";
    private const string BusyReason = "Another operation is in progress.";

    private static ProjectSession Session => ProjectState.Session;

    // The spools of the project, in display order.
    private readonly ObservableCollection<SpoolItem> _items = new ObservableCollection<SpoolItem>();
    private string _itemsKey = string.Empty;
    private string? _itemsReadOnly;

    // The spool being edited (its identifier), or null for a new one.
    private uint? _editingId;

    // The colour of the editor, as "#RRGGBB", and whether the person chose it (else the spool keeps its own).
    private string _hex = SpoolItems.NewColour;
    private bool _colourChanged;

    // The diameter and the length the editor showed when it opened: a value left as it was is not written back.
    private double _loadedDiameter;
    private double _loadedLength;

    private bool _working;

    // The number fields of the page and their rules (FieldRules): a value out of range is flagged and not taken.
    private readonly FieldGate _gate = new FieldGate();

    public SpoolsPage()
    {
        InitializeComponent();
        // The decimal spin step of the diameter (SpinStep). Each corrected value goes through the field check.
        SpinStep.Attach(DiameterBox, 0.1m, (sender, args) => _gate.Check());
        // The images of the introduction of the list (ExplodedView).
        SpoolsIntroImage.Source = ExplodedView.Source(ExplodedView.SpoolFile);
        SpoolsIntroPlainImage.Source = ExplodedView.Source(ExplodedView.PlainFile);
        RegisterFields();
        Notice.WireAll(this);
        SpoolList.ItemsSource = _items;
        Loaded += SpoolsPage_Loaded;
        Unloaded += SpoolsPage_Unloaded;
        ShowList();
        RefreshAll();
    }

    // True between Loaded and Unloaded. The page listens to the project only then: a page that is not shown is not refreshed.
    internal bool IsListeningToProject { get; private set; }

    internal void SpoolsPage_Loaded(object sender, RoutedEventArgs e)
    {
        ProjectState.Changed -= ProjectState_Changed;
        ProjectState.Changed += ProjectState_Changed;
        IsListeningToProject = true;
    }

    // Stops the listener at once, so a change of the project after the page is left does not refresh it.
    internal void SpoolsPage_Unloaded(object sender, RoutedEventArgs e)
    {
        ProjectState.Changed -= ProjectState_Changed;
        IsListeningToProject = false;
    }

    // Each time the tab is opened, the highlighted layer of the introduction image blinks.
    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        ExplodedView.Blink(SpoolsIntroImage, SpoolsIntroPlainImage);
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => RefreshAll();

    // ---- the row menu ----

    private void SpoolActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: SpoolItem spool } anchor)
            ShowMenu(anchor, spool);
    }

    // A press on the "..." button is not a click on its row (the row would open the editor too).
    private void SpoolActions_Tapped(object sender, TappedRoutedEventArgs e) => e.Handled = true;

    // A row opens its editor when its spool can be edited, and while no other operation runs: the same condition as its menu.
    private bool CanOpen(SpoolItem spool) => spool.CanEdit && !_working;

    // A click on a row opens its editor, as its Edit… item does (OpenEditor).
    private void SpoolList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SpoolItem spool && CanOpen(spool))
            OpenEditor(spool);
    }

    // Opens the menu of a row: Edit… and Delete. Nothing is shown while the row's button is disabled (a light project) or
    // while another operation runs.
    private void ShowMenu(FrameworkElement anchor, SpoolItem spool)
    {
        if (!CanOpen(spool))
            return;
        var edit = new MenuFlyoutItem { Text = "Edit…" };
        AutomationProperties.SetAutomationId(edit, EditMenuId);
        AutomationProperties.SetName(edit, "Edit");
        edit.Click += (sender, args) => OpenEditor(spool);
        var delete = new MenuFlyoutItem { Text = "Delete" };
        AutomationProperties.SetAutomationId(delete, DeleteMenuId);
        AutomationProperties.SetName(delete, "Delete");
        delete.Click += async (sender, args) => await DeleteSpoolAsync(spool);

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(edit);
        flyout.Items.Add(delete);
        flyout.ShowAt(anchor);
    }

    private void AddSpool_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    // ---- showing the project ----

    // Shows the spools of the open project, and the state of the controls.
    private void RefreshAll()
    {
        IReadOnlyList<SpoolRecord> records = SpoolItems.Read(Session);
        string key = string.Join("\n", records.Select(record => record.Raw.ToJsonString()));
        string? readOnly = ReadOnly.Reason(Session);
        if (key != _itemsKey || readOnly != _itemsReadOnly)
        {
            _itemsKey = key;
            _itemsReadOnly = readOnly;
            _items.Clear();
            foreach (SpoolRecord record in records)
                _items.Add(new SpoolItem(record, readOnly));
        }
        if (_editingId.HasValue && _items.All(item => item.Id != _editingId.Value))
            ShowList(); // the spool is gone (another project was opened or it was removed)

        UpdateButtons();
        UpdateEditorControls();
    }

    // The Add spool button: disabled with the reason for a light project and by the limit of 12.
    private void UpdateButtons()
    {
        bool full = _items.Count >= MaxSpools;
        string addHelp = full ? "A project holds at most " + MaxSpools + " spools." : string.Empty;
        ReadOnly.Apply(AddSpoolButton, Session, addHelp, !full);
    }

    // The controls of the editor of one spool: disabled with the reason for a light project.
    private void UpdateEditorControls()
    {
        ReadOnly.Apply(NameBox, Session);
        ReadOnly.Apply(ColourButton, Session, ColourHelp);
        ReadOnly.Apply(DiameterBox, Session);
        ReadOnly.Apply(LengthBox, Session, LengthHelp);
        ReadOnly.Apply(SaveButton, Session);
    }

    // ---- the editor of one spool ----

    // Fills the editor with the spool, or with a new spool that takes the New... values of SpoolItems. A new spool has no
    // title, and its save button is the "+" button named Add spool.
    private void OpenEditor(SpoolItem? spool)
    {
        _editingId = spool?.Id;
        EditorTitle.Text = spool?.Name ?? string.Empty;
        NameBox.Text = spool?.Name ?? SpoolItems.NewName;
        SetColour(spool?.Record.Colour ?? SpoolItems.NewColour);
        _colourChanged = false;
        DiameterBox.Value = spool != null && spool.Record.DiameterMm > 0 ? spool.Record.DiameterMm : SpoolItems.NewDiameterMm;
        LengthBox.Value = spool?.Record.AvailableLengthMm is double millimetres
            ? millimetres / SpoolItems.MillimetresPerMetre
            : SpoolItems.NewLengthMetres;
        _loadedDiameter = DiameterBox.Value;
        _loadedLength = LengthBox.Value;
        bool adding = spool == null;
        AutomationProperties.SetName(SaveButton, adding ? "Add spool" : "Save spool");
        ToolTipService.SetToolTip(SaveButton, adding ? "Add spool" : null);
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar fixed under the title.
    public void ShowList()
    {
        _editingId = null;
        EditorBar.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
        ShellWindow.Current?.RefreshHeader();
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
    }

    // ---- the sub-window of the page header (ISubWindowTab, Navigation.cs) ----

    // The editor of a new spool is Add spool, the editor of a spool of the list is Edit.
    public string? SubWindowName =>
        EditorBar.Visibility != Visibility.Visible ? null : _editingId == null ? AddLabel : EditLabel;

    // The title returns to the list as a click on the tab does (EditorLeave.ReturnToListAsync): the spool is saved or added first,
    // and a refused spool keeps the editor open with its reason.
    public Task ReturnToMainAsync() => EditorLeave.ReturnToListAsync(this);

    // Shows the colour in the button.
    private void SetColour(string hex)
    {
        _hex = hex;
        try
        {
            ColourSwatch.Background = Swatch.Of(hex);
        }
        catch (Exception ex) when (ex is FormatException || ex is OverflowException || ex is ArgumentException)
        {
            ColourSwatch.Background = Swatch.Of("#808080");
        }
        ColourHex.Text = hex;
    }

    // Opens the colour picker. The colour the person confirms becomes the colour of the spool.
    private async void Colour_Click(object sender, RoutedEventArgs e)
    {
        string? hex = await ColourDialog.PickAsync(XamlRoot, _hex);
        if (hex == null)
            return;
        SetColour(hex);
        _colourChanged = true;
    }

    // The number fields of a spool and their rules (FieldRules).
    private void RegisterFields()
    {
        _gate.Add(DiameterBox, DiameterFrame, FieldRules.SpoolDiameter.Problem);
        _gate.Add(LengthBox, LengthFrame, FieldRules.SpoolLength.Problem);
    }

    private async void SaveSpool_Click(object sender, RoutedEventArgs e)
    {
        if (_working)
            return;
        _working = true;
        try
        {
            if (await SaveEditorAsync() != null)
                ShowList();
        }
        finally
        {
            _working = false;
        }
    }

    // Saves the editor into the project: a new spool is added, an existing one is replaced by the same spool with the name and
    // the values the person changed. A change that results depend on asks first. The name is the text name of the colour: it is
    // required and kept as typed. Returns the identifier of the spool the editor shows after the call, or null when the spool is
    // not saved: the reason is shown then, and the editor keeps its input.
    private async Task<uint?> SaveEditorAsync()
    {
        if (InputProblem() is string problem)
        {
            Notice.Error("Save the spool", problem, "The spool was not saved.", "Correct the field, then save the spool again.");
            return null;
        }
        string name = NameBox.Text;
        if (_editingId is uint id)
            return await SaveChangedAsync(id, name);
        return await SaveNewAsync(name);
    }

    // The reason the editor cannot be saved as it is: no name, or a number field out of range (FieldRules). Null when it can.
    private string? InputProblem() => string.IsNullOrWhiteSpace(NameBox.Text) ? "The spool has no name" : _gate.Check();

    private async Task<uint?> SaveNewAsync(string name)
    {
        double diameter = double.IsNaN(DiameterBox.Value) ? SpoolItems.NewDiameterMm : DiameterBox.Value;
        double length = double.IsNaN(LengthBox.Value) ? SpoolItems.NewLengthMetres : LengthBox.Value;
        (SessionResult result, uint id) = await AddAsync(name, _hex, diameter, length);
        if (result.Succeeded)
            return id;
        Failed("Add the spool", result, "Change the spool, then add it again.");
        return null;
    }

    private async Task<uint?> SaveChangedAsync(uint id, string name)
    {
        SpoolItem? item = _items.FirstOrDefault(spool => spool.Id == id);
        if (item == null)
            return id; // the spool is gone: there is nothing to save, and the editor closes
        string? colour = _colourChanged ? _hex : null;
        double? diameter = !double.IsNaN(DiameterBox.Value) && DiameterBox.Value != _loadedDiameter
            ? DiameterBox.Value
            : null;
        double? length = !double.IsNaN(LengthBox.Value) && LengthBox.Value != _loadedLength
            ? SpoolItems.LengthMmOf(LengthBox.Value)
            : null;
        if (name == item.Name && colour == null && diameter == null && length == null)
            return id; // nothing changed: nothing to write, the project stays as it is

        string json = SpoolItems.ChangedJson(item.Record, name, colour, null, diameter, length);
        SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindSpool, id, json, confirm),
            Native.KindSpool, id, DependentsChange.Change, "Changing the spool \"" + item.Name + "\"");
        if (result.Succeeded)
            return id;
        Failed("Save the spool", result, "Change the spool, then save it again.");
        return null;
    }

    // ---- the editor as a tab (IEditorTab, Navigation.cs) ----

    // The tab is left with the editor open: the spool is saved, or added when it is new, and the editor then shows it as the project
    // holds it. True when the tab can be left: nothing to save, or saved. False keeps the editor and its input, and the reason is
    // shown. ShowList closes the editor.
    public bool EditorOpen => EditorPanel.Visibility == Visibility.Visible;

    public Task<bool> TryLeaveEditorAsync() => CommitPendingAsync();

    // Stores the spool with the editor kept open: the spool is shown as the project holds it, and a refused value keeps the input.
    public async Task<bool> CommitPendingAsync()
    {
        // Nothing to save: the editor leaves whatever its input (EditorLeave.RefusalOf).
        if (!EditorOpen || !HasChanges())
            return true;
        string? refusal = EditorLeave.RefusalOf(true, InputProblem(), ReadOnly.Reason(Session) ?? (_working ? BusyReason : null));
        if (refusal != null)
        {
            Notice.Error("Save the spool", refusal, "The spool was not saved.",
                         "Correct the value, or wait for the operation to end, then select the tab again.");
            return false;
        }
        _working = true;
        uint? id;
        try
        {
            id = await SaveEditorAsync();
        }
        finally
        {
            _working = false;
        }
        if (id == null)
            return false;
        RefreshAll();
        ReopenEditor(id.Value);
        return true;
    }

    // True when the editor differs from the project: a new spool always does, a stored one when its name, colour, diameter or
    // length changed.
    private bool HasChanges()
    {
        if (_editingId is not uint id)
            return true;
        SpoolItem? item = _items.FirstOrDefault(spool => spool.Id == id);
        return item == null || NameBox.Text != item.Name || _colourChanged
            || DiameterBox.Value != _loadedDiameter || LengthBox.Value != _loadedLength;
    }

    // Shows the editor of the spool `id` as the project holds it now: the editor of a spool just added edits it.
    private void ReopenEditor(uint id)
    {
        SpoolItem? spool = _items.FirstOrDefault(item => item.Id == id);
        if (spool == null)
            ShowList();
        else
            OpenEditor(spool);
    }

    // ---- the list ----

    // Adds a spool (length in metres) with the default opacity: the opacity is set on the Compute path page. With no project
    // open, the first spool makes a new project.
    // Returns the result, and the identifier of the spool added (0 when none was added).
    private static async Task<(SessionResult Result, uint Id)> AddAsync(string name, string colour, double diameterMm,
                                                                         double lengthMetres)
    {
        if (!Session.HasProject)
        {
            SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
            if (!created.Succeeded)
                return (created, 0);
        }
        string json = SpoolItems.NewJson(name, colour, SpoolItems.NewOpacity, diameterMm, SpoolItems.LengthMmOf(lengthMetres));
        uint id = 0;
        SessionResult result = await Session.EditAsync(editor => Native.EditorAddSpool(editor, json, out id));
        return (result, id);
    }

    // Deletes a spool, after the confirmation of the results that use it.
    private async Task DeleteSpoolAsync(SpoolItem spool)
    {
        if (_working)
            return;
        _working = true;
        try
        {
            uint id = spool.Id;
            SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => Native.EditorRemoveItem(editor, Native.KindSpool, id, confirm),
                Native.KindSpool, id, DependentsChange.Remove, "Removing the spool \"" + spool.Name + "\"");
            if (!result.Succeeded)
                Failed("Remove the spool", result, "Remove the spool again when the project is ready.");
        }
        finally
        {
            _working = false;
        }
    }

    // ---- errors ----

    // The message of a refused change (reason, what stayed as it was, next step), unless the person cancelled it.
    private static void Failed(string operation, SessionResult result, string nextStep)
    {
        if (!result.Cancelled)
            Notice.Error(operation, result.Reason, result.Unchanged, nextStep);
    }
}
