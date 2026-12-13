using System;
using System.Collections.Generic;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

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
        RegisterFields();
        ApplyShapeHeader();
        Refresh();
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

    // The label of the shape box, which is also its accessible name. The page that hosts the panel sets it: "Initial shape" on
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
            if (ShapeRow != null)
                ShapeRow.Visibility = Show(value);
        }
    }

    // Narrow (beside): each label is on the left of its field, one row per field. Wide: each label is above its field, and the
    // width and the height share a row. Set by the page that hosts the panel.
    public void SetLabelsBeside(bool beside)
    {
        PlaceLabelled(ShapeRow, ShapeBox, beside);
        PlaceLabelled(WidthRow, WidthFrame, beside);
        PlaceLabelled(HeightRow, HeightFrame, beside);
        PlaceLabelled(DiameterRow, DiameterFrame, beside);
        PlaceLabelled(SideRow, SideFrame, beside);
        PlaceLabelled(SidesRow, SidesFrame, beside);
        PlaceLabelled(PointsRow, PointsFrame, beside);
        PlaceLabelled(InnerRow, InnerFrame, beside);
        PlaceLabelled(PetalsRow, PetalsFrame, beside);
        PlaceLabelled(FormRow, FormBox, beside);
        PlaceLabelled(CrescentRow, CrescentFrame, beside);
        PlaceLabelled(OffsetRow, OffsetFrame, beside);
        PlaceLabelled(CornerRow, CornerFrame, beside);
        PlaceLabelled(ExponentRow, ExponentFrame, beside);
        Grid.SetRow(HeightRow, beside ? 1 : 0);
        Grid.SetColumn(HeightRow, beside ? 0 : 1);
        SizePanel.RowSpacing = beside ? 16 : 0;
    }

    // Places a field in its label row (the label is at (0, 0)): under the label, or at (0, 1) beside it. The gap between the label
    // and the field is 4 px under the label and 16 px beside it. The Supports page places its own fields with it too.
    internal static void PlaceLabelled(Grid row, FrameworkElement field, bool beside)
    {
        Grid.SetRow(field, beside ? 0 : 1);
        Grid.SetColumn(field, beside ? 1 : 0);
        row.ColumnSpacing = beside ? 16 : 0;
        row.RowSpacing = beside ? 0 : 4;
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
        FormBox.SelectedIndex = d.Form == CloverForm.CentralDisk ? 1 : 0;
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
        ShapeLabel.Text = _shapeHeader;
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

    // Shows the fields of the chosen shape and raises SpecChanged.
    // These events also fire while the page is parsed (the first selection and the first values), when the named
    // fields are not set yet: nothing is done until the panel is built.
    private void Refresh()
    {
        if (!IsBuilt())
            return;
        string shape = CurrentShape();
        ShowFields(shape);
        if (shape == "Clover")
            ShowFormThumbnails();
        Problem = _gate.Check();
        if (Problem == null)
            _lastValid = ReadSpec();
        if (!_loading)
            SpecChanged?.Invoke(this, EventArgs.Empty);
    }

    private bool IsBuilt()
    {
        return ShapeBox != null && WidthBox != null && HeightBox != null && DiameterBox != null && SideBox != null
            && SizePanel != null && SidesBox != null && PointsBox != null && InnerBox != null && PetalsBox != null
            && FormBox != null && CrescentBox != null && OffsetBox != null && CornerBox != null && ExponentBox != null
            && FreeShapeHint != null;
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
            Form: FormBox != null && FormBox.SelectedIndex == 1 ? CloverForm.CentralDisk : CloverForm.ThroughCentre,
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

    // Shows only the fields of the chosen shape. A hidden field collapses with its label, so it takes no room.
    private void ShowFields(string shape)
    {
        bool singleSize = UsesShorterSide(shape);
        ShowField(WidthRow, WidthFrame, !singleSize);
        ShowField(HeightRow, HeightFrame, !singleSize);
        ShowField(DiameterRow, DiameterFrame, singleSize && shape != "Square");
        ShowField(SideRow, SideFrame, shape == "Square");
        ShowField(SidesRow, SidesFrame, shape == "Regular polygon");
        ShowField(PointsRow, PointsFrame, shape == "Star");
        ShowField(InnerRow, InnerFrame, shape == "Star");
        ShowField(PetalsRow, PetalsFrame, shape == "Clover");
        FormRow.Visibility = Show(shape == "Clover");
        ShowField(CrescentRow, CrescentFrame, shape == "Crescent moon");
        ShowField(OffsetRow, OffsetFrame, shape == "Crescent moon");
        ShowField(CornerRow, CornerFrame, shape == "Rectangle" || shape == "Square");
        ShowField(ExponentRow, ExponentFrame, shape == "Drop");
        FreeShapeHint.Visibility = Show(shape == FreeSilhouette);
    }

    // The frame of a field collapses with its row too: FieldGate checks only the fields whose frame is visible.
    private static void ShowField(Grid row, Border frame, bool shown)
    {
        row.Visibility = frame.Visibility = Show(shown);
    }

    // The thumbnail of each form: its outline from the backend, with the petals of the panel.
    private void ShowFormThumbnails()
    {
        int petals = Whole(PetalsBox, new ShapeDetails().Petals);
        ThroughCentrePath.Data = FormOutline(CloverForm.ThroughCentre, petals);
        CentralDiskPath.Data = FormOutline(CloverForm.CentralDisk, petals);
    }

    // The outline of a clover form as a closed path in the 16 by 16 box of the pictograms. It is resolved at the default
    // size, so its box is square and one scale keeps its proportions. An empty path when the backend refuses the petals.
    private static PathGeometry FormOutline(CloverForm form, int petals)
    {
        var geometry = new PathGeometry();
        double[]? xy = SupportStore.Resolve(new ShapeSpec("Clover", DefaultSize, DefaultSize, new ShapeDetails(Petals: petals, Form: form)), null, out _);
        if (xy == null || xy.Length < 6)
            return geometry;
        double minX = xy[0], maxX = xy[0], minY = xy[1], maxY = xy[1];
        for (int i = 2; i + 1 < xy.Length; i += 2)
        {
            minX = Math.Min(minX, xy[i]);
            maxX = Math.Max(maxX, xy[i]);
            minY = Math.Min(minY, xy[i + 1]);
            maxY = Math.Max(maxY, xy[i + 1]);
        }
        double scale = 14.4 / Math.Max(maxX - minX, maxY - minY);
        var figure = new PathFigure { IsClosed = true };
        for (int i = 0; i + 1 < xy.Length; i += 2)
        {
            var point = new Point(0.8 + (xy[i] - minX) * scale, 0.8 + (xy[i + 1] - minY) * scale);
            if (i == 0)
                figure.StartPoint = point;
            else
                figure.Segments.Add(new LineSegment { Point = point });
        }
        geometry.Figures.Add(figure);
        return geometry;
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
}
