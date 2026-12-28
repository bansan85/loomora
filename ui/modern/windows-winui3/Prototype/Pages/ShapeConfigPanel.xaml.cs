using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// The shape fields of a support: the shape, its sizes and the details of the shape. The fields are the ones of the
// 2D editor of the supports page; the values are read through Spec and set through SetSpec.
internal sealed partial class ShapeConfigPanel : UserControl
{
    private const string FreeSilhouette = "CSV coordinates";
    private const string ShapeIdPrefix = "shape.";
    private const double DefaultSize = 200;
    private string _shapeHeader = "Shape";

    // True while SetSpec fills the fields: the change is then raised once, at the end.
    private bool _loading;
    private bool _showSize = true;
    private bool _showShape = true;

    // The shape of the last change in which every shown field took its value (null before the first one).
    private ShapeSpec? _lastValid;

    // The fields as SetSpec left them (FieldState).
    private string? _loadedState;
    private readonly FieldGate _gate = new FieldGate();

    public ShapeConfigPanel()
    {
        InitializeComponent();
        RegisterFields();
        RegisterCommits();
        // The exponent takes decimal spin steps of 0.1 (SpinStep).
        SpinStep.Attach(ExponentBox, 0.1m, Exponent_ValueChanged);
        ApplyShapeHeader();
        Refresh();
    }

    // A host that shows the panel with its own id prefix (the Fixed nails sub-tab) renames the fields: shape.<field> becomes
    // <prefix><field>, so that the ids stay unique on the page (automation-ids.md, Shape configuration panel).
    public void SetIdPrefix(string prefix) => RenameIds(this, prefix);

    private static void RenameIds(DependencyObject parent, string prefix)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(parent, i);
            if (child is UIElement element && AutomationProperties.GetAutomationId(element) is { } id
                && id.StartsWith(ShapeIdPrefix, StringComparison.Ordinal))
                AutomationProperties.SetAutomationId(element, prefix + id.Substring(ShapeIdPrefix.Length));
            RenameIds(child, prefix);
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
        _gate.Add(PetalWidthBox, PetalWidthFrame, PetalWidthProblem);
        _gate.Add(CrescentBox, CrescentFrame, ShapeFieldRules.CrescentPercent.Problem);
        _gate.Add(OffsetBox, OffsetFrame, value => ShapeFieldRules.OffsetPercent.Problem(value) ?? CrescentCross(value));
        _gate.Add(CornerBox, CornerFrame, ShapeFieldRules.CornerPercent.Problem);
        // The spin arrows stop at the rule's bounds. FieldGate.Add leaves a box unbounded, so the bounds are set after it.
        CornerBox.Minimum = ShapeFieldRules.CornerPercent.Minimum;
        CornerBox.Maximum = ShapeFieldRules.CornerPercent.Maximum;
        _gate.Add(ExponentBox, ExponentFrame, ShapeFieldRules.Exponent.Problem);
    }

    // The number fields of the shape.
    private NumberBox[] NumberFields => new[] { WidthBox, HeightBox, DiameterBox, SideBox, SidesBox, PointsBox, InnerBox, PetalsBox,
                                                PetalWidthBox, CrescentBox, OffsetBox, CornerBox, ExponentBox };

    // Takes the typed text of the number fields (their values are read by the next store).
    internal void CommitTyped()
    {
        foreach (NumberBox box in NumberFields)
            FieldGate.TakeTypedText(box);
    }

    // Each number field commits its value when it loses focus or Enter is pressed, not on each keystroke. Enter commits the
    // value that the field holds when this handler runs.
    private void RegisterCommits()
    {
        foreach (NumberBox box in NumberFields)
        {
            box.LostFocus += Field_LostFocus;
            box.AddHandler(UIElement.KeyDownEvent, new KeyEventHandler(Field_KeyDown), true);
        }
    }

    private void Field_LostFocus(object sender, RoutedEventArgs e) => Commit();

    private void Field_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (FieldGate.IsCommitKey(e.Key))
            Commit();
    }

    // Raises Committed, unless SetSpec is filling the fields.
    private void Commit()
    {
        if (!_loading)
            Committed?.Invoke(this, EventArgs.Empty);
    }

    // An empty petal width is not a problem: the petals then keep their default shape.
    private static string? PetalWidthProblem(double value) =>
        double.IsNaN(value) ? null : ShapeFieldRules.PetalWidthPercent.Problem(value);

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

    // Raised when a value is committed: a number field loses focus or Enter is pressed, or the shape is chosen or the petal width
    // is cleared. Not raised while SetSpec fills the fields. A keystroke raises SpecChanged only.
    public event EventHandler? Committed;

    // The shape and the sizes and details of the shape: the values of the fields while every shown field takes its value,
    // else the last values that were all taken. Problem names the field that holds a value out of range.
    public ShapeSpec Spec => _lastValid ?? ReadSpec();

    // The message of the first shown field that holds a value out of range (ShapeFieldRules), or null when every shown field
    // takes its value. The page does not save while it is set.
    public string? Problem { get; private set; }

    // True when a field holds a refused value that SetSpec did not load: input that the page cannot save.
    public bool HasRefusedInput => Problem != null && FieldState() != _loadedState;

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
        PetalWidthBox.Value = d.PetalWidthPercent ?? double.NaN;
        CrescentBox.Value = d.CrescentPercent;
        OffsetBox.Value = d.OffsetPercent;
        CornerBox.Value = d.CornerPercent;
        ExponentBox.Value = d.Exponent;
        _loading = false;
        Refresh();
        _loadedState = FieldState();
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
        Commit();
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
        Refresh();
    }

    private void Detail_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        Refresh();
    }

    // Shows the fields of the chosen shape, the default petal width, and raises SpecChanged.
    // These events also fire while the page is parsed (the first selection and the first values), when the named
    // fields are not set yet: nothing is done until the panel is built.
    private void Refresh()
    {
        if (!IsBuilt())
            return;
        string shape = CurrentShape();
        ShowFields(shape);
        ShowDefaultPetalWidth();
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
            && PetalWidthBox != null && ClearPetalWidthButton != null
            && CrescentBox != null && OffsetBox != null && CornerBox != null && ExponentBox != null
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
            PetalWidthPercent: PetalWidth(PetalWidthBox),
            CrescentPercent: Number(CrescentBox, d.CrescentPercent),
            OffsetPercent: Number(OffsetBox, d.OffsetPercent),
            CornerPercent: Number(CornerBox, d.CornerPercent),
            Exponent: Number(ExponentBox, d.Exponent));
    }

    // The petal width as the field holds it, or null when the field is empty (the petals keep their default shape).
    private static double? PetalWidth(NumberBox? box) => box == null || double.IsNaN(box.Value) ? null : box.Value;

    // The clear button empties the petal width field.
    private void ClearPetalWidth_Click(object sender, RoutedEventArgs e)
    {
        PetalWidthBox.Value = double.NaN;
        Refresh();
        Commit();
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
        ShowField(PetalsRow, PetalsFrame, IsClover(shape));
        ShowField(PetalWidthRow, PetalWidthFrame, IsClover(shape));
        ClearPetalWidthButton.IsEnabled = !double.IsNaN(PetalWidthBox.Value);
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

    // The clover has the petals field and the petal width field.
    private static bool IsClover(string shape) => shape == "Clover";

    // The placeholder of the petal width field is the default width for the petal count in its field. A count out of range
    // keeps the placeholder it has.
    private void ShowDefaultPetalWidth()
    {
        if (ShapeFieldRules.Petals.Problem(PetalsBox.Value) != null)
            return;
        double width = ShapeFieldRules.DefaultPetalWidth((int)PetalsBox.Value);
        PetalWidthBox.PlaceholderText = width.ToString("0.0", CultureInfo.InvariantCulture) + " (default)";
    }

    // The shape and the raw values of the number fields, an empty field included.
    private string FieldState() =>
        CurrentShape() + " " + string.Join(' ', NumberFields.Select(box => box.Value.ToString("R", CultureInfo.InvariantCulture)));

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
