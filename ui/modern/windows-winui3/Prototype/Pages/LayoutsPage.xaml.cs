using System;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class LayoutsPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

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
        // Maximum first: the minimum of 100 is above a slider's default maximum of 10.
        NailCountSlider.Maximum = 500;
        NailCountSlider.Minimum = 100;
        NailCountSlider.Value = 200;
        LayoutList.ItemsSource = SampleData.LayoutRows;
        LayoutList.SelectedIndex = 0;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    // Shows the settings and the nails of the selected layout. Only a generated layout lists its nails.
    private void LayoutList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (LayoutList.SelectedItem is not LayoutRow layout)
            return;
        NameBox.Text = layout.Name;
        Pickers.Select(SupportBox, layout.Support);
        Pickers.Select(NailShapeBox, layout.Shape);
        NailCountSlider.Value = layout.Count;
        PlacementRadios.SelectedIndex = Math.Max(0, Array.IndexOf(Placements, layout.Placement));

        NailList.ItemsSource = layout.Generated ? SampleData.Nails : Array.Empty<NailRow>();
        NailsPanel.Visibility = layout.Generated ? Visibility.Visible : Visibility.Collapsed;
        NoNailsText.Visibility = layout.Generated ? Visibility.Collapsed : Visibility.Visible;
        if (layout.Generated)
            NailList.SelectedIndex = 0;
        else
            ClearSelectedNail();
    }

    // Shows the position of the selected nail in the panel (local state, no notice).
    private void NailList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (NailList.SelectedItem is NailRow nail)
        {
            SelectedX.Text = nail.X.ToString();
            SelectedY.Text = nail.Y.ToString();
            SelectedLabel.Text = "Nail " + nail.Id.ToString();
        }
    }

    private void ClearSelectedNail()
    {
        SelectedX.Text = string.Empty;
        SelectedY.Text = string.Empty;
        SelectedLabel.Text = string.Empty;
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
