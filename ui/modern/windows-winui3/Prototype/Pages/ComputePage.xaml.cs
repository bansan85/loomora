using System;
using System.Collections.Generic;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Color = Windows.UI.Color;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the job; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    // Edit of the image for this job only. It resets when the image or the layout changes.
    private ImageEdit _jobEdit = ImageEdit.None;

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ImageBox.ItemsSource = SampleData.Images;
        SupportBox.ItemsSource = SampleData.SupportRows.Where(support => !support.Is3D).ToList();
        LayoutBox.ItemsSource = SampleData.LayoutRows;
        SpoolPicker.ItemsSource = SampleData.Spools;
        foreach (SpoolRow spool in SampleData.Spools.Take(2))
            SpoolPicker.SelectedItems.Add(spool);
        ImageBox.SelectedIndex = 0;
        SupportBox.SelectedIndex = 0;
        LayoutBox.SelectedIndex = 0;
        UpdatePictureType();
        UpdateFillPattern();
        UpdateAlgorithm();
        UpdateEngine();
        UpdateLayer();
        UpdateCompare();
        UpdateSaveResult();
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    private ImageRow? SelectedImage => ImageBox.SelectedItem as ImageRow;

    private LayoutRow? SelectedLayout => LayoutBox.SelectedItem as LayoutRow;

    // The handlers below also run while the page is parsed, before the named fields are set: they wait for it.
    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ImageBox == null || PictureTypeRadios == null)
            return;
        _jobEdit = ImageEdit.None;
        // The picture type follows the image; the person can change it afterwards.
        if (SelectedImage is ImageRow image)
            PictureTypeRadios.SelectedIndex = image.IsSolid ? 0 : 1;
        UpdatePictureType();
    }

    private void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
    }

    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateJob();
        UpdateColours();
    }

    // Save result needs a name.
    private void ResultName_TextChanged(object sender, TextChangedEventArgs e)
    {
        UpdateSaveResult();
    }

    private void UpdateSaveResult()
    {
        if (SaveResultButton == null || ResultNameBox == null)
            return;
        SaveResultButton.IsEnabled = !string.IsNullOrWhiteSpace(ResultNameBox.Text);
    }

    // The support colour is derived from the chosen spools, and the target palette is the support then the spools.
    // Read-only: nothing is applied to an image.
    private void UpdateColours()
    {
        if (SupportColourText == null || PaletteRow == null || SpoolPicker == null)
            return;

        List<Color> spools = SpoolPicker.SelectedItems.OfType<SpoolRow>()
            .Select(spool => PaletteMapper.FromHex(spool.Hex)).ToList();
        PaletteRow.Children.Clear();
        if (spools.Count == 0)
        {
            SupportColourText.Text = "Support colour: choose at least one spool.";
            return;
        }

        Color support = PaletteMapper.DeriveSupport(spools);
        SupportColourText.Text = "Support colour: " + (support.R == 0 ? "Black" : "White") + ", derived from the spools";
        foreach (Color colour in PaletteMapper.TargetPalette(support, spools))
        {
            string hex = "#" + colour.R.ToString("X2") + colour.G.ToString("X2") + colour.B.ToString("X2");
            Border swatch = new Border
            {
                Width = 22,
                Height = 22,
                CornerRadius = new CornerRadius(4),
                BorderThickness = new Thickness(1),
                BorderBrush = new SolidColorBrush(Color.FromArgb(255, 128, 128, 128)),
                Background = new SolidColorBrush(colour),
            };
            AutomationProperties.SetName(swatch, hex);
            PaletteRow.Children.Add(swatch);
        }
    }

    private void PictureType_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePictureType();
    }

    private void FillPattern_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateFillPattern();
    }

    // Solid shapes show the fill patterns; photographs show the algorithms.
    private void UpdatePictureType()
    {
        if (PictureTypeRadios == null || FillPanel == null || PhotoPanel == null || AlgorithmParamsPanel == null)
            return;
        bool solid = PictureTypeRadios.SelectedIndex == 0;
        FillPanel.Visibility = Show(solid);
        PhotoPanel.Visibility = Show(!solid);
        AlgorithmParamsPanel.Visibility = Show(!solid);
        UpdateJob();
        UpdateColours();
    }

    // Each fill pattern shows its own parameters: hatching the angle and step, polygonal patterns the shape and
    // the cell size. Triangulation and Eulerian path have no parameter, only a hint.
    private void UpdateFillPattern()
    {
        if (FillPatternRadios == null || HatchPanel == null || PolygonPanel == null
            || TriangulationHint == null || EulerianHint == null)
            return;
        int pattern = FillPatternRadios.SelectedIndex;
        HatchPanel.Visibility = Show(pattern == 0);
        TriangulationHint.Visibility = Show(pattern == 1);
        PolygonPanel.Visibility = Show(pattern == 2);
        EulerianHint.Visibility = Show(pattern == 3);
    }

    // The parameters of the chosen algorithm. Greedy has none beyond the seed.
    private void AlgorithmBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateAlgorithm();
    }

    private void UpdateAlgorithm()
    {
        if (AlgorithmBox == null || GreedyParamsHint == null || LeastSquaresParams == null || MetaheuristicParams == null)
            return;
        int algorithm = AlgorithmBox.SelectedIndex;
        GreedyParamsHint.Visibility = Show(algorithm == 0);
        LeastSquaresParams.Visibility = Show(algorithm == 1);
        MetaheuristicParams.Visibility = Show(algorithm == 2);
    }

    // The engine is chosen, but this prototype has no GPU: the line says what runs.
    private void EngineBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateEngine();
    }

    private void UpdateEngine()
    {
        if (EngineBox == null || EngineText == null)
            return;
        string used = EngineBox.SelectedIndex switch
        {
            0 => "CPU (no GPU in this prototype)",
            2 => "GPU not available: CPU used",
            _ => "CPU",
        };
        EngineText.Text = "Engine used: " + used;
    }

    private static Visibility Show(bool visible)
    {
        return visible ? Visibility.Visible : Visibility.Collapsed;
    }

    // The layer slider runs from 0 to the number of lines.
    private void LinesBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        UpdateLayer();
    }

    private void LayerSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        UpdateLayer();
    }

    private void UpdateLayer()
    {
        if (LinesBox == null || LayerSlider == null || LayerText == null)
            return;
        double total = double.IsNaN(LinesBox.Value) ? 0 : Math.Max(0, Math.Round(LinesBox.Value));
        LayerSlider.Maximum = total;
        LayerText.Text = "Layer " + Math.Round(LayerSlider.Value) + " of " + total + ", nothing is computed.";
    }

    // Comparing shows the sequential and the interleaved previews side by side.
    private void CompareCheck_Click(object sender, RoutedEventArgs e)
    {
        UpdateCompare();
    }

    private void UpdateCompare()
    {
        if (CompareCheck == null || SinglePreview == null || ComparePreviews == null)
            return;
        bool compare = CompareCheck.IsChecked == true;
        SinglePreview.Visibility = Show(!compare);
        ComparePreviews.Visibility = Show(compare);
    }

    // Opens the editor for this job: the fit to the support and the adjustments. The imported image is not changed.
    private void EditJob_Click(object sender, RoutedEventArgs e)
    {
        ImageRow? image = SelectedImage;
        SupportRow? support = SelectedSupport();
        if (image == null || support == null)
            return;
        ImageEditorWindow editor = new ImageEditorWindow(ImageEditorMode.Job, image.Name, support, _jobEdit,
            edit =>
            {
                _jobEdit = edit;
                UpdateJob();
            });
        editor.Activate();
    }

    // The support is the one chosen for the job.
    private SupportRow? SelectedSupport()
    {
        return SupportBox?.SelectedItem as SupportRow;
    }

    // Shows the job built from the choices, and whether it can start.
    private void UpdateJob()
    {
        if (ImageBox == null || SupportBox == null || LayoutBox == null || SpoolPicker == null || PictureTypeRadios == null
            || SourceText == null || EditJobButton == null || NailsText == null)
            return;

        ImageRow? image = SelectedImage;
        SupportRow? support = SelectedSupport();
        LayoutRow? layout = SelectedLayout;
        List<string> spools = SpoolPicker.SelectedItems.OfType<SpoolRow>().Select(spool => spool.Name).ToList();

        SourceText.Text = image == null ? "No image chosen" : image.Name + ", " + _jobEdit.Summary + ".";
        EditJobButton.IsEnabled = image != null && support != null;

        List<string> missing = new List<string>();
        if (image == null)
            missing.Add("an image");
        if (support == null)
            missing.Add("a support");
        if (layout == null)
            missing.Add("a nail layout");
        if (spools.Count == 0)
            missing.Add("at least one spool");

        bool ready = missing.Count == 0;
        StartButton.IsEnabled = ready;
        ReadyText.Text = ready ? "Ready to compute." : "Missing: " + string.Join(", ", missing) + ".";

        string type = PictureTypeRadios.SelectedIndex == 0 ? "solid shapes" : "photograph";
        JobText.Text = ready
            ? "Job: " + (image?.Name ?? string.Empty) + " (" + type + ") on " + (support?.Name ?? string.Empty)
              + " with " + (layout?.Name ?? string.Empty) + ", and " + string.Join(", ", spools) + "."
            : "Choose the image, the support, the nail layout and the spools to build the job.";

        NailsText.Text = layout == null || support == null
            ? "Nails: from the nail layout, on the support."
            : "Nails: " + layout.Count + " on " + support.Name + ".";
    }

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 32 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 28;
        ParamsColumn.Width = twoColumns ? new Microsoft.UI.Xaml.GridLength(1, Microsoft.UI.Xaml.GridUnitType.Star) : new Microsoft.UI.Xaml.GridLength(0);
        Grid.SetColumn(ParamsPanel, twoColumns ? 1 : 0);
        Grid.SetRow(ParamsPanel, twoColumns ? 0 : 1);
    }
}
