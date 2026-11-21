using System.Collections.Generic;
using System.Collections.Specialized;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the job; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    // Edit of the image for this job only. It resets when the image or the support changes.
    private ImageEdit _jobEdit = ImageEdit.None;

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SampleData.Images.CollectionChanged += Images_CollectionChanged;
        SupportBox.ItemsSource = SampleData.SupportRows.Where(support => !support.Is3D).Select(support => support.Name).ToList();
        SpoolPicker.ItemsSource = SampleData.Spools;
        foreach (SpoolRow spool in SampleData.Spools.Take(2))
            SpoolPicker.SelectedItems.Add(spool);
        RefreshImages();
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

    private void Images_CollectionChanged(object? sender, NotifyCollectionChangedEventArgs e)
    {
        RefreshImages();
    }

    // Keeps the chosen image when it is still in the project; otherwise takes the first one.
    private void RefreshImages()
    {
        string? previous = ImageBox.SelectedItem as string;
        List<string> names = SampleData.Images.Select(image => image.Name).ToList();
        ImageBox.ItemsSource = names;
        if (previous != null && names.Contains(previous))
            ImageBox.SelectedItem = previous;
        else if (names.Count > 0)
            ImageBox.SelectedIndex = 0;
        UpdateJob();
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        _jobEdit = ImageEdit.None;
        UpdateJob();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        // Only the nail layouts of the chosen support can be used with it.
        _jobEdit = ImageEdit.None;
        string support = SupportBox.SelectedItem as string ?? string.Empty;
        List<string> layouts = SampleData.LayoutRows.Where(layout => layout.Support == support)
            .Select(layout => layout.Name).ToList();
        LayoutBox.ItemsSource = layouts;
        if (layouts.Count > 0)
            LayoutBox.SelectedIndex = 0;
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

    // Opens the editor for this job: the fit to the support and the adjustments. The imported image is not changed.
    private void EditJob_Click(object sender, RoutedEventArgs e)
    {
        string? image = ImageBox.SelectedItem as string;
        SupportRow? support = SelectedSupport();
        if (image == null || support == null)
            return;
        ImageEditorWindow editor = new ImageEditorWindow(ImageEditorMode.Job, image, support, _jobEdit,
            edit =>
            {
                _jobEdit = edit;
                UpdateJob();
            });
        editor.Activate();
    }

    private SupportRow? SelectedSupport()
    {
        string? name = SupportBox.SelectedItem as string;
        return SampleData.SupportRows.FirstOrDefault(support => support.Name == name);
    }

    // Shows the job built from the choices, and whether it can start.
    private void UpdateJob()
    {
        if (ImageBox == null || SupportBox == null || LayoutBox == null || SpoolPicker == null
            || SourceText == null || EditJobButton == null)
            return;

        string? image = ImageBox.SelectedItem as string;
        string? support = SupportBox.SelectedItem as string;
        string? layout = LayoutBox.SelectedItem as string;
        List<string> spools = SpoolPicker.SelectedItems.OfType<SpoolRow>().Select(spool => spool.Name).ToList();

        SourceText.Text = image == null ? "No image chosen" : image + ", " + _jobEdit.Summary + ".";
        EditJobButton.IsEnabled = image != null && SelectedSupport() != null;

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
