using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    private const double PreviewSize = 240;

    public SupportsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportList.ItemsSource = SampleData.SupportRows;
        ShowList();
    }

    private void SupportList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SupportRow support)
            OpenEditor(support);
    }

    private void AddSupport_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Fills the editor with the support, or with a new 200 mm circle when no support is given.
    private void OpenEditor(SupportRow? support)
    {
        bool is3D = support?.Is3D ?? false;
        EditorTitle.Text = support?.Name ?? "New support";
        NameBox.Text = support?.Name ?? "New support";
        KindRadios.SelectedIndex = is3D ? 1 : 0;
        PlannedBar.IsOpen = is3D;
        Shape2DPanel.Visibility = is3D ? Visibility.Collapsed : Visibility.Visible;
        Shape3DPanel.Visibility = is3D ? Visibility.Visible : Visibility.Collapsed;
        Pickers.Select(ShapeBox, support?.Shape ?? "Circle");
        WidthBox.Value = support?.WidthMm ?? 200;
        HeightBox.Value = support?.HeightMm ?? 200;
        RemoveButton.Visibility = support == null ? Visibility.Collapsed : Visibility.Visible;
        SaveButton.Content = support == null ? "Add to project" : "Save changes";
        PreviewPanel.Visibility = is3D ? Visibility.Collapsed : Visibility.Visible;
        RedrawPreview(CurrentShape(), WidthBox.Value, HeightBox.Value);
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar and preview fixed under the title.
    private void ShowList()
    {
        EditorBar.Visibility = Visibility.Collapsed;
        PreviewPanel.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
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
        PointCollection? outline = ShapeOutline.Points(shape, widthMm, heightMm, PreviewSize);
        SupportOutline.Visibility = outline == null ? Visibility.Collapsed : Visibility.Visible;
        FreeShapeText.Visibility = outline == null ? Visibility.Visible : Visibility.Collapsed;
        if (outline != null)
            SupportOutline.Points = outline;
    }
}
