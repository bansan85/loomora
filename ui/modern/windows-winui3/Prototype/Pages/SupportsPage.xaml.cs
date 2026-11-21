using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    public SupportsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportList.ItemsSource = SampleData.SupportRows;
        SupportList.SelectedIndex = 0;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    // Shows the settings of the selected support. A 3D support shows its planned settings, all disabled.
    private void SupportList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (SupportList.SelectedItem is not SupportRow support)
            return;
        bool is3D = support.Is3D;
        NameBox.Text = support.Name;
        KindRadios.SelectedIndex = is3D ? 1 : 0;
        PlannedBar.IsOpen = is3D;
        Shape2DPanel.Visibility = is3D ? Visibility.Collapsed : Visibility.Visible;
        Shape3DPanel.Visibility = is3D ? Visibility.Visible : Visibility.Collapsed;
        Pickers.Select(ShapeBox, support.Shape);
        WidthBox.Value = support.WidthMm;
        HeightBox.Value = support.HeightMm;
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
