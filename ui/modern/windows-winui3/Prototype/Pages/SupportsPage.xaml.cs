using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    private const double PreviewSize = 240;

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
        RedrawPreview(support.Is3D ? "Box" : support.Shape, WidthBox.Value, HeightBox.Value);
    }

    // These events also fire while the page is parsed (the first selection and the first values), when the
    // named fields are not set yet: the preview waits for the page to be built.
    private void Shape_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ShapeBox == null || WidthBox == null || HeightBox == null)
            return;
        RedrawPreview(CurrentShape(), WidthBox.Value, HeightBox.Value);
    }

    private void Size_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (ShapeBox == null || WidthBox == null || HeightBox == null)
            return;
        RedrawPreview(CurrentShape(), WidthBox.Value, HeightBox.Value);
    }

    private string CurrentShape()
    {
        return (ShapeBox.SelectedItem as ComboBoxItem)?.Content as string ?? "Circle";
    }

    // Draws the outline of the support in the preview square. A free silhouette has no outline here.
    private void RedrawPreview(string shape, double widthMm, double heightMm)
    {
        if (SupportOutline == null || FreeShapeText == null || widthMm <= 0 || heightMm <= 0)
            return;
        Microsoft.UI.Xaml.Media.PointCollection? outline = ShapeOutline.Points(shape, widthMm, heightMm, PreviewSize);
        SupportOutline.Visibility = outline == null ? Visibility.Collapsed : Visibility.Visible;
        FreeShapeText.Visibility = outline == null ? Visibility.Visible : Visibility.Collapsed;
        if (outline != null)
            SupportOutline.Points = outline;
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
