using System;
using System.Collections.ObjectModel;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class LayoutsPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    private const double PreviewSize = 240;

    private const double NailDotSize = 5;

    // Same order as the radio buttons of the placement.
    private static readonly string[] Placements =
    {
        "Evenly along the outline",
        "Along the strong edges of the image",
        "Denser where the image is darker",
        "In a structured inner mesh",
    };

    public LayoutsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportBox.ItemsSource = SampleData.SupportRows.Where(support => !support.Is3D).Select(support => support.Name).ToList();
        LayoutList.ItemsSource = SampleData.LayoutRows;

        // Maximum first: the minimum of 100 is above a slider's default maximum of 10.
        NailCountSlider.Maximum = 500;
        NailCountSlider.Minimum = 100;
        NailCountSlider.Value = 200;

        LayoutList.SelectedIndex = 0;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    private LayoutRow? SelectedLayout => LayoutList.SelectedItem as LayoutRow;

    // Shows the settings, the zones and the nails of the selected layout.
    private void LayoutList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (LayoutList.SelectedItem is not LayoutRow layout)
            return;
        NameBox.Text = layout.Name;
        Pickers.Select(SupportBox, layout.Support);
        Pickers.Select(NailShapeBox, layout.Shape);
        NailCountSlider.Value = layout.Count;
        NailDiameterBox.Value = layout.DiameterMm;
        PlacementRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Placements, layout.Placement));
        ZoneList.ItemsSource = layout.Zones;
        NailTable.ItemsSource = layout.Nails;
        NoNailsText.Visibility = layout.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        RedrawPreview();
    }

    // A nail value changed in the table: the preview follows it.
    private void Nail_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        RedrawPreview();
    }

    private void AddNail_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is not LayoutRow layout)
            return;
        int id = layout.Nails.Count == 0 ? 1 : layout.Nails.Max(nail => nail.Id) + 1;
        layout.Nails.Add(new NailEntry(id, 0, 0, string.Empty));
        NoNailsText.Visibility = Visibility.Collapsed;
        RedrawPreview();
    }

    private void RemoveNail_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is not LayoutRow layout || (sender as FrameworkElement)?.DataContext is not NailEntry nail)
            return;
        layout.Nails.Remove(nail);
        NoNailsText.Visibility = layout.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
    }

    private void AddZone_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is not LayoutRow layout)
            return;
        layout.Zones.Add("Zone " + (layout.Zones.Count + 1) + ": circle, 20 mm, centre");
    }

    private void RemoveZone_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is LayoutRow layout && ZoneList.SelectedIndex >= 0)
            layout.Zones.RemoveAt(ZoneList.SelectedIndex);
    }

    private void MoveZoneUp_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is LayoutRow layout && ZoneList.SelectedIndex > 0)
        {
            int index = ZoneList.SelectedIndex;
            layout.Zones.Move(index, index - 1);
            ZoneList.SelectedIndex = index - 1;
        }
    }

    private void MoveZoneDown_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedLayout is LayoutRow layout && ZoneList.SelectedIndex >= 0 && ZoneList.SelectedIndex < layout.Zones.Count - 1)
        {
            int index = ZoneList.SelectedIndex;
            layout.Zones.Move(index, index + 1);
            ZoneList.SelectedIndex = index + 1;
        }
    }

    // Draws the nails of the selected layout on the outline of the chosen support, at their positions in mm.
    private void RedrawPreview()
    {
        if (PreviewOutline == null || SupportBox == null)
            return;

        SupportRow? support = SampleData.SupportRows.FirstOrDefault(candidate => candidate.Name == (SupportBox.SelectedItem as string));
        ObservableCollection<NailEntry> nails = SelectedLayout?.Nails ?? new ObservableCollection<NailEntry>();

        for (int i = LayoutPreview.Children.Count - 1; i >= 0; i--)
        {
            if (LayoutPreview.Children[i] is Ellipse)
                LayoutPreview.Children.RemoveAt(i);
        }

        if (support == null)
        {
            PreviewOutline.Points = new PointCollection();
            PreviewHint.Text = "Choose a support to preview the layout.";
            return;
        }

        PointCollection? outline = ShapeOutline.Points(support.Shape, support.WidthMm, support.HeightMm, PreviewSize);
        PreviewOutline.Points = outline ?? new PointCollection();

        Windows.Foundation.Rect box = ShapeOutline.FitBox(support.WidthMm, support.HeightMm, PreviewSize);
        foreach (NailEntry nail in nails)
        {
            double x = box.X + nail.X / support.WidthMm * box.Width;
            double y = box.Y + nail.Y / support.HeightMm * box.Height;
            Ellipse dot = new Ellipse
            {
                Width = NailDotSize,
                Height = NailDotSize,
                Fill = (Brush)Resources["NailDotBrush"],
            };
            Canvas.SetLeft(dot, x - NailDotSize / 2);
            Canvas.SetTop(dot, y - NailDotSize / 2);
            LayoutPreview.Children.Add(dot);
        }

        PreviewHint.Text = nails.Count == 0
            ? "No nails yet. Add nails in the table, or generate them."
            : nails.Count + " nails at their positions on the support.";
    }

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 32 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 24;
        ListColumn.Width = twoColumns ? new GridLength(300) : new GridLength(1, GridUnitType.Star);
        EditorColumn.Width = twoColumns ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        Grid.SetColumn(EditorPanel, twoColumns ? 1 : 0);
        Grid.SetRow(EditorPanel, twoColumns ? 0 : 1);
    }
}
