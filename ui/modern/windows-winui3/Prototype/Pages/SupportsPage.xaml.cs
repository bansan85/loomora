using System;
using System.Collections.ObjectModel;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    private const double PreviewSize = 240;
    private const string FreeSilhouette = "Free silhouette";
    private const string NoFileChosen = "No file chosen";

    // The placeholder file name the picker keeps: the prototype reads no SVG file.
    private const string SampleSvgName = "Sample silhouette.svg";

    // The supports of the page: a copy of the sample rows, which the other pages keep reading unchanged.
    private readonly ObservableCollection<SupportItem> _supports =
        new ObservableCollection<SupportItem>(SampleData.SupportRows.Select(SupportItem.From));

    // The zones of the support being edited: copies, so that the support keeps its own zones until it is saved.
    private readonly ObservableCollection<ZoneItem> _zones = new ObservableCollection<ZoneItem>();

    // The support being edited (null for a new one), and the name of its SVG file (null when none is chosen).
    private SupportItem? _editing;
    private string? _svgName;

    // True while the zone editor is filled from a zone: its changes are then not written back to the zone.
    private bool _loadingZone;

    public SupportsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportList.ItemsSource = _supports;
        ZoneList.ItemsSource = _zones;
        SupportShape.SpecChanged += Shape_SpecChanged;
        ZoneShape.SpecChanged += ZoneShape_SpecChanged;
        ZoneList.SelectionChanged += ZoneList_SelectionChanged;
        ZoneNameBox.TextChanged += ZoneNameBox_TextChanged;
        ZoneXBox.ValueChanged += ZonePosition_ValueChanged;
        ZoneYBox.ValueChanged += ZonePosition_ValueChanged;
        ShowList();
    }

    private void SupportList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SupportItem support)
            OpenEditor(support);
    }

    private void AddSupport_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Fills the editor with the support, or with a new 200 mm circle and no zone when no support is given.
    private void OpenEditor(SupportItem? support)
    {
        _editing = support;
        bool is3D = support?.Is3D ?? false;
        EditorTitle.Text = support?.Name ?? "New support";
        NameBox.Text = support?.Name ?? "New support";
        KindRadios.SelectedIndex = is3D ? 1 : 0;
        PlannedBar.IsOpen = is3D;
        Shape2DPanel.Visibility = Show(!is3D);
        Shape3DPanel.Visibility = Show(is3D);
        _svgName = support?.SvgName;
        SupportShape.SetSpec(support?.Spec ?? new ShapeSpec("Circle", 200, 200, new ShapeDetails()));
        _zones.Clear();
        if (support != null)
        {
            foreach (ZoneItem zone in support.Zones)
                _zones.Add(zone.Copy());
        }
        ZoneList.SelectedIndex = _zones.Count > 0 ? 0 : -1;
        LoadZone(SelectedZone());
        RemoveButton.Visibility = Show(support != null);
        SaveButton.Content = support == null ? "Add to project" : "Save changes";
        PreviewPanel.Visibility = Show(!is3D);
        RefreshShape();
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar and preview fixed under the title.
    private void ShowList()
    {
        EditorBar.Visibility = Visibility.Collapsed;
        PreviewPanel.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
    }

    // Saves the name, the shape, the SVG file and the zones of the support. A 3D support keeps its planned settings.
    private async void SaveSupport_Click(object sender, RoutedEventArgs e)
    {
        SupportItem? previous = _editing;
        bool is3D = previous?.Is3D ?? false;
        ShapeSpec spec = is3D && previous != null ? previous.Spec : SupportShape.Spec;
        string name = NameBox.Text.Trim();
        if (name.Length == 0)
            name = "New support";
        SupportItem saved = new SupportItem(name, is3D, spec, spec.Shape == FreeSilhouette ? _svgName : null,
            _zones.Select(zone => zone.Copy()).ToList());

        // Changing a support that results were computed from asks first: those results are then deleted.
        if (previous != null && !await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
                "Changing the support \"" + previous.Name + "\"", SupportResults.CountUsing(previous)))
            return;

        int index = IndexOf(previous);
        if (index >= 0)
            _supports[index] = saved;
        else
            _supports.Add(saved);
        _editing = saved;
        ProjectState.MarkDirty();
        EditorTitle.Text = saved.Name;
        RemoveButton.Visibility = Visibility.Visible;
        SaveButton.Content = "Save changes";
        ShellWindow.Current?.Notify("\"" + name + "\" saved in the project. Nothing is written to a file.");
    }

    // Removes the support being edited, after a confirmation.
    private async void RemoveSupport_Click(object sender, RoutedEventArgs e)
    {
        SupportItem? support = _editing;
        if (support == null)
            return;
        bool accepted = await Notice.ConfirmAsync(XamlRoot, "Remove support?",
            "The support \"" + support.Name + "\" and its exclusion zones are removed from the project.", "Remove");
        if (!accepted)
            return;
        if (!await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
                "Removing the support \"" + support.Name + "\"", SupportResults.CountUsing(support)))
            return;

        int index = IndexOf(support);
        if (index >= 0)
            _supports.RemoveAt(index);
        _editing = null;
        ProjectState.MarkDirty();
        ShowList();
    }

    // The position of a support in the list, by identity: two supports can have the same values.
    private int IndexOf(SupportItem? support)
    {
        for (int i = 0; i < _supports.Count; i++)
        {
            if (ReferenceEquals(_supports[i], support))
                return i;
        }
        return -1;
    }

    // The shape panel raises SpecChanged for each change of its fields: the preview and the SVG row follow it.
    private void Shape_SpecChanged(object? sender, EventArgs e)
    {
        RefreshShape();
    }

    // Shows the SVG row for a free silhouette, and redraws the preview, from the shape panel.
    private void RefreshShape()
    {
        if (SupportShape == null || FreeSvgPanel == null || SvgNameText == null || SupportOutline == null)
            return;
        ShapeSpec spec = SupportShape.Spec;
        FreeSvgPanel.Visibility = Show(spec.Shape == FreeSilhouette);
        SvgNameText.Text = _svgName ?? NoFileChosen;
        RedrawPreview(spec);
    }

    // The picker is a placeholder: the prototype reads no file and only keeps a sample name.
    private void ChooseSvg_Click(object sender, RoutedEventArgs e)
    {
        _svgName = SampleSvgName;
        RefreshShape();
    }

    // Draws the outline of the support in the preview square. A free silhouette has no outline here.
    private void RedrawPreview(ShapeSpec spec)
    {
        if (spec.WidthMm <= 0 || spec.HeightMm <= 0)
            return;
        PointCollection? outline = ShapeOutline.Points(spec.Shape, spec.WidthMm, spec.HeightMm, PreviewSize, spec.Details);
        SupportOutline.Visibility = Show(outline != null);
        FreeShapeText.Visibility = Show(spec.Shape == FreeSilhouette);
        if (outline != null)
            SupportOutline.Points = outline;
    }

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
            ZoneNameBox.Text = zone.Name;
            ZoneShape.SetSpec(zone.Spec);
            ZoneXBox.Value = zone.X;
            ZoneYBox.Value = zone.Y;
        }
        NoZonesText.Visibility = Show(_zones.Count == 0);
        _loadingZone = false;
    }

    private void ZoneList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        LoadZone(SelectedZone());
    }

    private void ZoneNameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null)
            return;
        string name = ZoneNameBox.Text.Trim();
        zone.Name = name.Length == 0 ? "Zone" : name;
    }

    private void ZoneShape_SpecChanged(object? sender, EventArgs e)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null)
            return;
        zone.Spec = ZoneShape.Spec;
    }

    private void ZonePosition_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null)
            return;
        zone.X = Number(ZoneXBox);
        zone.Y = Number(ZoneYBox);
    }

    // A new zone is a 20 mm circle at the centre of the support; it is selected for editing.
    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        ZoneItem zone = new ZoneItem("Zone " + (_zones.Count + 1), new ShapeSpec("Circle", 20, 20, new ShapeDetails()), 0, 0);
        _zones.Add(zone);
        ZoneList.SelectedItem = zone;
        LoadZone(zone);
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
    }

    private void MoveZoneUp_Click(object sender, RoutedEventArgs e)
    {
        int index = ZoneList.SelectedIndex;
        if (index <= 0)
            return;
        _zones.Move(index, index - 1);
        ZoneList.SelectedIndex = index - 1;
    }

    private void MoveZoneDown_Click(object sender, RoutedEventArgs e)
    {
        int index = ZoneList.SelectedIndex;
        if (index < 0 || index >= _zones.Count - 1)
            return;
        _zones.Move(index, index + 1);
        ZoneList.SelectedIndex = index + 1;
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
