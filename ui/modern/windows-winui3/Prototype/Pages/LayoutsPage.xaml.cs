using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class LayoutsPage : Page
{
    private const double PreviewSize = 240;
    private const string DefaultShape = "Circle";
    private const string DefaultPlacement = "Evenly along the outline";
    private const double DefaultDiameter = 1.2;
    private const string FreeSilhouette = "Free silhouette";
    private const string NoFile = "No file chosen";
    private const string NotMapped = "Not mapped";

    // The sample table file: its formats, and its header and rows. Nothing is read from a file.
    private static readonly string[] TableFormats = { "CSV", "TSV", "JSON" };
    private static readonly string[] TableExtensions = { "csv", "tsv", "json" };
    private static readonly string[] TableFields = { "Id", "X", "Y", "Label" };
    private static readonly string[] SampleHeader = { "number", "x_mm", "y_mm", "name" };
    private static readonly string[][] SampleRows =
    {
        new[] { "1", "100", "10", "top" },
        new[] { "2", "190", "100", "right" },
        new[] { "3", "100", "190", "bottom" },
    };

    // The sample vector image: its formats, and the points a drilling import takes (in mm).
    private static readonly string[] VectorFormats = { "SVG", "DXF" };
    private static readonly string[] VectorExtensions = { "svg", "dxf" };
    private static readonly (double X, double Y)[] SamplePoints = { (60, 60), (140, 60), (140, 140), (60, 140) };

    // The layout the editor shows: a new layout is a placeholder until it is saved.
    private LayoutRow? _editing;

    // The shape of each layout as the shape panel set it. A LayoutRow has no shape details, so the page keeps them
    // for the session (keyed by the row itself, not by its values).
    private readonly Dictionary<LayoutRow, ShapeSpec> _specs = new Dictionary<LayoutRow, ShapeSpec>(ReferenceEqualityComparer.Instance);

    // True while the slider and the field of the nail count set each other.
    private bool _syncingCount;

    public LayoutsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        LayoutList.ItemsSource = SampleData.LayoutRows;

        // Maximum first: the minimum of 100 is above a slider's default maximum of 10.
        NailCountSlider.Maximum = 500;
        NailCountSlider.Minimum = 100;
        NailCountBox.Value = 200;

        ShowList();
    }

    private void LayoutList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is LayoutRow layout)
            OpenEditor(layout);
    }

    // The remove button acts on the selected layout of the list.
    private void LayoutList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (RemoveLayoutButton != null)
            RemoveLayoutButton.IsEnabled = (sender as ListView)?.SelectedItem != null;
    }

    private void AddLayout_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Shows the shape, the nails and the settings of the layout, or those of a new layout (a circle, no nails).
    private void OpenEditor(LayoutRow? layout)
    {
        LayoutRow editing = layout ?? new LayoutRow(
            "New layout",
            DefaultShape,
            200,
            DefaultPlacement,
            DefaultDiameter,
            new ObservableCollection<string>(),
            new ObservableCollection<NailEntry>());
        _editing = editing;

        // The details the panel set for this layout; before that, the defaults of its shape.
        ShapeSpec spec = _specs.TryGetValue(editing, out ShapeSpec? known)
            ? known
            : new ShapeSpec(editing.Shape, LayoutRow.FrameMm, LayoutRow.FrameMm, new ShapeDetails());

        EditorTitle.Text = editing.Name;
        NameBox.Text = editing.Name;
        NailShapePanel.SetSpec(spec);
        NailCountBox.Value = editing.Count;
        NailDiameterBox.Value = editing.DiameterMm;
        NailTable.ItemsSource = editing.Nails;
        NoNailsText.Visibility = editing.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        SaveButton.Content = layout == null ? "Add to project" : "Save";
        OutlineFileText.Text = NoFile;
        NailsFileText.Text = NoFile;
        UpdateFreeSilhouette();
        RedrawPreview();
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar fixed under the title.
    private void ShowList()
    {
        EditorBar.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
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
        return double.IsNaN(NailCountBox.Value) ? 200 : (int)Math.Round(NailCountBox.Value);
    }

    private double DiameterValue()
    {
        return double.IsNaN(NailDiameterBox.Value) ? DefaultDiameter : NailDiameterBox.Value;
    }

    // The panel changed (shape or details): the preview of the nail path follows it.
    private void NailShape_SpecChanged(object sender, EventArgs e)
    {
        UpdateFreeSilhouette();
        RedrawPreview();
    }

    // The outline and the nails of a free silhouette come from files: their placeholders show only for that shape.
    private void UpdateFreeSilhouette()
    {
        if (FreeSilhouettePanel == null || NailShapePanel == null)
            return;
        FreeSilhouettePanel.Visibility = NailShapePanel.Shape == FreeSilhouette ? Visibility.Visible : Visibility.Collapsed;
    }

    // The files are only named here: the prototype reads no file.
    private void ChooseOutline_Click(object sender, RoutedEventArgs e) => OutlineFileText.Text = "sample-outline.svg";

    private void ChooseNails_Click(object sender, RoutedEventArgs e) => NailsFileText.Text = "sample-nails.csv";

    // A nail value changed in the table: the preview follows it.
    private void Nail_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        RedrawPreview();
    }

    // Saves the layout: a new one joins the list, an existing one is replaced by a row with the new values. Its nails
    // and zones are the ones edited in place.
    private void SaveLayout_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow editing)
            return;
        string name = string.IsNullOrWhiteSpace(NameBox.Text) ? "New layout" : NameBox.Text.Trim();
        LayoutRow saved = new LayoutRow(name, NailShapePanel.Shape, NailCount(), editing.Placement, DiameterValue(),
            editing.Zones, editing.Nails);

        int index = IndexOfRow(editing);
        _specs.Remove(editing);
        _specs[saved] = NailShapePanel.Spec;
        if (index < 0)
            SampleData.LayoutRows.Add(saved);
        else
            SampleData.LayoutRows[index] = saved;
        _editing = saved;

        ProjectState.MarkDirty();
        ShowList();
    }

    // Removes the layout selected in the list, after the confirmation of the results computed from it.
    private async void RemoveLayout_Click(object sender, RoutedEventArgs e)
    {
        if (LayoutList.SelectedItem is not LayoutRow layout)
            return;
        bool accepted = await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
            "Removing the layout \"" + layout.Name + "\"", DependentResults(layout));
        if (!accepted)
            return;

        // The list may have changed while the dialog was open.
        int index = IndexOfRow(layout);
        if (index < 0)
            return;
        SampleData.LayoutRows.RemoveAt(index);
        _specs.Remove(layout);
        ProjectState.MarkDirty();
    }

    // The results computed from a layout. SampleData links no result to a layout, so none depends on it.
    private static int DependentResults(LayoutRow layout) => 0;

    private static int IndexOfRow(LayoutRow row)
    {
        for (int i = 0; i < SampleData.LayoutRows.Count; i++)
        {
            if (ReferenceEquals(SampleData.LayoutRows[i], row))
                return i;
        }
        return -1;
    }

    private void AddNail_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow layout)
            return;
        int id = layout.Nails.Count == 0 ? 1 : layout.Nails.Max(nail => nail.Id) + 1;
        layout.Nails.Add(new NailEntry(id, 0, 0, string.Empty));
        NoNailsText.Visibility = Visibility.Collapsed;
        RedrawPreview();
    }

    private void RemoveNail_Click(object sender, RoutedEventArgs e)
    {
        if (_editing is not LayoutRow layout || (sender as FrameworkElement)?.DataContext is not NailEntry nail)
            return;
        layout.Nails.Remove(nail);
        NoNailsText.Visibility = layout.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
    }

    // Import of a table: a file (named only), its format, and the column of the sample file that gives each field.
    private async void ImportTable_Click(object sender, RoutedEventArgs e)
    {
        ComboBox format = Choice("Format", TableFormats, 0);
        TextBlock fileName = new TextBlock { Text = NoFile };
        List<ComboBox> columns = new List<ComboBox>();
        for (int i = 0; i < TableFields.Length; i++)
            columns.Add(Choice(TableFields[i], new[] { NotMapped }.Concat(SampleHeader), i + 1));

        StackPanel content = new StackPanel { Spacing = 16 };
        content.Children.Add(Hint("Prototype: the file is only named, not read. The sample rows are added on import."));
        content.Children.Add(FilePicker("Choose table file…", () => "sample-nails." + TableExtensions[format.SelectedIndex], fileName));
        content.Children.Add(format);
        content.Children.Add(Hint("Sample file: " + string.Join(", ", SampleHeader) + " (" + SampleRows.Length + " rows)."));
        foreach (ComboBox column in columns)
            content.Children.Add(column);

        if (!await Confirm("Import table", content, "Import"))
            return;

        int[] mapped = columns.Select(box => box.SelectedIndex - 1).ToArray();
        List<(int? Id, double X, double Y, string Label)> rows = new List<(int? Id, double X, double Y, string Label)>();
        foreach (string[] row in SampleRows)
        {
            int? id = null;
            if (int.TryParse(Cell(row, mapped[0]), NumberStyles.Integer, CultureInfo.InvariantCulture, out int parsed))
                id = parsed;
            double.TryParse(Cell(row, mapped[1]), NumberStyles.Float, CultureInfo.InvariantCulture, out double x);
            double.TryParse(Cell(row, mapped[2]), NumberStyles.Float, CultureInfo.InvariantCulture, out double y);
            rows.Add((id, x, y, Cell(row, mapped[3])));
        }
        AddNails(rows);
    }

    // Import of a vector image: a file (named only), its format, and the mode that places the nails.
    private async void ImportVector_Click(object sender, RoutedEventArgs e)
    {
        ComboBox format = Choice("Format", VectorFormats, 0);
        TextBlock fileName = new TextBlock { Text = NoFile };
        RadioButtons mode = new RadioButtons { Header = "Mode", SelectedIndex = 0 };
        AutomationProperties.SetName(mode, "Mode");
        mode.Items.Add("Contour: nails along the outline");
        mode.Items.Add("Drilling points: one nail per point");

        StackPanel content = new StackPanel { Spacing = 16 };
        content.Children.Add(Hint("Prototype: the file is only named, not read. Sample nails are added on import."));
        content.Children.Add(FilePicker("Choose vector file…", () => "sample-outline." + VectorExtensions[format.SelectedIndex], fileName));
        content.Children.Add(format);
        content.Children.Add(mode);

        if (!await Confirm("Import vector image", content, "Import"))
            return;

        List<(int? Id, double X, double Y, string Label)> nails = mode.SelectedIndex == 0
            ? ContourNails()
            : SamplePoints.Select(point => ((int?)null, point.X, point.Y, string.Empty)).ToList();
        AddNails(nails);
    }

    // Twelve nails on the outline of the sample shape, a circle of 80 mm radius centred in the frame.
    private static List<(int? Id, double X, double Y, string Label)> ContourNails()
    {
        List<(int? Id, double X, double Y, string Label)> nails = new List<(int? Id, double X, double Y, string Label)>();
        for (int i = 0; i < 12; i++)
        {
            double angle = 2 * Math.PI * i / 12;
            nails.Add(((int?)null, Math.Round(100 + 80 * Math.Cos(angle), 1), Math.Round(100 + 80 * Math.Sin(angle), 1), string.Empty));
        }
        return nails;
    }

    // Adds nails to the table. An id of the file is kept when no nail has it yet; otherwise the next free id is taken.
    private void AddNails(IEnumerable<(int? Id, double X, double Y, string Label)> nails)
    {
        if (_editing is not LayoutRow editing)
            return;
        HashSet<int> used = new HashSet<int>(editing.Nails.Select(nail => nail.Id));
        int next = used.Count == 0 ? 1 : used.Max() + 1;
        foreach ((int? wanted, double x, double y, string label) in nails)
        {
            int id;
            if (wanted is int number && used.Add(number))
            {
                id = number;
            }
            else
            {
                while (used.Contains(next))
                    next++;
                used.Add(next);
                id = next++;
            }
            editing.Nails.Add(new NailEntry(id, x, y, label));
        }
        NoNailsText.Visibility = editing.Nails.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RedrawPreview();
    }

    private async Task<bool> Confirm(string title, UIElement content, string primary)
    {
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Title = title,
            Content = content,
            PrimaryButtonText = primary,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        return await dialog.ShowAsync() == ContentDialogResult.Primary;
    }

    private static ComboBox Choice(string header, IEnumerable<string> items, int selected)
    {
        ComboBox box = new ComboBox { Header = header, MinWidth = 240, HorizontalAlignment = HorizontalAlignment.Left };
        AutomationProperties.SetName(box, header);
        foreach (string item in items)
            box.Items.Add(item);
        box.SelectedIndex = selected;
        return box;
    }

    // A file placeholder: the button names a sample file, and the text beside it shows the name. No file is read.
    private static StackPanel FilePicker(string buttonText, Func<string> sampleName, TextBlock nameText)
    {
        Button choose = new Button { Content = buttonText };
        AutomationProperties.SetName(choose, buttonText);
        choose.Click += (sender, args) => nameText.Text = sampleName();
        StackPanel panel = new StackPanel { Spacing = 8 };
        panel.Children.Add(choose);
        panel.Children.Add(nameText);
        return panel;
    }

    private static TextBlock Hint(string text)
    {
        return new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, Opacity = 0.7 };
    }

    private static string Cell(string[] row, int column)
    {
        return column >= 0 && column < row.Length ? row[column] : string.Empty;
    }

    // Draws the nail path (dashed) and the nails on it, in the 200 × 200 mm frame. The support is not drawn here.
    // The path takes the details of the panel: a regular polygon has the number of sides the panel gives.
    private void RedrawPreview()
    {
        if (PreviewPath == null || NailShapePanel == null || PreviewNails == null || PreviewHint == null)
            return;

        ShapeSpec spec = NailShapePanel.Spec;
        ObservableCollection<NailEntry> nails = _editing?.Nails ?? new ObservableCollection<NailEntry>();
        PointCollection? path = ShapeOutline.Points(spec.Shape, LayoutRow.FrameMm, LayoutRow.FrameMm, PreviewSize, spec.Details);
        PreviewPath.Points = path ?? new PointCollection();
        PreviewNails.Data = Previews.NailDots(LayoutRow.FrameMm, LayoutRow.FrameMm, nails, PreviewSize);

        PreviewHint.Text = path == null
            ? "No preview for a free silhouette: it is imported from an SVG file."
            : nails.Count == 0
                ? "No nails yet. Add nails in the table, or import them."
                : nails.Count + " nails in the 200 × 200 mm frame.";
    }
}
