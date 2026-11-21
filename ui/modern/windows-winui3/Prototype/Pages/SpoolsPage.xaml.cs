using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SpoolsPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    // Swatch of each named colour of the list. "Custom" keeps the colour of the spool.
    private static readonly Dictionary<string, string> NamedColours = new()
    {
        ["Black"] = "#1E1E1E",
        ["White"] = "#F4F4F0",
        ["Cyan"] = "#1FA8D6",
        ["Magenta"] = "#D6236B",
        ["Yellow"] = "#F2C230",
    };

    public SpoolsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SpoolList.ItemsSource = SampleData.Spools;
        SpoolList.SelectedIndex = 0;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    // Shows the settings of the selected spool in the editor (sample values, local state only).
    private void SpoolList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (SpoolList.SelectedItem is not SpoolRow spool)
            return;
        NameBox.Text = spool.Name;
        Pickers.Select(ColourBox, spool.Colour);
        ColourSwatch.Fill = spool.Fill; // the spool's own colour, even when it is not a named one
        OpacitySlider.Value = ParsePercent(spool.Opacity);
        DiameterBox.Value = spool.Diameter;
        LengthBox.Value = spool.LengthM;
        DomainRadios.SelectedIndex = Math.Max(0, Array.IndexOf(new[] { "Exterior", "Interior", "Both" }, spool.Domain));
    }

    // The swatch follows the colour picked in the list.
    private void ColourBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        string colour = (ColourBox.SelectedItem as ComboBoxItem)?.Content as string ?? string.Empty;
        if (NamedColours.TryGetValue(colour, out string? hex))
            ColourSwatch.Fill = Swatch.Of(hex);
    }

    // "100 %" to 100.
    private static double ParsePercent(string text)
    {
        return double.TryParse(text.TrimEnd('%', ' '), out double value) ? value : 100;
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
