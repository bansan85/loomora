using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ImagesPage : Page
{
    // Content width from which the list sits beside the editor; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    public ImagesPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ImageList.ItemsSource = SampleData.ImageRows;
        ImageList.SelectedIndex = 0;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    // Shows the settings of the selected image in the editor (sample values, local state only).
    private void ImageList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ImageList.SelectedItem is not ImageRow image)
            return;
        NameBox.Text = image.Name;
        DetectedText.Text = "Detected: " + image.Kind.ToLowerInvariant() + ".";
        CropRadios.SelectedIndex = image.Crop == "Circular" ? 0 : 1;
        Pickers.Select(CentringBox, image.Centring);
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
