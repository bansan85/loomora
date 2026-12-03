using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// The supports page: the frames of the open project (ProjectSession), edited through the shape module. The page
// draws; the ranges, the outline and the frame JSON come from the backend (Prototype/SupportStore.cs).
public sealed partial class SupportsPage : Page
{
    private const double PreviewSize = 240;
    private const string FreeSilhouette = "Free silhouette";
    private const string NoFileChosen = "No file chosen";

    // An exclusion zone of a support, drawn in the preview: a red dashed area with a light fill. It is not the shape of a nail layout
    // (that one has its own style, DrawingStyle), so it keeps the red of this page.
    private static readonly Windows.UI.Color ExclusionColor = Windows.UI.Color.FromArgb(255, 0xC4, 0x2B, 0x1C);
    private static readonly Windows.UI.Color ExclusionFill = Windows.UI.Color.FromArgb(48, 0xC4, 0x2B, 0x1C);
    private const double ExclusionThickness = 1.5;

    private static ProjectSession Session => ProjectState.Session;

    // The frames of the project, in display order (a 3D frame is a read-only row).
    private readonly ObservableCollection<SupportItem> _supports = new ObservableCollection<SupportItem>();

    // The zones of the support being edited: copies, so that the support keeps its own zones until it is saved.
    private readonly ObservableCollection<ZoneItem> _zones = new ObservableCollection<ZoneItem>();

    // The zones drawn in the preview, with their hit areas, in drawing order.
    private readonly List<DrawnZone> _drawnZones = new List<DrawnZone>();

    // The support being edited (null for a new one), the polyline of its free silhouette (null for another shape) and
    // the parameters it had when the editor was opened, to tell a change of the shape from a change of the name alone.
    private SupportItem? _editing;
    private double[]? _polyline;
    private string _loadedSignature = string.Empty;

    // The project the page shows: a change of it closes the editor.
    private string _projectKey = string.Empty;

    // True while the zone editor is filled from a zone (its changes are then not written back to the zone), while the
    // list is filled from the session, and while a change is made through the session.
    private bool _loadingZone;
    private bool _reloading;
    private bool _working;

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
        SupportOutline.StrokeThickness = DrawingStyle.SupportThickness;
        // Reading an SVG file is not available in this version (Session/Unavailable.cs): the button is shown disabled.
        Unavailable.Apply(ChooseSvgButton, "support.svg");
        SupportList.ItemsSource = _supports;
        ZoneList.ItemsSource = _zones;
        // No field limits a value: the shape module refuses one out of range and names the field.
        SupportShape.Unclamped = true;
        SupportShape.SpecChanged += Shape_SpecChanged;
        NameBox.TextChanged += (sender, e) => RefreshShape();
        ZoneList.SelectionChanged += ZoneList_SelectionChanged;
        ZoneXBox.ValueChanged += ZonePosition_ValueChanged;
        ZoneYBox.ValueChanged += ZonePosition_ValueChanged;
        Session.Changed += Session_Changed;
        _projectKey = ProjectKey();
        Reload();
        ShowList();
        ApplyReadOnly();
    }

    // A zone drawn in the preview: its outline, the zone it shows, its hit area in the preview and the scale of the
    // preview (pixels per mm).
    private sealed record DrawnZone(Polygon Polygon, ZoneItem Zone, Rect Bounds, double Scale);

    private static string ProjectKey() => Session.HasProject ? Session.Path + "|" + Session.ProjectId : string.Empty;

    // ---- the session ----

    // The frames are read again after every change of the session (an edit, an Open, a New, a Save). The editor is
    // closed when the project is another one, or when the support it shows is no longer in it.
    private void Session_Changed(object? sender, EventArgs e)
    {
        Reload();
        ApplyReadOnly();
        string key = ProjectKey();
        bool other = key != _projectKey;
        _projectKey = key;
        if (EditorPanel.Visibility == Visibility.Visible && !_working
            && (other || (_editing != null && !_supports.Any(support => support.Id == _editing.Id))))
            ShowList();
    }

    private void Reload()
    {
        IReadOnlyList<SupportItem> rows = SupportStore.Read(Session);
        _reloading = true;
        try
        {
            _supports.Clear();
            foreach (SupportItem row in rows)
                _supports.Add(row);
        }
        finally
        {
            _reloading = false;
        }
    }

    // A light project is read-only (Session/ReadOnly.cs): every editing control is disabled, with the reason as help.
    private void ApplyReadOnly()
    {
        string? reason = ReadOnly.Apply(AddSupportButton, Session);
        ReadOnly.Apply(NameBox, Session);
        ReadOnly.Apply(KindRadios, Session);
        ReadOnly.Apply(SupportShape, Session);
        ReadOnly.Apply(AddZoneButton, Session);
        ReadOnly.Apply(RemoveZoneButton, Session, "Removes the zone selected in the list.");
        ReadOnly.Apply(ZoneSupportBox, Session, "A support already defined in the list: its shape is copied to the zone.");
        ReadOnly.Apply(ZoneXBox, Session);
        ReadOnly.Apply(ZoneYBox, Session);
        ReadOnly.Apply(SaveButton, Session);
        ReadOnly.Apply(RemoveButton, Session, "Asks for confirmation first.");
        SupportList.CanReorderItems = reason == null;
        SupportList.AllowDrop = reason == null;
        ZoneList.CanReorderItems = reason == null;
        ZoneList.AllowDrop = reason == null;
        ReadOnlyBar.IsOpen = reason != null;
        ReadOnlyBar.Message = reason == null ? string.Empty : reason + " The supports can be read, not changed.";
    }

    // ---- the list ----

    // A row of a 2D support opens its editor; a 3D support is kept unchanged and offers no action.
    private void SupportList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_reloading || SupportList.SelectedItem is not SupportItem support)
            return;
        SupportList.SelectedIndex = -1;
        if (support.Is3D)
        {
            ShellWindow.Current?.Notify("\"" + support.Name + "\" is a 3D support. " + Unavailable.Find("support.3d")!.Reason
                + " It is kept unchanged in the project.");
            return;
        }
        OpenEditor(support);
    }

    // The accessible name of a row is the name of the support, with the label of a 3D one.
    private void SupportList_ContainerContentChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is SupportItem support)
            AutomationProperties.SetName(args.ItemContainer, support.RowName);
    }

    // The rows were moved by the person: the order is stored through the session (loomora_editor_set_order).
    private async void SupportList_DragItemsCompleted(ListViewBase sender, DragItemsCompletedEventArgs args)
    {
        if (_reloading || _working || Session.IsReadOnly)
            return;
        List<uint> ids = _supports.Select(support => support.Id).ToList();
        if (ids.SequenceEqual(Session.Items(Native.KindFrame)))
            return;
        _working = true;
        try
        {
            SessionResult result = await Session.EditAsync(editor => SupportStore.SetOrder(editor, ids));
            if (!result.Succeeded)
            {
                Failed("Change of the order of the supports", result);
                Reload();
            }
        }
        finally
        {
            _working = false;
        }
    }

    private void AddSupport_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Fills the editor with the support, or with a new 200 mm circle and no zone when no support is given.
    private void OpenEditor(SupportItem? support)
    {
        _editing = support;
        EditorTitle.Text = support?.Name ?? "New support";
        NameBox.Text = support?.Name ?? "New support";
        KindRadios.SelectedIndex = 0;
        PlannedBar.IsOpen = false;
        Shape2DPanel.Visibility = Visibility.Visible;
        Shape3DPanel.Visibility = Visibility.Collapsed;
        _polyline = support?.Polyline;
        SupportShape.SetSpec(support?.Spec ?? new ShapeSpec("Rectangle", 200, 200, new ShapeDetails()));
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
        PreviewPanel.Visibility = Visibility.Visible;
        _loadedSignature = Signature();
        RefreshShape();
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar and preview fixed under the title.
    private void ShowList()
    {
        _editing = null;
        SupportList.SelectedIndex = -1;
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

    // ---- saving and removing ----

    // The parameters of the frame as the editor shows it now (name left out): what a change is measured against.
    private string Signature()
    {
        return SupportStore.FrameParams(string.Empty, null, SupportShape.Spec, _polyline, _zones);
    }

    // Stores the support in the project through the session. The parameters are validated by the shape module first
    // and a refusal names the field (nothing is clamped). A frame whose shape and zones were not touched keeps every
    // member of the file and takes only the new name. A change that results depend on asks first (the dependents dialog).
    private async void SaveSupport_Click(object sender, RoutedEventArgs e)
    {
        if (_working || Session.IsReadOnly)
            return;
        _working = true;
        try
        {
            await SaveAsync();
        }
        finally
        {
            _working = false;
        }
    }

    private async Task SaveAsync()
    {
        SupportItem? previous = _editing;
        ShapeSpec spec = SupportShape.Spec;
        string name = NameBox.Text;
        string frameParams = SupportStore.FrameParams(name, previous?.Background, spec, _polyline, _zones);

        string? problem = SupportStore.Validate(frameParams);
        string? json = null;
        bool shapeKept = previous != null && Signature() == _loadedSignature;
        if (problem == null)
        {
            if (shapeKept)
                json = SupportStore.WithName(previous!.Json, name);
            else
            {
                string? frame = SupportStore.FrameJson(frameParams, out problem);
                json = frame == null ? null : previous != null ? SupportStore.Merge(previous.Json, frame) : frame;
            }
        }
        if (json == null)
        {
            ShowProblem(problem);
            Notice.Error("Saving the support", problem ?? "The support is not valid.", "The project is unchanged.",
                         "Correct the field and save again.");
            return;
        }
        if (previous != null && shapeKept && name == previous.Name)
        {
            ShowList(); // nothing changed
            return;
        }

        if (!Session.HasProject)
        {
            SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
            _projectKey = ProjectKey();
            if (!created.Succeeded)
            {
                Failed("Saving the support", created);
                return;
            }
        }

        SessionResult result;
        if (previous == null)
            result = await Session.EditAsync(editor => SupportStore.Add(editor, json, out _));
        else
            result = await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => SupportStore.Replace(editor, previous.Id, json, confirm), Native.KindFrame, previous.Id,
                DependentsChange.Change, "Changing the support \"" + previous.Name + "\"");
        if (result.Cancelled)
            return;
        if (!result.Succeeded)
        {
            Failed("Saving the support", result);
            return;
        }
        ShowList();
        ShellWindow.Current?.Notify("\"" + name + "\" saved in the project. Save the project to write the file.");
    }

    // Removes the support being edited, after a confirmation, with the layouts and the results that depend on it
    // once the dependents dialog is confirmed.
    private async void RemoveSupport_Click(object sender, RoutedEventArgs e)
    {
        SupportItem? support = _editing;
        if (support == null || _working || Session.IsReadOnly)
            return;
        bool accepted = await Notice.ConfirmAsync(XamlRoot, "Remove support?",
            "The support \"" + support.Name + "\" and its exclusion zones are removed from the project.", "Remove");
        if (!accepted)
            return;
        _working = true;
        try
        {
            SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => SupportStore.Remove(editor, support.Id, confirm), Native.KindFrame, support.Id,
                DependentsChange.Remove, "Removing the support \"" + support.Name + "\"");
            if (result.Cancelled)
                return;
            if (!result.Succeeded)
            {
                Failed("Removal of the support", result);
                return;
            }
            ShowList();
        }
        finally
        {
            _working = false;
        }
    }

    private static void Failed(string operation, SessionResult result)
    {
        Notice.Error(operation, result.Reason, result.Unchanged, "Correct the value and try again.");
    }

    // ---- the shape and its preview ----

    // The shape panel raises SpecChanged for each change of its fields: the preview and the SVG row follow it.
    private void Shape_SpecChanged(object? sender, EventArgs e)
    {
        RefreshShape();
    }

    // Shows the SVG row for a free silhouette, and redraws the preview, from the shape panel.
    private void RefreshShape()
    {
        if (SupportShape == null || FreeSvgPanel == null || SvgNameText == null || SupportOutline == null || ProblemBar == null)
            return;
        ShapeSpec spec = SupportShape.Spec;
        FreeSvgPanel.Visibility = Show(spec.Shape == FreeSilhouette);
        SvgNameText.Text = _polyline == null ? NoFileChosen : "Outline kept from the project (" + _polyline.Length / 2 + " points)";
        RedrawPreview(spec);
    }

    // Reading an SVG file is not part of this version: a free silhouette keeps the polyline of the project file.
    private void ChooseSvg_Click(object sender, RoutedEventArgs e)
    {
        Notice.Error("Choosing an SVG file", "Reading an SVG file is not available in this version.",
                     "The outline is unchanged.", "A free silhouette keeps the outline stored in the project file.");
    }

    // Draws the outline of the support, as the shape module resolves it, in the preview square, then its exclusion
    // zones. A value the module refuses is shown by its field and reason, and nothing is drawn for the outline.
    private void RedrawPreview(ShapeSpec spec)
    {
        double[]? outline = SupportStore.Resolve(spec, _polyline, out string? problem);
        SupportOutline.Points = outline == null ? new PointCollection() : SupportPoints.Fit(outline, PreviewSize) ?? new PointCollection();
        SupportOutline.Visibility = Show(outline != null);
        FreeShapeText.Visibility = Show(spec.Shape == FreeSilhouette && _polyline == null);
        DrawZones(outline);
        if (outline != null)
            problem = SupportStore.Validate(SupportStore.FrameParams(NameBox.Text, _editing?.Background, spec, _polyline, _zones));
        ShowProblem(problem);
    }

    private void ShowProblem(string? problem)
    {
        ProblemBar.IsOpen = problem != null;
        ProblemBar.Message = problem ?? string.Empty;
    }

    // Draws each zone as its resolved outline, at its position, at the scale of the preview. The zones are redrawn
    // whenever one moves, so that the hit areas follow them.
    private void DrawZones(double[]? host)
    {
        foreach (DrawnZone drawn in _drawnZones)
            SupportPreview.Children.Remove(drawn.Polygon);
        _drawnZones.Clear();
        if (host == null)
            return;

        Rect box = SupportPoints.Bounds(host);
        double extent = Math.Max(box.Width, box.Height);
        if (extent <= 0)
            return;
        double scale = PreviewSize / extent;
        double centre = PreviewSize / 2;
        foreach (ZoneItem zone in _zones)
        {
            double[]? shape = SupportStore.Resolve(zone.Spec, zone.Polyline, out _);
            if (shape == null)
                continue;
            PointCollection points = SupportPoints.Place(shape, zone.X, zone.Y, scale, centre);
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
                Stroke = new SolidColorBrush(ExclusionColor),
                StrokeThickness = ExclusionThickness,
                StrokeDashArray = new DoubleCollection { 4, 3 },
                Fill = new SolidColorBrush(ExclusionFill),
            };
            SupportPreview.Children.Add(polygon);
            _drawnZones.Add(new DrawnZone(polygon, zone, new Rect(minX, minY, maxX - minX, maxY - minY), scale));
        }
    }

    // ---- the exclusion zones ----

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
            ZoneSupportBox.ItemsSource = _supports.Where(support => !support.Is3D).ToList();
            ZoneSupportBox.SelectedItem = zone.SupportId == 0
                ? null
                : _supports.FirstOrDefault(support => support.Id == zone.SupportId);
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

    // The rows were moved by the person: the zones are stored in the order of the list.
    private void ZoneList_DragItemsCompleted(ListViewBase sender, DragItemsCompletedEventArgs args)
    {
        RedrawPreview(SupportShape.Spec);
    }

    // The support whose shape the zone takes is chosen in the list: the zone copies its shape.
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

    // A new zone is a 20 mm circle at the centre of the support; its shape can be replaced by the shape of a support.
    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        ZoneItem zone = new ZoneItem(0, new ShapeSpec("Circle", 20, 20, new ShapeDetails()), null, 0, 0);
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
        if (Session.IsReadOnly)
            return;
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
