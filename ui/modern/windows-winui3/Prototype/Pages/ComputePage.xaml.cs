using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Content width from which the parameters sit beside the preview; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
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
