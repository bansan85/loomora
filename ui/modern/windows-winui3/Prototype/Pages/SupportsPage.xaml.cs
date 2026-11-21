using System;
using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportsPage : Page
{
    private const double PreviewSize = 240;

    // The last exponent value, to tell a spin step from a typed value. The step is the SmallChange of the field (0.1).
    private const decimal ExponentStep = 0.1m;
    private double _exponent = 1;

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
        ResetDetails();
        RemoveButton.Visibility = support == null ? Visibility.Collapsed : Visibility.Visible;
        SaveButton.Content = support == null ? "Add to project" : "Save changes";
        PreviewPanel.Visibility = is3D ? Visibility.Collapsed : Visibility.Visible;
        Refresh();
        ShowEditor();
    }

    // The shape details start from their defaults for each support (they are not stored with the support yet).
    private void ResetDetails()
    {
        ShapeDetails d = new ShapeDetails();
        SidesBox.Value = d.Sides;
        PointsBox.Value = d.Points;
        InnerBox.Value = d.InnerPercent;
        PetalsBox.Value = d.Petals;
        CurveBox.SelectedIndex = d.Sine ? 1 : 0;
        CrescentBox.Value = d.CrescentPercent;
        OffsetBox.Value = d.OffsetPercent;
        CornerBox.Value = d.CornerPercent;
        _exponent = d.Exponent;
        ExponentBox.Value = d.Exponent;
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
    // named fields are not set yet: Refresh waits for the page to be built.
    private void Shape_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Refresh();
    }

    private void Size_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Refresh();
    }

    private void Detail_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Refresh();
    }

    // The spin buttons add the step as a single-precision number: 1 + (float)0.1 gives 1.100000001490116. A spin
    // step is redone in decimal arithmetic (1.1 + 0.1 = 1.2); a typed value is kept as it is.
    private void Exponent_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        double value = sender.Value;
        if (double.IsNaN(value))
        {
            Refresh();
            return;
        }

        double step = (float)ExponentStep;
        double delta = value - _exponent;
        if (Math.Abs(Math.Abs(delta) - step) < 1e-12)
        {
            decimal next = (decimal)_exponent + (delta > 0 ? ExponentStep : -ExponentStep);
            _exponent = (double)next;
            sender.Value = _exponent;
            // Setting the value here does not raise ValueChanged again, so the drawing is refreshed now.
            Refresh();
            return;
        }

        _exponent = value;
        Refresh();
    }

    private void Detail_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Refresh();
    }

    // Redraws the preview and the shape details, from the shape, the sizes and the details.
    private void Refresh()
    {
        if (ShapeBox == null || WidthBox == null || HeightBox == null || SupportOutline == null)
            return;
        string shape = CurrentShape();
        double width = WidthBox.Value;
        double height = HeightBox.Value;
        ShapeDetails details = CurrentDetails();
        RedrawPreview(shape, width, height, details);
        UpdateDetails(shape, width, height, details);
    }

    private string CurrentShape()
    {
        return (ShapeBox.SelectedItem as ComboBoxItem)?.Content as string ?? "Circle";
    }

    private ShapeDetails CurrentDetails()
    {
        ShapeDetails d = new ShapeDetails();
        return new ShapeDetails(
            Sides: Whole(SidesBox, d.Sides),
            Points: Whole(PointsBox, d.Points),
            InnerPercent: Number(InnerBox, d.InnerPercent),
            Petals: Whole(PetalsBox, d.Petals),
            Sine: CurveBox != null && CurveBox.SelectedIndex == 1,
            CrescentPercent: Number(CrescentBox, d.CrescentPercent),
            OffsetPercent: Number(OffsetBox, d.OffsetPercent),
            CornerPercent: Number(CornerBox, d.CornerPercent),
            Exponent: Number(ExponentBox, d.Exponent));
    }

    private static double Number(NumberBox? box, double fallback)
    {
        return box == null || double.IsNaN(box.Value) ? fallback : box.Value;
    }

    private static int Whole(NumberBox? box, double fallback)
    {
        return (int)Math.Round(Number(box, fallback));
    }

    // Draws the outline of the support in the preview square. A free silhouette has no outline here.
    private void RedrawPreview(string shape, double widthMm, double heightMm, ShapeDetails details)
    {
        if (SupportOutline == null || FreeShapeText == null || widthMm <= 0 || heightMm <= 0)
            return;
        PointCollection? outline = ShapeOutline.Points(shape, widthMm, heightMm, PreviewSize, details);
        SupportOutline.Visibility = outline == null ? Visibility.Collapsed : Visibility.Visible;
        FreeShapeText.Visibility = outline == null ? Visibility.Visible : Visibility.Collapsed;
        if (outline != null)
            SupportOutline.Points = outline;
    }

    // Shows only the details of the chosen shape, and says the values the shape is drawn with.
    private void UpdateDetails(string shape, double widthMm, double heightMm, ShapeDetails d)
    {
        if (DetailsHint == null || ExponentBox == null)
            return;
        SidesBox.Visibility = Show(shape == "Regular polygon");
        PointsBox.Visibility = Show(shape == "Star");
        InnerBox.Visibility = Show(shape == "Star");
        PetalsBox.Visibility = Show(shape == "Clover");
        CurveBox.Visibility = Show(shape == "Clover");
        CrescentBox.Visibility = Show(shape == "Crescent moon");
        OffsetBox.Visibility = Show(shape == "Crescent moon");
        CornerBox.Visibility = Show(shape == "Rectangle" || shape == "Square");
        ExponentBox.Visibility = Show(shape == "Drop");
        DetailsHint.Text = Describe(shape, widthMm, heightMm, d);
    }

    private static Visibility Show(bool shown)
    {
        return shown ? Visibility.Visible : Visibility.Collapsed;
    }

    // The values of the shape, in mm, from the sizes and the details, to be checked against §3.2.
    private static string Describe(string shape, double widthMm, double heightMm, ShapeDetails d)
    {
        double side = Math.Min(widthMm, heightMm);
        switch (shape)
        {
            case "Circle":
                return "Radius " + Mm(side / 2) + ": half the shorter side. Drawn as a circle, never as an ellipse.";
            case "Ellipse":
                return "Radius X " + Mm(widthMm / 2) + ", radius Y " + Mm(heightMm / 2) + ": half the width and half the height.";
            case "Rectangle":
                return "Corner radius " + Mm(d.CornerPercent / 100 * side) + ": " + Num(d.CornerPercent)
                    + " % of the shorter side (" + Mm(side) + ").";
            case "Square":
                return "Side " + Mm(side) + ", the shorter side. Corner radius " + Mm(d.CornerPercent / 100 * side) + ": "
                    + Num(d.CornerPercent) + " % of the side.";
            case "Regular polygon":
                return d.Sides + " sides, circumscribed radius " + Mm(side / 2) + ", one corner at the top.";
            case "Heart":
                return "Fixed by the formula of §3.2, scaled to the width and the height. No detail to set.";
            case "Drop":
                return "a = " + Mm(widthMm / 2) + ", b = " + Mm(heightMm / 2) + ", exponent m = " + Num(d.Exponent) + ".";
            case "Star":
                return d.Points + " points, outer radius R = " + Mm(side / 2) + ", inner radius r = " + Num(d.InnerPercent)
                    + " % of R = " + Mm(side / 2 * d.InnerPercent / 100) + ".";
            case "Clover":
                int petals = d.Petals % 2 == 1 ? d.Petals : 2 * d.Petals;
                return "r = " + (d.Sine ? "sin" : "cos") + "(" + d.Petals + "θ): " + petals + " petals (an odd k gives k petals,"
                    + " an even k gives 2k). Scaled to the width and the height.";
            case "Crescent moon":
                return "Outer radius " + Mm(side / 2) + ", inner circle radius " + Mm(side / 2 * d.CrescentPercent / 100)
                    + ", centre moved " + Mm(side / 2 * d.OffsetPercent / 100) + " from the outer centre.";
            case "Free silhouette":
                return "No detail: the outline comes from an SVG file, which the prototype does not read.";
            default:
                return string.Empty;
        }
    }

    private static string Mm(double value)
    {
        return value.ToString("0.#", CultureInfo.InvariantCulture) + " mm";
    }

    private static string Num(double value)
    {
        return value.ToString("0.##", CultureInfo.InvariantCulture);
    }
}
