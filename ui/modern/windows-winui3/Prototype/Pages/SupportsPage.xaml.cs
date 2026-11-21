using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    private const double PreviewSize = 240;
    private const string FreeSilhouette = "Free silhouette";
    private const string NoFileChosen = "No file chosen";

    // The placeholder file name the picker keeps: the prototype reads no SVG file.
    private const string SampleSvgName = "Sample silhouette.svg";

    // The name of the SVG file chosen for the free silhouette being edited (null when none is chosen).
    private string? _svgName;

    public SupportsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportList.ItemsSource = SampleData.SupportRows;
        SupportShape.SpecChanged += Shape_SpecChanged;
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
        Shape2DPanel.Visibility = Show(!is3D);
        Shape3DPanel.Visibility = Show(is3D);
        _svgName = null;
        SupportShape.SetSpec(new ShapeSpec(support?.Shape ?? "Circle", support?.WidthMm ?? 200, support?.HeightMm ?? 200,
            new ShapeDetails()));
        RemoveButton.Visibility = Show(support != null);
        SaveButton.Content = support == null ? "Add to project" : "Save changes";
        PreviewPanel.Visibility = Show(!is3D);
        RefreshShape();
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

    // The shape panel raises SpecChanged for each change of its fields: the preview and the SVG row follow it.
    private void Shape_SpecChanged(object? sender, EventArgs e)
    {
        RefreshShape();
    }

    // Shows the SVG row for a free silhouette, and redraws the preview, from the shape panel.
    private void RefreshShape()
    {
        if (SupportShape == null || FreeSvgPanel == null || SvgNameText == null || SupportOutline == null)
            return;
        ShapeSpec spec = SupportShape.Spec;
        FreeSvgPanel.Visibility = Show(spec.Shape == FreeSilhouette);
        SvgNameText.Text = _svgName ?? NoFileChosen;
        RedrawPreview(spec);
    }

    // The picker is a placeholder: the prototype reads no file and only keeps a sample name.
    private void ChooseSvg_Click(object sender, RoutedEventArgs e)
    {
        _svgName = SampleSvgName;
        RefreshShape();
    }

    // Draws the outline of the support in the preview square. A free silhouette has no outline here.
    private void RedrawPreview(ShapeSpec spec)
    {
        if (spec.WidthMm <= 0 || spec.HeightMm <= 0)
            return;
        PointCollection? outline = ShapeOutline.Points(spec.Shape, spec.WidthMm, spec.HeightMm, PreviewSize, spec.Details);
        SupportOutline.Visibility = Show(outline != null);
        FreeShapeText.Visibility = Show(spec.Shape == FreeSilhouette);
        if (outline != null)
            SupportOutline.Points = outline;
    }

    private static Visibility Show(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }
}
