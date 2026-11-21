using System.Collections.Generic;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the job; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ImageBox.ItemsSource = SampleData.ImageRows.Select(image => image.Name).ToList();
        SupportBox.ItemsSource = SampleData.SupportRows.Where(support => !support.Is3D).Select(support => support.Name).ToList();
        SpoolPicker.ItemsSource = SampleData.Spools;
        foreach (SpoolRow spool in SampleData.Spools.Take(2))
            SpoolPicker.SelectedItems.Add(spool);
        ImageBox.SelectedIndex = 0;
        SupportBox.SelectedIndex = 0; // lists the layouts of this support
        UpdateVectorPanel();
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    private void OnModeChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateVectorPanel();
    }

    // The fill pattern options only apply to the vector / solid mode.
    private void UpdateVectorPanel()
    {
        if (VectorPanel == null || ModeBox == null)
            return;
        VectorPanel.Visibility = ModeBox.SelectedIndex == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        // Only the nail layouts of the chosen support can be used with it.
        string support = SupportBox.SelectedItem as string ?? string.Empty;
        List<string> layouts = SampleData.LayoutRows.Where(layout => layout.Support == support)
            .Select(layout => layout.Name).ToList();
        LayoutBox.ItemsSource = layouts;
        if (layouts.Count > 0)
            LayoutBox.SelectedIndex = 0;
        UpdateJob();
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
    }

    private void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
    }

    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
    }

    // Shows the job built from the four choices, and whether it can start.
    private void UpdateJob()
    {
        if (ImageBox == null || SupportBox == null || LayoutBox == null || SpoolPicker == null)
            return;

        string? image = ImageBox.SelectedItem as string;
        string? support = SupportBox.SelectedItem as string;
        string? layout = LayoutBox.SelectedItem as string;
        List<string> spools = SpoolPicker.SelectedItems.OfType<SpoolRow>().Select(spool => spool.Name).ToList();

        SourceText.Text = image ?? "No image chosen";

        List<string> missing = new List<string>();
        if (image == null)
            missing.Add("an image");
        if (layout == null)
            missing.Add("a nail layout for this support");
        if (spools.Count == 0)
            missing.Add("at least one spool");

        bool ready = missing.Count == 0;
        StartButton.IsEnabled = ready;
        ReadyText.Text = ready ? "Ready to compute." : "Missing: " + string.Join(", ", missing) + ".";
        JobText.Text = ready
            ? "Job: " + image + " on " + support + ", with " + layout + " and " + string.Join(", ", spools) + "."
            : "Choose the image, the support, the nail layout and the spools to build the job.";

        LayoutRow? row = SampleData.LayoutRows.FirstOrDefault(candidate => candidate.Name == layout);
        NailsText.Text = row == null
            ? "Nails: from the nail layout."
            : "Nails: " + row.Count + ", from " + row.Name + ".";
    }

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 32 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 28;
        ParamsColumn.Width = twoColumns ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        Grid.SetColumn(ParamsPanel, twoColumns ? 1 : 0);
        Grid.SetRow(ParamsPanel, twoColumns ? 0 : 1);
    }
}
