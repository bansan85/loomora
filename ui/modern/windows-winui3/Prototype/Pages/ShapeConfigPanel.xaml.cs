using System;
using System.Collections.Generic;
using System.Globalization;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Shapes;

namespace Loomora.WinUI.Prototype.Pages;

// The shape fields of a support: the shape, its sizes and the details of the shape. The fields are the ones of the
// 2D editor of the supports page; the values are read through Spec and set through SetSpec.
internal sealed partial class ShapeConfigPanel : UserControl
{
    private const string FreeSilhouette = "CSV coordinates";
    private const double DefaultSize = 200;
    private string _shapeHeader = "Shape";

    // Exponent m: its spin step is the SmallChange of the field (0.1), redone in decimal (see SpinStep).
    private readonly SpinStep _exponentStep = new SpinStep(0.1m, 1);

    // True while SetSpec fills the fields: the change is then raised once, at the end.
    private bool _loading;
    private bool _showSize = true;
    private bool _showShape = true;

    // The shape of the last change in which every shown field took its value (null before the first one).
    private ShapeSpec? _lastValid;
    private readonly FieldGate _gate = new FieldGate();

    public ShapeConfigPanel()
    {
        InitializeComponent();
        BuildShapeItems();
        RegisterFields();
        ShapeBox.SelectedIndex = 0; // the first shape, Circle
        ApplyShapeHeader();
        Refresh();
    }

    // One item per shape of ShapeCatalog: the name is its Tag and its accessible name, and the pictogram comes before it.
    private void BuildShapeItems()
    {
        var icon = (Style)Resources["ShapeIcon"];
        foreach (ShapeChoice shape in ShapeCatalog.All)
        {
            var item = new ComboBoxItem { Tag = shape.Name };
            AutomationProperties.SetName(item, shape.Name);
            item.Content = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                Children =
                {
                    new Path { Style = icon, Data = shape.Pictogram },
                    new TextBlock { Text = shape.Name, VerticalAlignment = VerticalAlignment.Center },
                },
            };
            ShapeBox.Items.Add(item);
        }
    }

    // The number fields and the rule of each one (ShapeFieldRules). A field out of range is flagged and not taken.
    private void RegisterFields()
    {
        _gate.Add(WidthBox, WidthFrame, ShapeFieldRules.Size("Width (mm)").Problem);
        _gate.Add(HeightBox, HeightFrame, ShapeFieldRules.Size("Height (mm)").Problem);
        _gate.Add(DiameterBox, DiameterFrame, ShapeFieldRules.Size("Diameter (mm)").Problem);
        _gate.Add(SideBox, SideFrame, ShapeFieldRules.Size("Side (mm)").Problem);
        _gate.Add(SidesBox, SidesFrame, ShapeFieldRules.Sides.Problem);
        _gate.Add(PointsBox, PointsFrame, ShapeFieldRules.Points.Problem);
        _gate.Add(InnerBox, InnerFrame, ShapeFieldRules.InnerPercent.Problem);
        _gate.Add(PetalsBox, PetalsFrame, ShapeFieldRules.Petals.Problem);
        _gate.Add(CrescentBox, CrescentFrame, ShapeFieldRules.CrescentPercent.Problem);
        _gate.Add(OffsetBox, OffsetFrame, value => ShapeFieldRules.OffsetPercent.Problem(value) ?? CrescentCross(value));
        _gate.Add(CornerBox, CornerFrame, ShapeFieldRules.CornerPercent.Problem);
        _gate.Add(ExponentBox, ExponentFrame, ShapeFieldRules.Exponent.Problem);
    }

    // The two circles of a crescent must cross, once the inner circle takes its value.
    private string? CrescentCross(double offsetPercent)
    {
        return ShapeFieldRules.CrescentPercent.Problem(CrescentBox.Value) == null
            ? ShapeFieldRules.CrescentProblem(CrescentBox.Value, offsetPercent)
            : null;
    }

    // The header of the shape box, which is also its accessible name. The page that hosts the panel sets it: "Initial shape" on
    // the Nail layouts page, "Shape" otherwise.
    public string ShapeHeader
    {
        get => _shapeHeader;
        set
        {
            _shapeHeader = value;
            if (ShapeBox != null)
                ApplyShapeHeader();
        }
    }

    // Raised whenever a field changes (not while SetSpec fills them: then once, at the end).
    public event EventHandler? SpecChanged;

    // The shape and the sizes and details of the shape: the values of the fields while every shown field takes its value,
    // else the last values that were all taken. Problem names the field that holds a value out of range.
    public ShapeSpec Spec => _lastValid ?? ReadSpec();

    // The message of the first shown field that holds a value out of range (ShapeFieldRules), or null when every shown field
    // takes its value. The page does not save while it is set.
    public string? Problem { get; private set; }

    public string Shape
    {
        get => CurrentShape();
        set => Pickers.Select(ShapeBox, value);
    }

    // Hides the size fields, for a shape that takes its size from the layout frame.
    public bool ShowSize
    {
        get => _showSize;
        set
        {
            _showSize = value;
            if (SizePanel != null)
                SizePanel.Visibility = Show(value);
        }
    }

    // Hides the shape box, for a shape that the page chooses elsewhere (the picker of the Supports page).
    public bool ShowShape
    {
        get => _showShape;
        set
        {
            _showShape = value;
            if (ShapeBox != null)
                ShapeBox.Visibility = Show(value);
        }
    }

    // Loads a spec into the fields, with their defaults for the details the spec does not give.
    public void SetSpec(ShapeSpec spec)
    {
        _loading = true;
        ShapeDetails d = spec.Details;
        Pickers.Select(ShapeBox, spec.Shape);
        WidthBox.Value = spec.WidthMm;
        HeightBox.Value = spec.HeightMm;
        SyncSingleSize(spec.Shape);
        SidesBox.Value = d.Sides;
        PointsBox.Value = d.Points;
        InnerBox.Value = d.InnerPercent;
        PetalsBox.Value = d.Petals;
        CurveBox.SelectedIndex = d.Sine ? 1 : 0;
        CrescentBox.Value = d.CrescentPercent;
        OffsetBox.Value = d.OffsetPercent;
        CornerBox.Value = d.CornerPercent;
        _exponentStep.Set(d.Exponent);
        ExponentBox.Value = d.Exponent;
        _loading = false;
        Refresh();
    }

    // Sets the width and the height (mm) in one step: SpecChanged is raised once, not once per field. A size out of range is
    // flagged by its field, not clamped. A single-size shape takes the shorter of the two as its one size.
    public void SetSize(double widthMm, double heightMm)
    {
        _loading = true;
        if (UsesShorterSide(Shape))
        {
            double mm = Math.Min(widthMm, heightMm);
            SingleSizeBox(Shape).Value = mm;
            WriteBothSizes(mm);
        }
        else
        {
            WidthBox.Value = widthMm;
            HeightBox.Value = heightMm;
        }
        _loading = false;
        Refresh();
    }

    // True for the shapes whose size is the shorter of the width and the height (a circle, a square, a regular polygon, a star, a
    // crescent moon): the drawing does not change when only the longer side does.
    public static bool UsesShorterSide(string shape) =>
        shape is "Circle" or "Square" or "Regular polygon" or "Star" or "Crescent moon";

    private void ApplyShapeHeader()
    {
        ShapeBox.Header = _shapeHeader;
        AutomationProperties.SetName(ShapeBox, _shapeHeader);
    }

    private void Shape_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!IsBuilt())
            return;
        SyncSingleSize(CurrentShape());
        Refresh();
    }

    private void Size_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Refresh();
    }

    // The one size of a single-size shape is the width and the height at once.
    private void SingleSize_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        WriteBothSizes(Number(sender, DefaultSize));
        Refresh();
    }

    private void Detail_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        Refresh();
    }

    private void Exponent_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        _exponentStep.Changed(sender);
        Refresh();
    }

    private void Detail_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Refresh();
    }

    // Shows the fields of the chosen shape, redraws the description and raises SpecChanged.
    // These events also fire while the page is parsed (the first selection and the first values), when the named
    // fields are not set yet: nothing is done until the panel is built.
    private void Refresh()
    {
        if (!IsBuilt())
            return;
        string shape = CurrentShape();
        ShowFields(shape);
        Problem = _gate.Check();
        if (Problem == null)
        {
            _lastValid = ReadSpec();
            DetailsHint.Text = Describe(shape, _lastValid.WidthMm, _lastValid.HeightMm, _lastValid.Details);
        }
        else
            DetailsHint.Text = "The shape keeps its last valid values until the flagged field is corrected.";
        if (!_loading)
            SpecChanged?.Invoke(this, EventArgs.Empty);
    }

    private bool IsBuilt()
    {
        return ShapeBox != null && WidthBox != null && HeightBox != null && DiameterBox != null && SideBox != null
            && SizePanel != null && SidesBox != null && PointsBox != null && InnerBox != null && PetalsBox != null
            && CurveBox != null && CrescentBox != null && OffsetBox != null && CornerBox != null && ExponentBox != null
            && DetailsHint != null && FreeShapeHint != null;
    }

    // The English name of the selected shape: the Tag of its item.
    private string CurrentShape()
    {
        return (ShapeBox.SelectedItem as ComboBoxItem)?.Tag as string ?? "Circle";
    }

    // The size field of a single-size shape (see UsesShorterSide): a square has a side, the other shapes a diameter.
    private NumberBox SingleSizeBox(string shape) => shape == "Square" ? SideBox : DiameterBox;

    // A single-size shape takes the shorter of the width and the height as its one size, in its field and in both sizes.
    // Nothing is raised: the caller raises the change.
    private void SyncSingleSize(string shape)
    {
        if (!UsesShorterSide(shape))
            return;
        bool loading = _loading;
        _loading = true;
        double mm = Math.Min(Number(WidthBox, DefaultSize), Number(HeightBox, DefaultSize));
        SingleSizeBox(shape).Value = mm;
        WriteBothSizes(mm);
        _loading = loading;
    }

    // Writes the width and the height at once. Nothing is raised: the caller raises the change.
    private void WriteBothSizes(double mm)
    {
        bool loading = _loading;
        _loading = true;
        WidthBox.Value = mm;
        HeightBox.Value = mm;
        _loading = loading;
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

    // Shows only the fields of the chosen shape.
    private void ShowFields(string shape)
    {
        bool singleSize = UsesShorterSide(shape);
        WidthBox.Visibility = Show(!singleSize);
        HeightBox.Visibility = Show(!singleSize);
        DiameterBox.Visibility = Show(singleSize && shape != "Square");
        SideBox.Visibility = Show(shape == "Square");
        SidesBox.Visibility = Show(shape == "Regular polygon");
        PointsBox.Visibility = Show(shape == "Star");
        InnerBox.Visibility = Show(shape == "Star");
        PetalsBox.Visibility = Show(shape == "Clover");
        CurveBox.Visibility = Show(shape == "Clover");
        CrescentBox.Visibility = Show(shape == "Crescent moon");
        OffsetBox.Visibility = Show(shape == "Crescent moon");
        CornerBox.Visibility = Show(shape == "Rectangle" || shape == "Square");
        ExponentBox.Visibility = Show(shape == "Drop");
        FreeShapeHint.Visibility = Show(shape == FreeSilhouette);
    }

    // The shape and the values of the fields as they are now, without a check.
    private ShapeSpec ReadSpec()
    {
        return new ShapeSpec(CurrentShape(), Number(WidthBox, DefaultSize), Number(HeightBox, DefaultSize), CurrentDetails());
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
                string wave = (d.Sine ? "sin" : "cos") + "(" + d.Petals + "θ)";
                return d.Petals % 2 == 1
                    ? "r = " + wave + ": " + d.Petals + " petals. Scaled to the width and the height."
                    : "r = 1 + " + wave + " / 2: " + d.Petals + " lobes. Scaled to the width and the height.";
            case "Crescent moon":
                return "Outer radius " + Mm(side / 2) + ", inner circle radius " + Mm(side / 2 * d.CrescentPercent / 100)
                    + ", centre moved " + Mm(side / 2 * d.OffsetPercent / 100) + " from the outer centre.";
            case FreeSilhouette:
                return "No detail: the outline is a polyline in mm read from a CSV file, scaled when both sizes are given.";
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
