using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SpoolsPage : Page
{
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
        ShowList();
    }

    private void SpoolList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SpoolRow spool)
            OpenEditor(spool);
    }

    private void AddSpool_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Fills the editor with the spool (sample values, local state only), or with a new 0.3 mm black spool.
    private void OpenEditor(SpoolRow? spool)
    {
        EditorTitle.Text = spool?.Name ?? "New spool";
        NameBox.Text = spool?.Name ?? "New spool";
        Pickers.Select(ColourBox, spool?.Colour ?? "Black");
        SpoolPreview.Thread = spool?.Fill ?? Swatch.Of(NamedColours["Black"]); // after the picker: the spool's own colour
        DiameterBox.Value = spool?.Diameter ?? 0.3;
        LengthBox.Value = spool?.LengthM ?? 120;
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

    // The swatch follows the colour picked in the editor.
    private void ColourBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        string colour = (ColourBox.SelectedItem as ComboBoxItem)?.Content as string ?? string.Empty;
        if (NamedColours.TryGetValue(colour, out string? hex))
            SpoolPreview.Thread = Swatch.Of(hex);
    }
}
