using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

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

    // The zones drawn in the preview, with their hit areas, in drawing order.
    private readonly List<DrawnZone> _drawnZones = new List<DrawnZone>();

    // The support being edited (null for a new one), and the name of its SVG file (null when none is chosen).
    private SupportItem? _editing;
    private string? _svgName;

    // True while the zone editor is filled from a zone: its changes are then not written back to the zone.
    private bool _loadingZone;

    // The zone being dragged in the preview, the pointer position at the start, and the zone's centre at the start.
    private ZoneItem? _dragging;
    private Point _dragStart;
    private double _dragOriginX;
    private double _dragOriginY;
    private double _dragScale;

    public SupportsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportList.ItemsSource = _supports;
        ZoneList.ItemsSource = _zones;
        SupportShape.SpecChanged += Shape_SpecChanged;
        ZoneList.SelectionChanged += ZoneList_SelectionChanged;
        ZoneXBox.ValueChanged += ZonePosition_ValueChanged;
        ZoneYBox.ValueChanged += ZonePosition_ValueChanged;
        ShowList();
    }

    // A zone drawn in the preview: its outline, the zone it shows, its hit area in the preview and the scale of the
    // preview (pixels per mm).
    private sealed record DrawnZone(Polygon Polygon, ZoneItem Zone, Rect Bounds, double Scale);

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
            {
                ZoneItem copy = zone.Copy();
                // The excluded support may have changed since the zone was copied: its name and shape are read again.
                SupportItem? excluded = FindSupport(copy.SupportId);
                if (excluded != null)
                    copy.Bind(excluded);
                _zones.Add(copy);
            }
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
        string id = previous?.Id ?? Guid.NewGuid().ToString("N");
        SupportItem saved = new SupportItem(id, name, is3D, spec, spec.Shape == FreeSilhouette ? _svgName : null,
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
        RefreshReferences(saved);
        ProjectState.MarkDirty();
        EditorTitle.Text = saved.Name;
        RemoveButton.Visibility = Visibility.Visible;
        SaveButton.Content = "Save changes";
        ShellWindow.Current?.Notify("\"" + name + "\" saved in the project. Nothing is written to a file.");
    }

    // Removes the support being edited, after a confirmation. The zones of the other supports that exclude it go too.
    private async void RemoveSupport_Click(object sender, RoutedEventArgs e)
    {
        SupportItem? support = _editing;
        if (support == null)
            return;
        bool accepted = await Notice.ConfirmAsync(XamlRoot, "Remove support?",
            "The support \"" + support.Name + "\" and its exclusion zones are removed from the project. "
            + "The zones of the other supports that exclude it are removed too.", "Remove");
        if (!accepted)
            return;
        if (!await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
                "Removing the support \"" + support.Name + "\"", SupportResults.CountUsing(support)))
            return;

        int index = IndexOf(support);
        if (index >= 0)
            _supports.RemoveAt(index);
        for (int i = 0; i < _supports.Count; i++)
        {
            SupportItem other = _supports[i];
            if (other.Zones.Any(zone => zone.SupportId == support.Id))
                _supports[i] = other with { Zones = other.Zones.Where(zone => zone.SupportId != support.Id).ToList() };
        }
        _editing = null;
        ProjectState.MarkDirty();
        ShowList();
    }

    // After a support is saved, the zones of the other supports that exclude it show its new name and shape.
    private void RefreshReferences(SupportItem saved)
    {
        foreach (SupportItem other in _supports)
        {
            foreach (ZoneItem zone in other.Zones)
            {
                if (zone.SupportId == saved.Id)
                    zone.Bind(saved);
            }
        }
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

    private SupportItem? FindSupport(string? id)
    {
        return id == null ? null : _supports.FirstOrDefault(support => support.Id == id);
    }

    // A support can be chosen for a zone of the support being edited when it does not exclude that support, directly
    // or through other supports: otherwise the two would exclude each other in a loop. A new support is excluded by
    // nothing yet, so every support can be chosen for it.
    private bool CanExclude(SupportItem candidate)
    {
        string? editingId = _editing?.Id;
        if (editingId == null)
            return true;
        if (candidate.Id == editingId)
            return false;

        HashSet<string> visited = new HashSet<string>();
        Stack<SupportItem> pending = new Stack<SupportItem>();
        pending.Push(candidate);
        while (pending.Count > 0)
        {
            SupportItem current = pending.Pop();
            if (!visited.Add(current.Id))
                continue;
            foreach (ZoneItem zone in current.Zones)
            {
                if (zone.SupportId == null)
                    continue;
                if (zone.SupportId == editingId)
                    return false;
                SupportItem? next = FindSupport(zone.SupportId);
                if (next != null)
                    pending.Push(next);
            }
        }
        return true;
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

    // Draws the outline of the support in the preview square, then its exclusion zones. A free silhouette has no outline.
    private void RedrawPreview(ShapeSpec spec)
    {
        if (spec.WidthMm <= 0 || spec.HeightMm <= 0)
            return;
        PointCollection? outline = ShapeOutline.Points(spec.Shape, spec.WidthMm, spec.HeightMm, PreviewSize, spec.Details);
        SupportOutline.Visibility = Show(outline != null);
        FreeShapeText.Visibility = Show(spec.Shape == FreeSilhouette);
        if (outline != null)
            SupportOutline.Points = outline;
        DrawZones(spec);
    }

    // Draws each zone as the outline of the support it excludes, at its position, at the scale of the preview. The
    // zones are redrawn whenever one moves, so that the hit areas follow them.
    private void DrawZones(ShapeSpec host)
    {
        foreach (DrawnZone drawn in _drawnZones)
            SupportPreview.Children.Remove(drawn.Polygon);
        _drawnZones.Clear();

        double scale = ShapeOutline.PixelsPerMm(host.Shape, host.WidthMm, host.HeightMm, PreviewSize);
        double centre = PreviewSize / 2;
        foreach (ZoneItem zone in _zones)
        {
            ShapeSpec spec = zone.Spec;
            double size = scale * ShapeOutline.ExtentMm(spec.Shape, spec.WidthMm, spec.HeightMm);
            PointCollection? points = ShapeOutline.Points(spec.Shape, spec.WidthMm, spec.HeightMm, size, spec.Details);
            if (points == null || points.Count < 3)
                continue;

            // The outline is centred in its square of side size: the square is placed so that its centre is the zone's.
            double left = centre + zone.X * scale - size / 2;
            double top = centre + zone.Y * scale - size / 2;
            double minX = double.MaxValue, maxX = double.MinValue, minY = double.MaxValue, maxY = double.MinValue;
            foreach (Point p in points)
            {
                minX = Math.Min(minX, p.X);
                maxX = Math.Max(maxX, p.X);
                minY = Math.Min(minY, p.Y);
                maxY = Math.Max(maxY, p.Y);
            }

            Polygon polygon = new Polygon
            {
                Points = points,
                Stroke = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0xC4, 0x2B, 0x1C)),
                StrokeThickness = 1.5,
                StrokeDashArray = new DoubleCollection { 4, 3 },
                Fill = new SolidColorBrush(Windows.UI.Color.FromArgb(48, 0xC4, 0x2B, 0x1C)),
            };
            Canvas.SetLeft(polygon, left);
            Canvas.SetTop(polygon, top);
            SupportPreview.Children.Add(polygon);
            _drawnZones.Add(new DrawnZone(polygon, zone,
                new Rect(left + minX, top + minY, maxX - minX, maxY - minY), scale));
        }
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
            ZoneSupportBox.ItemsSource = _supports.Where(CanExclude).ToList();
            ZoneSupportBox.SelectedItem = _supports.FirstOrDefault(support => support.Id == zone.SupportId);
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

    // The support a zone excludes is chosen in the list: the zone takes its name and its shape.
    private void ZoneSupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null || ZoneSupportBox.SelectedItem is not SupportItem support)
            return;
        zone.Bind(support);
        RedrawPreview(SupportShape.Spec);
    }

    private void ZonePosition_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        ZoneItem? zone = SelectedZone();
        if (_loadingZone || zone == null)
            return;
        zone.X = Number(ZoneXBox);
        zone.Y = Number(ZoneYBox);
        RedrawPreview(SupportShape.Spec);
    }

    // A new zone excludes the first support of the list that can be chosen; it is selected for editing.
    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        SupportItem? first = _supports.FirstOrDefault(CanExclude);
        if (first == null)
        {
            ShellWindow.Current?.Notify("No support can be excluded: every other support would make a loop.");
            return;
        }
        ZoneItem zone = new ZoneItem(first.Id, first.Name, first.Spec, 0, 0);
        _zones.Add(zone);
        ZoneList.SelectedItem = zone;
        LoadZone(zone);
        RedrawPreview(SupportShape.Spec);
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
    }

    // Dragging a zone in the preview: the zone is selected, and it follows the pointer at the scale of the preview.
    private void SupportPreview_PointerPressed(object sender, PointerRoutedEventArgs e)
    {
        Point p = e.GetCurrentPoint(SupportPreview).Position;
        DrawnZone? hit = null;
        for (int i = _drawnZones.Count - 1; i >= 0 && hit == null; i--)
        {
            if (_drawnZones[i].Bounds.Contains(p))
                hit = _drawnZones[i];
        }
        if (hit == null)
            return;

        _dragging = hit.Zone;
        _dragStart = p;
        _dragOriginX = hit.Zone.X;
        _dragOriginY = hit.Zone.Y;
        _dragScale = hit.Scale;
        ZoneList.SelectedItem = hit.Zone;
        SupportPreview.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    private void SupportPreview_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (_dragging == null)
            return;
        Point p = e.GetCurrentPoint(SupportPreview).Position;
        _dragging.X = Math.Round(_dragOriginX + (p.X - _dragStart.X) / _dragScale, 1);
        _dragging.Y = Math.Round(_dragOriginY + (p.Y - _dragStart.Y) / _dragScale, 1);
        ShowZonePosition(_dragging);
        RedrawPreview(SupportShape.Spec);
        e.Handled = true;
    }

    private void SupportPreview_PointerReleased(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
        e.Handled = true;
    }

    private void SupportPreview_PointerCaptureLost(object sender, PointerRoutedEventArgs e)
    {
        EndDrag();
    }

    private void EndDrag()
    {
        _dragging = null;
        SupportPreview.ReleasePointerCaptures();
    }

    // The position fields show the zone being dragged, without writing them back to it.
    private void ShowZonePosition(ZoneItem zone)
    {
        if (zone != SelectedZone())
            return;
        _loadingZone = true;
        ZoneXBox.Value = zone.X;
        ZoneYBox.Value = zone.Y;
        _loadingZone = false;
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
