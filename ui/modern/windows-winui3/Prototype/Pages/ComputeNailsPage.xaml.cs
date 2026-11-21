using System;
using System.Linq;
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

    // Entry of the layout list that creates a layout from the name typed below it.
    private const string NewLayout = "New layout";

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
        FillLists();

        // Attached after InitializeComponent: the initial selection must not run the handler before the panels exist.
        PlacementRadios.SelectionChanged += PlacementRadios_SelectionChanged;
        UpdatePlacement();
    }

    // The layouts change when the Nail layouts page adds one, so the list is refilled each time the page shows.
    // The chosen layout is kept when it still exists.
    private void FillLists()
    {
        if (SupportBox.SelectedIndex < 0)
            SupportBox.SelectedIndex = 0;
        if (ImageBox.SelectedIndex < 0)
            ImageBox.SelectedIndex = 0;

        string? previous = LayoutBox.SelectedItem as string;
        string[] names = SampleData.LayoutRows.Select(layout => layout.Name).Append(NewLayout).ToArray();
        LayoutBox.ItemsSource = names;
        LayoutBox.SelectedItem = previous != null && names.Contains(previous) ? previous : names[0];
    }

    private void PlacementRadios_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdatePlacement();
    }

    // Shows the parameters of the chosen placement only. The even placement takes no image.
    private void UpdatePlacement()
    {
        int placement = PlacementRadios.SelectedIndex;
        EvenlyPanel.Visibility = VisibilityOf(placement == EvenlyIndex);
        EdgesPanel.Visibility = VisibilityOf(placement == EdgesIndex);
        DensityPanel.Visibility = VisibilityOf(placement == DensityIndex);
        MeshPanel.Visibility = VisibilityOf(placement == MeshIndex);
        ImageBox.IsEnabled = placement != EvenlyIndex;
    }

    private static Visibility VisibilityOf(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }

    private void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        NewLayoutNameBox.Visibility = LayoutBox.SelectedItem as string == NewLayout
            ? Visibility.Visible
            : Visibility.Collapsed;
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
        double value = double.IsNaN(NailCountBox.Value) ? NailCountSlider.Value : NailCountBox.Value;
        return Math.Max(1, (int)Math.Round(value));
    }

    private string LayoutName()
    {
        if (LayoutBox.SelectedItem as string != NewLayout)
            return LayoutBox.SelectedItem as string ?? NewLayout;
        string typed = NewLayoutNameBox.Text.Trim();
        return typed.Length > 0 ? typed : NewLayout;
    }

    // Nothing is computed: the nails are only counted, and the project is marked as changed.
    private void Generate_Click(object sender, RoutedEventArgs e)
    {
        int count = NailCount();
        string layout = LayoutName();
        ProjectState.MarkDirty();
        ShellWindow.Current?.Notify(count + " nails generated into layout " + layout + ". Nothing is computed in this prototype.");
    }
}
