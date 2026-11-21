using System;
using System.Collections.ObjectModel;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class LayoutsPage : Page
{
    private const double PreviewSize = 240;

    // Same order as the radio buttons of the placement.
    private static readonly string[] Placements =
    {
        "Evenly along the outline",
        "Along the strong edges of the image",
        "Denser where the image is darker",
        "In a structured inner mesh",
    };

    // The layout the editor shows; null before the first one is opened.
    private LayoutRow? _editing;

    // True while the slider and the field of the nail count set each other.
    private bool _syncingCount;

    public LayoutsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        LayoutList.ItemsSource = SampleData.LayoutRows;

        // Maximum first: the minimum of 100 is above a slider's default maximum of 10.
        NailCountSlider.Maximum = 500;
        NailCountSlider.Minimum = 100;
        NailCountBox.Value = 200;

        PlacementIcon0.Data = PlacementIcons.Draw(0);
        PlacementIcon1.Data = PlacementIcons.Draw(1);
        PlacementIcon2.Data = PlacementIcons.Draw(2);
        PlacementIcon3.Data = PlacementIcons.Draw(3);

        ShowList();
    }

    private void LayoutList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is LayoutRow layout)
            OpenEditor(layout);
    }

    private void AddLayout_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Shows the settings, the zones and the nails of the layout, or those of a new layout (a circle).
    private void OpenEditor(LayoutRow? layout)
    {
        _editing = layout ?? new LayoutRow(
            "New layout",
            "Circle",
            200,
            Placements[0],
            1.2,
            new ObservableCollection<string>(),
            new ObservableCollection<NailEntry>());

        EditorTitle.Text = _editing.Name;
        NameBox.Text = _editing.Name;
        NailShapePanel.SetSpec(new ShapeSpec(_editing.Shape, LayoutRow.FrameMm, LayoutRow.FrameMm, new ShapeDetails()));
        NailCountBox.Value = _editing.Count;
        NailDiameterBox.Value = _editing.DiameterMm;
        PlacementRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Placements, _editing.Placement));
        ZoneList.ItemsSource = _editing.Zones;
        NailTable.ItemsSource = _editing.Nails;
        NoNailsText.Visibility = _editing.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        AddLayoutButton.Visibility = layout == null ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar fixed under the title.
    private void ShowList()
    {
        EditorBar.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
    }

    // The slider and the field show the same number of nails. The slider stops at its ends; the field goes further.
    private void NailCountSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_syncingCount || NailCountBox == null)
            return;
        _syncingCount = true;
        NailCountBox.Value = Math.Round(e.NewValue);
        _syncingCount = false;
    }

    private void NailCountBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingCount || NailCountSlider == null || double.IsNaN(args.NewValue))
            return;
        _syncingCount = true;
        NailCountSlider.Value = Math.Clamp(args.NewValue, NailCountSlider.Minimum, NailCountSlider.Maximum);
        _syncingCount = false;
    }

    private int NailCount()
    {
        return double.IsNaN(NailCountBox.Value) ? 200 : (int)Math.Round(NailCountBox.Value);
    }

    // The shape panel changed (shape or details): the preview of the nail path follows it.
    private void NailShape_SpecChanged(object sender, EventArgs e)
    {
        RedrawPreview();
    }

    // A nail value changed in the table: the preview follows it.
    private void Nail_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        RedrawPreview();
    }

    // A new layout joins the list, with the values of the editor. Its nails and zones are the ones edited for it.
    private void AddToProject_Click(object sender, RoutedEventArgs e)
    {
        if (_editing == null || SampleData.LayoutRows.Contains(_editing))
            return;
        string name = string.IsNullOrWhiteSpace(NameBox.Text) ? "New layout" : NameBox.Text.Trim();
        string shape = NailShapePanel.Shape;
        string placement = Placements[Math.Max(0, PlacementRadios.SelectedIndex)];
        SampleData.LayoutRows.Add(new LayoutRow(name, shape, NailCount(), placement, NailDiameterBox.Value,
            _editing.Zones, _editing.Nails));
        ShowList();
    }

    private void AddNail_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow layout)
            return;
        int id = layout.Nails.Count == 0 ? 1 : layout.Nails.Max(nail => nail.Id) + 1;
        layout.Nails.Add(new NailEntry(id, 0, 0, string.Empty));
        NoNailsText.Visibility = Visibility.Collapsed;
        RedrawPreview();
    }

    private void RemoveNail_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow layout || (sender as FrameworkElement)?.DataContext is not NailEntry nail)
            return;
        layout.Nails.Remove(nail);
        NoNailsText.Visibility = layout.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
    }

    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow layout)
            return;
        layout.Zones.Add("Zone " + (layout.Zones.Count + 1) + ": circle, 20 mm, centre");
    }

    private void RemoveZone_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is LayoutRow layout && ZoneList.SelectedIndex >= 0)
            layout.Zones.RemoveAt(ZoneList.SelectedIndex);
    }

    private void MoveZoneUp_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is LayoutRow layout && ZoneList.SelectedIndex > 0)
        {
            int index = ZoneList.SelectedIndex;
            layout.Zones.Move(index, index - 1);
            ZoneList.SelectedIndex = index - 1;
        }
    }

    private void MoveZoneDown_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is LayoutRow layout && ZoneList.SelectedIndex >= 0 && ZoneList.SelectedIndex < layout.Zones.Count - 1)
        {
            int index = ZoneList.SelectedIndex;
            layout.Zones.Move(index, index + 1);
            ZoneList.SelectedIndex = index + 1;
        }
    }

    // Draws the nail path (dashed) and the nails on it, in the 200 × 200 mm frame. The support is not drawn here.
    // The path takes the details of the panel: a regular polygon has the number of sides the panel gives.
    private void RedrawPreview()
    {
        if (PreviewPath == null || NailShapePanel == null || PreviewNails == null || PreviewHint == null)
            return;

        ShapeSpec spec = NailShapePanel.Spec;
        ObservableCollection<NailEntry> nails = _editing?.Nails ?? new ObservableCollection<NailEntry>();
        PointCollection? path = ShapeOutline.Points(spec.Shape, LayoutRow.FrameMm, LayoutRow.FrameMm, PreviewSize, spec.Details);
        PreviewPath.Points = path ?? new PointCollection();
        PreviewNails.Data = Previews.NailDots(LayoutRow.FrameMm, LayoutRow.FrameMm, nails, PreviewSize);

        PreviewHint.Text = path == null
            ? "No preview for a free silhouette: it is imported from an SVG file."
            : nails.Count == 0
                ? "No nails yet. Add nails in the table, or generate them."
                : nails.Count + " nails in the 200 × 200 mm frame.";
    }
}
