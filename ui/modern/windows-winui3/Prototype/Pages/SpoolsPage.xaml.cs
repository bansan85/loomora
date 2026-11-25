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
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// One row of the list of spools: a spool of the project (SpoolItems) and what the list shows of it.
internal sealed class SpoolItem
{
    public SpoolItem(SpoolRecord record)
    {
        Record = record;
    }

    public SpoolRecord Record { get; }

    public uint Id => Record.Id;

    public string Name => Record.Name;

    // The accessible name of the row (the name the list items peer reports): the text name of the colour.
    public override string ToString() => Record.Name;

    // The thread of the spool in its real colour (grey when the colour cannot be read).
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
// results depend on, through its dependents confirmation. The palettes add named colours to the list; the
// weaving strategy is saved in compute.json (Session/JobsEntry.cs).
public sealed partial class SpoolsPage : Page
{
    // The colour, diameter (mm) and length (m) of a new spool.
    private const string DefaultHex = "#F4F4F0";
    private const double DefaultDiameter = 0.3;
    private const double DefaultLength = 120;

    private const string RemoveHelp = "Removes the selected spool.";
    private const string MoveUpHelp = "Moves the selected spool up in the list.";
    private const string MoveDownHelp = "Moves the selected spool down in the list.";
    private const string ColourHelp = "Opens the colour picker. The spool takes the colour you confirm.";
    private const string LengthHelp = "The weaving stops when this length is used up.";
    private const string InterleavedHelp = "Interleaved needs at least two spools. With one spool, the weaving is sequential.";

    private static ProjectSession Session => ProjectState.Session;

    // The spools of the project, in display order.
    private readonly ObservableCollection<SpoolItem> _items = new ObservableCollection<SpoolItem>();
    private string _itemsKey = string.Empty;

    // The spool being edited (its identifier), or null for a new one.
    private uint? _editingId;

    // The colour of the editor, as "#RRGGBB", and whether the person chose it (else the spool keeps its own).
    private string _hex = DefaultHex;
    private bool _colourChanged;

    // The diameter and the length the editor showed when it opened: a value left as it was is not written back.
    private double _loadedDiameter;
    private double _loadedLength;

    // True while the page sets a control itself, so that the change is not taken for the person's.
    private bool _syncing = true;
    private bool _working;

    // True while the page rebuilds the list from the project: the selection it restores opens no editor.
    private bool _rebuilding;

    public SpoolsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SpoolList.ItemsSource = _items;
        ProjectState.Changed += ProjectState_Changed;
        ShowList();
        RefreshAll();
        _syncing = false;
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => RefreshAll();

    private void SpoolList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SpoolItem spool)
            OpenEditor(spool);
    }

    // A row selected through assistive technology (UI Automation Select, as the test scenarios do) opens its
    // editor like a click does. A selection made inside the list (arrow keys) opens none: Enter or a click does.
    private void SpoolList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateButtons();
        if (!_rebuilding && e.AddedItems.Count == 1 && e.AddedItems[0] is SpoolItem spool && !ListHasFocus())
            OpenEditor(spool);
    }

    private bool ListHasFocus()
    {
        if (XamlRoot == null)
            return false;
        DependencyObject? node = FocusManager.GetFocusedElement(XamlRoot) as DependencyObject;
        while (node != null)
        {
            if (ReferenceEquals(node, SpoolList))
                return true;
            node = VisualTreeHelper.GetParent(node);
        }
        return false;
    }

    private void AddSpool_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // ---- showing the project ----

    // Shows the spools, the palette and the weaving strategy of the open project, and the state of the controls.
    private void RefreshAll()
    {
        IReadOnlyList<SpoolRecord> records = SpoolItems.Read(Session);
        string key = string.Join("\n", records.Select(record => record.Raw.ToJsonString()));
        if (key != _itemsKey)
        {
            _itemsKey = key;
            uint? selected = (SpoolList.SelectedItem as SpoolItem)?.Id;
            _rebuilding = true;
            try
            {
                _items.Clear();
                foreach (SpoolRecord record in records)
                    _items.Add(new SpoolItem(record));
                if (selected.HasValue)
                    SpoolList.SelectedItem = _items.FirstOrDefault(item => item.Id == selected.Value);
            }
            finally
            {
                _rebuilding = false;
            }
        }
        if (_editingId.HasValue && _items.All(item => item.Id != _editingId.Value))
            ShowList(); // the spool is gone (another project was opened or it was removed)

        UpdateButtons();
        UpdateEditorControls();
        UpdatePalette();
        UpdateWeaving();
    }

    // The buttons of the list: disabled with the reason for a light project, by the selection and by the limit of 12.
    private void UpdateButtons()
    {
        SpoolItem? selected = SpoolList.SelectedItem as SpoolItem;
        int index = selected == null ? -1 : _items.IndexOf(selected);
        bool full = _items.Count >= PaletteMapper.MaxColours;
        string addHelp = full ? PaletteMapper.CapacityProblem(_items.Count, 1) ?? string.Empty : string.Empty;
        ReadOnly.Apply(AddSpoolButton, Session, addHelp, !full);
        ReadOnly.Apply(RemoveSpoolButton, Session, RemoveHelp, selected != null);
        ReadOnly.Apply(MoveUpButton, Session, MoveUpHelp, index > 0);
        ReadOnly.Apply(MoveDownButton, Session, MoveDownHelp, index >= 0 && index < _items.Count - 1);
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

    private PaletteKind SelectedPalette() =>
        PaletteBox.SelectedIndex == 0 ? PaletteKind.Cmyk : PaletteBox.SelectedIndex == 1 ? PaletteKind.Grayscale : PaletteKind.Custom;

    private void PaletteBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_syncing)
            UpdatePalette();
    }

    // The hint of the chosen palette, and the Add palette colours button: disabled for a custom palette (its
    // colours are the spools the person adds), when the list has every colour already, and for a light project.
    private void UpdatePalette()
    {
        PaletteKind kind = SelectedPalette();
        IReadOnlyList<PaletteColour> colours = PaletteMapper.Colours(kind);
        IReadOnlyList<PaletteColour> missing = PaletteMapper.Missing(kind, _items.Select(item => item.Record.Colour));
        string help = string.Empty;
        if (kind == PaletteKind.Custom)
        {
            PaletteHint.Text = "A custom palette is the list itself: add up to " + PaletteMapper.MaxColours +
                               " spools, each colour with its own name.";
            help = "A custom palette has no colours to add: add spools with the Add spool button.";
        }
        else
        {
            PaletteHint.Text = "Adds " + string.Join(", ", colours.Select(colour => colour.Name)) +
                               " to the list. The spools you already have stay.";
            if (missing.Count == 0)
                help = "The list already has every colour of this palette.";
        }
        ReadOnly.Apply(PaletteBox, Session);
        ReadOnly.Apply(ApplyPaletteButton, Session, help, kind != PaletteKind.Custom && missing.Count > 0);
    }

    // The weaving strategy saved in the project, and the rule that interleaving needs two spools.
    private void UpdateWeaving()
    {
        string strategy = Session.HasProject ? JobsEntry.Strategy(Session) : JobsEntry.Sequential;
        bool interleaved = strategy == JobsEntry.Interleaved;
        bool several = _items.Count >= 2;
        _syncing = true;
        try
        {
            WeavingRadios.SelectedIndex = interleaved ? 1 : 0;
        }
        finally
        {
            _syncing = false;
        }
        ReadOnly.Apply(WeavingRadios, Session);
        bool canInterleave = several || interleaved;
        ReadOnly.Apply(SequentialRadio, Session);
        ReadOnly.Apply(InterleavedRadio, Session, canInterleave ? string.Empty : InterleavedHelp, canInterleave);
        WeavingHint.Visibility = several ? Visibility.Collapsed : Visibility.Visible;
    }

    // ---- the editor of one spool ----

    // Fills the editor with the spool, or with a new 0.3 mm spool.
    private void OpenEditor(SpoolItem? spool)
    {
        _editingId = spool?.Id;
        EditorTitle.Text = spool?.Name ?? "New spool";
        NameBox.Text = spool?.Name ?? "New spool";
        SetColour(spool?.Record.Colour ?? DefaultHex);
        _colourChanged = false;
        DiameterBox.Value = spool != null && spool.Record.DiameterMm > 0 ? spool.Record.DiameterMm : DefaultDiameter;
        LengthBox.Value = spool?.Record.AvailableLengthMm is double millimetres
            ? millimetres / SpoolItems.MillimetresPerMetre
            : DefaultLength;
        _loadedDiameter = DiameterBox.Value;
        _loadedLength = LengthBox.Value;
        SaveButton.Content = spool == null ? "Add spool" : "Save spool";
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar fixed under the title.
    private void ShowList()
    {
        _editingId = null;
        EditorBar.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    // The list after a save: no row stays selected, so that choosing the same row again opens its editor.
    private void ShowSavedList()
    {
        SpoolList.SelectedItem = null;
        ShowList();
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
    }

    // Shows the colour in the button and in the spool preview.
    private void SetColour(string hex)
    {
        _hex = hex;
        try
        {
            ColourSwatch.Background = Swatch.Of(hex);
            SpoolPreview.Thread = Swatch.Of(hex);
        }
        catch (Exception ex) when (ex is FormatException || ex is OverflowException || ex is ArgumentException)
        {
            ColourSwatch.Background = Swatch.Of("#808080");
            SpoolPreview.Thread = Swatch.Of("#808080");
        }
        ColourHex.Text = hex;
    }

    // Opens the colour picker: spectrum, HEX and RGB inputs, no alpha. OK sets the colour of the spool.
    private async void Colour_Click(object sender, RoutedEventArgs e)
    {
        ColorPicker picker = new ColorPicker
        {
            Color = FromHex(_hex),
            IsColorSpectrumVisible = true,
            IsColorSliderVisible = true,
            IsColorPreviewVisible = true,
            IsColorChannelTextInputVisible = true,
            IsHexInputVisible = true,
            IsAlphaEnabled = false,
            IsAlphaSliderVisible = false,
            IsAlphaTextInputVisible = false,
        };
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Title = "Colour",
            Content = picker,
            PrimaryButtonText = "OK",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        if (await dialog.ShowAsync() == ContentDialogResult.Primary)
        {
            SetColour(ToHex(picker.Color));
            _colourChanged = true;
        }
    }

    // Saves the editor into the project: a new spool is added, an existing one is replaced by the same spool
    // with the name and the values the person changed. A change that results depend on asks first. The name
    // is the text name of the colour: it is required and kept as typed.
    private async void SaveSpool_Click(object sender, RoutedEventArgs e)
    {
        if (_working)
            return;
        string name = NameBox.Text;
        string? nameProblem = PaletteMapper.NameProblem(name);
        if (nameProblem != null)
        {
            Notice.Error("Save the spool", nameProblem, "The spool was not saved.",
                         "Type a name for the colour, then save the spool again.");
            return;
        }

        _working = true;
        try
        {
            if (_editingId.HasValue)
                await SaveChangedAsync(_editingId.Value, name);
            else
                await SaveNewAsync(name);
        }
        finally
        {
            _working = false;
        }
    }

    private async Task SaveNewAsync(string name)
    {
        double diameter = double.IsNaN(DiameterBox.Value) ? DefaultDiameter : DiameterBox.Value;
        double length = double.IsNaN(LengthBox.Value) ? DefaultLength : LengthBox.Value;
        SessionResult result = await AddAsync(name, _hex, diameter, length);
        if (result.Succeeded)
            ShowSavedList();
        else
            Failed("Add the spool", result, "Change the spool, then add it again.");
    }

    private async Task SaveChangedAsync(uint id, string name)
    {
        SpoolItem? item = _items.FirstOrDefault(spool => spool.Id == id);
        if (item == null)
        {
            ShowList();
            return;
        }
        string? colour = _colourChanged ? _hex : null;
        double? diameter = !double.IsNaN(DiameterBox.Value) && DiameterBox.Value != _loadedDiameter
            ? Math.Round(DiameterBox.Value, 4)
            : null;
        double? length = !double.IsNaN(LengthBox.Value) && LengthBox.Value != _loadedLength
            ? Math.Round(LengthBox.Value * SpoolItems.MillimetresPerMetre, 3)
            : null;
        if (name == item.Name && colour == null && diameter == null && length == null)
        {
            ShowSavedList(); // nothing changed: nothing to write, the project stays as it is
            return;
        }

        string json = SpoolItems.ChangedJson(item.Record, name, colour, diameter, length);
        SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindSpool, id, json, confirm),
            Native.KindSpool, id, DependentsChange.Change, "Changing the spool \"" + item.Name + "\"");
        if (result.Succeeded)
            ShowSavedList();
        else
            Failed("Save the spool", result, "Change the spool, then save it again.");
    }

    // ---- the list ----

    // Adds a spool (length in metres). With no project open, the first spool makes a new project.
    private static async Task<SessionResult> AddAsync(string name, string colour, double diameterMm, double lengthMetres)
    {
        if (!Session.HasProject)
        {
            SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
            if (!created.Succeeded)
                return created;
        }
        string json = SpoolItems.NewJson(name, colour, Math.Round(diameterMm, 4),
                                         Math.Round(lengthMetres * SpoolItems.MillimetresPerMetre, 3));
        return await Session.EditAsync(editor => Native.EditorAddSpool(editor, json, out _));
    }

    // Removes the spool selected in the list, after the confirmation of the results that use it.
    private async void RemoveSpool_Click(object sender, RoutedEventArgs e)
    {
        if (_working || SpoolList.SelectedItem is not SpoolItem spool)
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

    private async void MoveUp_Click(object sender, RoutedEventArgs e) => await MoveAsync(-1);

    private async void MoveDown_Click(object sender, RoutedEventArgs e) => await MoveAsync(1);

    // Moves the selected spool one place: the new order is set in the project (loomora_editor_set_order).
    private async Task MoveAsync(int step)
    {
        if (_working || SpoolList.SelectedItem is not SpoolItem spool)
            return;
        int source = _items.IndexOf(spool);
        int target = source + step;
        if (source < 0 || target < 0 || target >= _items.Count)
            return;
        List<uint> order = _items.Select(item => item.Id).ToList();
        (order[source], order[target]) = (order[target], order[source]);

        _working = true;
        try
        {
            SessionResult result = await Session.EditAsync(editor => SpoolItems.SetOrder(editor, order));
            if (!result.Succeeded)
                Failed("Move the spool", result, "Move the spool again when the project is ready.");
        }
        finally
        {
            _working = false;
        }
    }

    // ---- palette ----

    // Adds the colours of the chosen palette that the list does not have yet, each with its name, one spool each
    // (0.3 mm, 120 m like a new spool). The spools already there stay; nothing is added past 12 colours.
    private async void ApplyPalette_Click(object sender, RoutedEventArgs e)
    {
        if (_working)
            return;
        PaletteKind kind = SelectedPalette();
        IReadOnlyList<PaletteColour> missing = PaletteMapper.Missing(kind, _items.Select(item => item.Record.Colour));
        if (missing.Count == 0)
            return;
        string? capacity = PaletteMapper.CapacityProblem(_items.Count, missing.Count);
        if (capacity != null)
        {
            Notice.Error("Add the palette colours", capacity, "No colour was added.",
                         "Remove a spool, then add the palette colours again.");
            return;
        }

        _working = true;
        try
        {
            foreach (PaletteColour colour in missing)
            {
                SessionResult result = await AddAsync(colour.Name, colour.Hex, DefaultDiameter, DefaultLength);
                if (!result.Succeeded)
                {
                    Failed("Add the palette colours", result, "Add the palette colours again when the project is ready.");
                    break;
                }
            }
        }
        finally
        {
            _working = false;
        }
    }

    // ---- weaving strategy ----

    // Saves the strategy chosen in the radio buttons in compute.json (compute_path.strategy) through the session.
    private async void Weaving_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_syncing || _working)
            return;
        string strategy = WeavingRadios.SelectedIndex == 1 ? JobsEntry.Interleaved : JobsEntry.Sequential;
        if (Session.HasProject && JobsEntry.Strategy(Session) == strategy)
            return;

        _working = true;
        try
        {
            if (!Session.HasProject)
            {
                SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
                if (!created.Succeeded)
                {
                    Failed("Save the weaving strategy", created, "Choose the strategy again when the project is ready.");
                    UpdateWeaving();
                    return;
                }
            }
            (SessionResult result, string? problem) = await JobsEntry.SetStrategyAsync(Session, strategy);
            if (!result.Succeeded)
            {
                if (!result.Cancelled)
                    Notice.Error("Save the weaving strategy", problem ?? result.Reason, result.Unchanged,
                                 "Choose the strategy again when the project is ready.");
                UpdateWeaving();
            }
        }
        finally
        {
            _working = false;
        }
    }

    // ---- errors and colours ----

    // The message of a refused change (reason, what stayed as it was, next step), unless the person cancelled it.
    private static void Failed(string operation, SessionResult result, string nextStep)
    {
        if (!result.Cancelled)
            Notice.Error(operation, result.Reason, result.Unchanged, nextStep);
    }

    private static string ToHex(Windows.UI.Color color) => "#" + color.R.ToString("X2") + color.G.ToString("X2") + color.B.ToString("X2");

    private static Windows.UI.Color FromHex(string hex)
    {
        try
        {
            return PaletteMapper.FromHex(hex);
        }
        catch (Exception ex) when (ex is FormatException || ex is OverflowException || ex is ArgumentException)
        {
            return Windows.UI.Color.FromArgb(255, 128, 128, 128);
        }
    }
}
