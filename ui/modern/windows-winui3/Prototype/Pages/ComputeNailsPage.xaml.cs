using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputeNailsPage : Page
{
    // Indexes of the placement radio buttons, in their order in the XAML.
    private const int EvenlyIndex = 0;
    private const int EdgesIndex = 1;
    private const int DensityIndex = 2;
    private const int MeshIndex = 3;

    // The nail count: a logarithmic scale from 5 to 100000 nails. The slider runs from 0 to 1000 on that scale.
    private const double MinNails = 5;
    private const double MaxNails = 100000;
    private const double SliderMax = 1000;

    // True while the slider and the field of the nail count set each other.
    private bool _syncingCount;

    public ComputeNailsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        Loaded += (sender, e) => FillLists();

        PlacementIcon0.Data = PlacementIcons.Draw(0);
        PlacementIcon1.Data = PlacementIcons.Draw(1);
        PlacementIcon2.Data = PlacementIcons.Draw(2);
        PlacementIcon3.Data = PlacementIcons.Draw(3);

        SupportBox.ItemsSource = SampleData.SupportRows;
        ImageBox.ItemsSource = SampleData.Images;
        NailLayoutBox.ItemsSource = SampleData.LayoutRows;
        FillLists();

        // Attached after InitializeComponent: the initial selection must not run the handler before the panels exist.
        PlacementRadios.SelectionChanged += PlacementRadios_SelectionChanged;
        UpdatePlacement();

        // The field starts at 200 nails: the slider shows the same position.
        _syncingCount = true;
        NailCountSlider.Value = PositionOf(NailCountBox.Value);
        _syncingCount = false;
    }

    // The lists change when the other pages add an image or a layout, so they are refilled each time the page shows.
    // The current choice is kept when it still exists.
    private void FillLists()
    {
        if (SupportBox.SelectedIndex < 0)
            SupportBox.SelectedIndex = 0;
        if (ImageBox.SelectedIndex < 0)
            ImageBox.SelectedIndex = 0;
        if (NailLayoutBox.SelectedIndex < 0)
            NailLayoutBox.SelectedIndex = 0;
    }

    private void PlacementRadios_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePlacement();
    }

    // Shows the parameters of the chosen placement only. The image is used by the image-based placements only, and
    // the interior is a target only for the placements that fill the support.
    private void UpdatePlacement()
    {
        int placement = PlacementRadios.SelectedIndex;
        EdgesPanel.Visibility = VisibilityOf(placement == EdgesIndex);
        DensityPanel.Visibility = VisibilityOf(placement == DensityIndex);
        MeshPanel.Visibility = VisibilityOf(placement == MeshIndex);
        ImageBox.Visibility = VisibilityOf(placement != EvenlyIndex);
        InteriorCheck.IsEnabled = placement == DensityIndex || placement == MeshIndex;
    }

    private static Visibility VisibilityOf(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }

    // The slider position for a number of nails: 0 at 5 nails, 1000 at 100000, logarithmic in between.
    private static double PositionOf(double nails)
    {
        double clamped = Math.Clamp(double.IsNaN(nails) ? MinNails : nails, MinNails, MaxNails);
        return SliderMax * Math.Log(clamped / MinNails) / Math.Log(MaxNails / MinNails);
    }

    // The number of nails for a slider position.
    private static double NailsAt(double position)
    {
        return MinNails * Math.Pow(MaxNails / MinNails, Math.Clamp(position, 0, SliderMax) / SliderMax);
    }

    private void NailCountSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_syncingCount || NailCountBox == null)
            return;
        _syncingCount = true;
        NailCountBox.Value = Math.Round(NailsAt(e.NewValue));
        _syncingCount = false;
    }

    private void NailCountBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_syncingCount || NailCountSlider == null || double.IsNaN(args.NewValue))
            return;
        _syncingCount = true;
        NailCountSlider.Value = PositionOf(args.NewValue);
        _syncingCount = false;
    }

    private int NailCount()
    {
        double value = double.IsNaN(NailCountBox.Value) ? NailsAt(NailCountSlider.Value) : NailCountBox.Value;
        return (int)Math.Round(Math.Clamp(value, MinNails, MaxNails));
    }

    // Nothing is computed: the nails are only counted, and the project is marked as changed.
    private void Generate_Click(object sender, RoutedEventArgs e)
    {
        int count = NailCount();
        string layout = (NailLayoutBox.SelectedItem as Loomora.WinUI.Prototype.LayoutRow)?.Name ?? "no layout";
        string name = ComputedNailsBox.Text.Trim();
        if (name.Length == 0)
            name = "Computed nails";
        ProjectState.MarkDirty();
        ShellWindow.Current?.Notify(count + " nails in \"" + name + "\" for the layout " + layout
            + ". Nothing is computed in this prototype.");
    }
}
