// The Anchored nails sub-tab of the image editor (spec 014 FR-013 to FR-016, ADR 0048): the named anchored nail sets of the image,
// chosen in a dropdown with + and - as the Supports editor does for fixed nail sets. The chosen set has its fill, its options, the
// nail diameter, the minimum distance and the maximum number of nails. A set has rules only once a fill is picked. Its rules go with
// the set when the set is removed. A set that a String uses is read only, with a note that names the Strings. Nothing is placed on
// this tab: the String runs place the nails. The rules are stored as they change (StoreAnchoredAsync). The width of the image, in
// centimetres, is the image's own: it sits under the stage and is stored on commit (StoreWidthAsync). A Solid shape image needs a set:
// until it has one, this tab says so (ImageSetRules).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype.Pages;

// One choice of the Fill list: its token, its text, and whether the person can pick it.
internal sealed record AnchoredChoice(string Fill, string Text, bool Allowed);

// One anchored set a type change reset: its name, the fill it had (ResetFrom), the fill it holds now (StoredFill) and the core reason
// of the fill for the type.
internal sealed record FillReset(string SetName, string ResetFrom, string StoredFill, string Reason);

public sealed partial class ImagesPage
{
    // The range and the default of the maximum number of nails of a set of anchored rules (spec FR-015).
    internal const int MaxNailsMinimum = 5;
    internal const int MaxNailsMaximum = 100000;
    internal const int MaxNailsDefault = 500;
    internal const string MaxNailsHint = "Required, whole number from 5 to 100,000, default 500";

    // The maximum number of nails is a whole number in its range: a decimal is refused (AnchoredProblem), and its spin step is 1.
    internal static readonly FieldRule MaxNailsRule = new FieldRule("Maximum number of nails", MaxNailsMinimum, MaxNailsMaximum,
        Whole: true);

    // The defaults of the options of a picked fill (spec 012 FR-020, the values of the Nailing area tab).
    private const string DensityBlue = "blue_noise";
    private const string DensityVoronoi = "voronoi_halftoning";
    private const string DensityPoisson = "poisson_disk_sampling";
    private const string MotifHatching = "hatching";
    private const string MotifTriangulation = "triangulation";
    private const string MotifPolygonal = "polygonal_patterns";
    private const string MotifEulerian = "eulerian_path";
    // The motif patterns in the order of the Motif pattern radio buttons.
    private static readonly string[] MotifPatterns = { MotifHatching, MotifTriangulation, MotifPolygonal, MotifEulerian };
    private const double DefaultDiameterMm = 1;
    internal const double DefaultMinDistanceMm = 10;
    // The defaults of a grid spacing and of a motif step: 10 mm, so that they hold with the default minimum distance.
    internal const double DefaultGridSpacingMm = 10;
    internal const double DefaultMotifStepMm = 10;
    // The defaults of the hatching angle and of the cell size of polygonal patterns, in degrees and millimetres (the core defaults).
    internal const double DefaultHatchAngleDeg = 45;
    internal const double DefaultCellSizeMm = 10;
    // The range of a motif step and of a grid spacing, in mm, as the core takes it (StepMinimumOf gives the smallest one).
    internal const double MinStepMm = 1;
    internal const double MaxStepMm = 100;
    private const string DetectorCanny = "canny";
    private const string DetectorSobel = "sobel";

    // The largest Edge threshold, and the largest Density percent, as the core accepts them.
    internal const double MaxThreshold = 255;
    internal const double MaxPercent = 100;

    private const string NumbersNeeded = "The anchored nails need a value in each number box.";

    // The name a new anchored set takes before its number, and the text of a name another set of the image uses.
    internal const string DefaultSetBaseName = "Anchored nails";
    internal const string DuplicateSetNameText = "The name is already used by another set of this image.";

    // The side of the placement icon of a fill, and the square it is centred in, in px (PlacementIcons draws in 36 px).
    private const double FillIconSize = 36;
    private const double FillThumbnailSize = 40;

    // The fills of the Fill list, in their order.
    private static readonly string[] AnchoredOrder =
    {
        JobsEntry.PlacementEdge, JobsEntry.PlacementDensity, JobsEntry.PlacementMotif, JobsEntry.PlacementMesh,
    };

    // The anchored sets of the image being edited, in identifier order, and the chosen one (null while the image has no set). The
    // rules of the chosen set, or those of a fill just picked. Null for no rules.
    private IReadOnlyList<AnchoredSet> _sets = Array.Empty<AnchoredSet>();
    private uint? _setId;
    private AnchoredRules? _rules;

    // The items of the dropdown of the sets as last built: the dropdown is rebuilt only when they change.
    private List<(uint Id, string Name)> _listedSets = new();

    // The name of a fill as the page shows it: in the Fill list, and in the notice of a reset.
    internal static string AnchoredLabel(string fill) => fill switch
    {
        JobsEntry.PlacementEdge => "Edge",
        JobsEntry.PlacementDensity => "Density",
        JobsEntry.PlacementMotif => "Motif",
        JobsEntry.PlacementMesh => "Grid following the contours",
        _ => fill,
    };

    // The Fill list: the fills the image type allows, among Edge, Density, Motif and Grid following the contours, in that order.
    // A fill that `blockedBy` names is disabled with those names.
    internal static IReadOnlyList<AnchoredChoice> AnchoredChoices(IReadOnlyList<FillAvailability> fills,
                                                                  IReadOnlyList<string> blockedBy)
    {
        var choices = new List<AnchoredChoice>();
        foreach (string fill in AnchoredOrder)
        {
            if (!fills.First(entry => entry.Fill == fill).Allowed)
                continue;
            string? reason = blockedBy.Count > 0 ? BlockedReason(blockedBy) : null;
            string text = reason == null ? AnchoredLabel(fill) : AnchoredLabel(fill) + " (" + reason.TrimEnd('.') + ")";
            choices.Add(new AnchoredChoice(fill, text, reason == null));
        }
        return choices;
    }

    // The placement index of a fill, as PlacementIcons.Fill numbers them.
    private static int IconIndexOf(string fill) => fill switch
    {
        JobsEntry.PlacementEdge => 1,
        JobsEntry.PlacementDensity => 2,
        JobsEntry.PlacementMotif => 4,
        JobsEntry.PlacementMesh => 5,
        _ => throw new ArgumentOutOfRangeException(nameof(fill), fill, "There is no icon for this fill."),
    };

    // A Fill entry: the icon of an anchored fill and its text. The text is the name of the entry for assistive technology, and
    // holds the reason of a disabled fill.
    private static ComboBoxItem FillEntry(AnchoredChoice choice)
    {
        var labels = new StackPanel { Spacing = 0, VerticalAlignment = VerticalAlignment.Center };
        labels.Children.Add(new TextBlock { Text = choice.Text, TextTrimming = TextTrimming.CharacterEllipsis });
        var row = new Grid { ColumnSpacing = 12 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(FillThumbnailSize) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.Children.Add(FillIcon(choice.Fill));
        Grid.SetColumn(labels, 1);
        row.Children.Add(labels);
        var item = new ComboBoxItem { Tag = choice.Fill, Content = row, IsEnabled = choice.Allowed };
        AutomationProperties.SetName(item, choice.Text);
        return item;
    }

    // The placement icon of a fill (PlacementIcons.Fill), centred in its square, on white.
    private static UIElement FillIcon(string fill)
    {
        var icon = new Canvas
        {
            Width = FillIconSize,
            Height = FillIconSize,
            Background = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.Colors.White),
        };
        PlacementIcons.Fill(icon, IconIndexOf(fill));
        var frame = new Canvas { Width = FillThumbnailSize, Height = FillThumbnailSize };
        Canvas.SetLeft(icon, (FillThumbnailSize - FillIconSize) / 2);
        Canvas.SetTop(icon, (FillThumbnailSize - FillIconSize) / 2);
        frame.Children.Add(icon);
        return frame;
    }

    // The reason of a fill that Strings with fixed nails block: they use the support of this image with fixed nails.
    private static string BlockedReason(IReadOnlyList<string> names) =>
        "blocked by the fixed nails of " + string.Join(", ", names.Select(name => "\"" + name + "\""));

    // The notice line of an anchored set that a type change reset: the core reason of its fill, and the fill its rules now hold. The
    // core reason is used as it is, without its last full stop.
    private static string FillResetLine(FillReset reset)
    {
        string cause = reset.Reason.EndsWith('.') ? reset.Reason[..^1] : reset.Reason;
        return "Fill of \"" + reset.SetName + "\" set to " + AnchoredLabel(reset.StoredFill) + ". "
               + AnchoredLabel(reset.ResetFrom) + " " + cause + ".";
    }

    // The notice of the sets a type change reset: one line per set, in the order given. Null when no set was reset.
    internal static string? ResetNoticeOf(IReadOnlyList<FillReset> resets) =>
        resets.Count == 0 ? null : string.Join("\n", resets.Select(FillResetLine));

    // The notice of the sets a type change reset: the fill each set had, and the fill its rules now hold.
    private void ShowFillReset(uint image, string type, IReadOnlyList<AnchoredReset> resets)
    {
        IReadOnlyList<AnchoredSet> sets = OwnSets(JobsEntry.AnchoredSetsOf(Session), image);
        IReadOnlyList<FillAvailability> fills = JobsEntry.AnchoredFillsFor(type);
        _resetNotice = ResetNoticeOf(resets.Select(reset => new FillReset(
            sets.First(set => set.Id == reset.Set).Name,
            reset.FromPlacement,
            JobsEntry.AnchoredRulesOf(Session, reset.Set)?.Fill.Placement ?? JobsEntry.PlacementEdge,
            fills.FirstOrDefault(entry => entry.Fill == reset.FromPlacement)?.Reason ?? string.Empty)).ToList());
    }

    // The controls of the chosen set. The width is the image's own and is not one of them.
    private Control[] AnchoredControls() => new Control[]
    {
        AnchoredFillBox, EdgeDetectorBox, EdgeLowBox, EdgeHighBox, DensityRadio, DensityPercentBox, MotifRadio, MotifAngleBox,
        MotifStepBox, PolygonShapeBox, CellSizeBox,
        GridSpacingBox, DiameterBox, MinDistanceBox, MaxNailsBox,
    };

    // ---- the width of the image ----

    // The width of an image when it holds none, and the largest width the core accepts, in centimetres. The page owns the
    // default: the core stores no width for an image that has none.
    internal const double DefaultWidthCm = 10;
    internal const double MaxWidthCm = 1000;

    // The width the page shows for an image: its stored width, else DefaultWidthCm.
    internal static double WidthCmOf(double? storedWidthCm) => storedWidthCm ?? DefaultWidthCm;

    // Why a width cannot be stored, or null when it can: a finite number above 0 and at most 1000 cm, as the core checks it.
    internal static string? WidthProblem(double widthCm)
    {
        if (!double.IsFinite(widthCm))
            return "The width must be a number of centimetres.";
        if (widthCm <= 0)
            return "The width must be above 0 cm.";
        return widthCm > MaxWidthCm ? "The width must be at most 1000 cm." : null;
    }

    // The height in centimetres of the image at `widthCm`, from its pixel ratio. Null when the width is refused or the image has
    // no pixel size.
    internal static double? HeightCmOf(double widthCm, long widthPx, long heightPx) =>
        WidthProblem(widthCm) == null && widthPx > 0 && heightPx > 0 ? widthCm * heightPx / widthPx : (double?)null;

    // The height shown next to the width: "Height 20 cm", or nothing while there is none.
    internal static string HeightLabel(double? heightCm) =>
        heightCm is { } cm ? "Height " + cm.ToString("0.##", CultureInfo.InvariantCulture) + " cm" : string.Empty;

    // The number of the last height request: an answer that a newer request overtook is dropped (latest wins).
    private int _heightTicket;

    // The width the editor shows for an image: its stored width, else DefaultWidthCm. Its height follows (ShowHeightAsync).
    private void ShowWidth(ImageFacts facts)
    {
        double width = WidthCmOf(facts.WidthCm);
        Quietly(() => WidthCmBox.Value = width);
    }

    // Shows the height of the image at the width of the box, for the image as customised (turned and mirrored, as the preview
    // shows it): the pixel size of the preview copy after CanvasSizeAsync gives the ratio. A request that a newer one overtakes
    // shows nothing, and so does a request for an image that is no longer edited.
    private async Task ShowHeightAsync()
    {
        if (_edited is not { } edited)
            return;
        int ticket = ++_heightTicket;
        double widthCm = WidthCmBox.Value;
        ImageGeometry geometry = _geometry;
        try
        {
            PreviewSource source = await PreviewSourceAsync(edited.Facts.Id);
            (int width, int height) = await ImageOperations.CanvasSizeAsync(source.Copy, FlipsOf(geometry), geometry.RotationDeg);
            if (ticket == _heightTicket && IsEditing(edited))
                HeightCmText.Text = HeightLabel(HeightCmOf(widthCm, width, height));
        }
        catch (ImageException)
        {
            // The preview of the image shows the reason (UpdatePreviewAsync), so the label has no height to show.
            if (ticket == _heightTicket && IsEditing(edited))
                HeightCmText.Text = HeightLabel(null);
        }
    }

    // The width is stored when it is valid and changed. A refused width is not stored: its reason shows at the top of the editor
    // and the box keeps the value. True when nothing needs storing, or the width is stored.
    private async Task<bool> StoreWidthAsync(EditedImage edited)
    {
        double width = WidthCmBox.Value;
        if (WidthProblem(width) != null)
            return false;
        if (edited.Facts.WidthCm == width)
            return true;
        uint id = edited.Facts.Id;
        SessionResult result = await Session.EditAsync(handle => Native.EditorImageSetWidthCm(handle, id, width));
        return result.Succeeded
            || Refused(result, null, "Edit of \"" + edited.Facts.Name + "\"", result.Unchanged, "Correct the width, then try again.");
    }

    // The token of the fill the Fill list shows, or null while no set is chosen (the image has none, or none is laid out yet).
    private string? CurrentFill() =>
        _setId != null && AnchoredFillBox.SelectedItem is ComboBoxItem { Tag: string fill } ? fill : null;

    // The Fill list under the type `type`, with `select` chosen (null for none). No fill is blocked: a set that a String uses is read
    // only as a whole (UsersOfChosenSet).
    private void ShowAnchoredChoices(string type, string? select)
    {
        IReadOnlyList<AnchoredChoice> choices = AnchoredChoices(JobsEntry.AnchoredFillsFor(type), Array.Empty<string>());
        Quietly(() =>
        {
            AnchoredFillBox.Items.Clear();
            foreach (AnchoredChoice choice in choices)
                AnchoredFillBox.Items.Add(FillEntry(choice));
            AnchoredFillBox.SelectedItem = AnchoredFillBox.Items.OfType<ComboBoxItem>().FirstOrDefault(item => (item.Tag as string) == select);
        });
    }

    // The controls show `_rules`, or the defaults of a fill when the image holds none. Values only: the groups of the fill are laid
    // out by ShowAnchoredFields, which a value commit does not run.
    internal void ShowAnchoredValues()
    {
        AnchoredRules? rules = _rules;
        Quietly(() =>
        {
            EdgeDetectorBox.SelectedIndex = rules?.Fill.Detector == DetectorSobel ? 1 : 0;
            EdgeLowBox.Value = rules?.Fill.LowThreshold ?? ComputeNailsParams.Default.LowThreshold;
            EdgeHighBox.Value = rules?.Fill.HighThreshold ?? ComputeNailsParams.Default.HighThreshold;
            DensityPercentBox.Value = rules?.Fill.DensityPercent ?? ComputeNailsParams.Default.DensityPercent;
            MaxNailsBox.Value = rules?.Fill.Count ?? MaxNailsDefault;
            DiameterBox.Value = rules?.NailDiameterMm ?? DefaultDiameterMm;
            MinDistanceBox.Value = rules?.MinDistanceMm ?? DefaultMinDistanceMm;
            // The minimums first: a step box keeps its value within the minimum it holds, which an earlier image may have set.
            ShowStepMinimums(CurrentFill());
            GridSpacingBox.Value = rules?.Fill.GridSpacingMm ?? DefaultGridSpacingMm;
            MotifAngleBox.Value = MotifAngleOf(rules?.Fill.Motif);
            MotifStepBox.Value = MotifStepOf(rules?.Fill.Motif) ?? DefaultMotifStepMm;
            CellSizeBox.Value = MotifCellOf(rules?.Fill.Motif);
            string shape = MotifShapeOf(rules?.Fill.Motif);
            PolygonShapeBox.SelectedItem = PolygonShapeBox.Items.OfType<ComboBoxItem>().FirstOrDefault(item => (item.Tag as string) == shape);
            DensityRadio.SelectedIndex = rules?.Fill.DensityMethod switch
            {
                DensityVoronoi => 1,
                DensityPoisson => 2,
                _ => 0,
            };
            MotifRadio.SelectedIndex = Math.Max(0, Array.IndexOf(MotifPatterns, MotifPatternOf(rules?.Fill.Motif)));
        });
        ShowMotifFields();
        ShowStepMinimums(CurrentFill());
    }

    // The smallest motif step and grid spacing for a minimum distance: the minimum distance, kept within the range of a step. A minimum
    // distance that is not a number leaves the smallest step at MinStepMm.
    internal static double StepMinimumOf(double minDistanceMm) =>
        double.IsFinite(minDistanceMm) ? Math.Clamp(minDistanceMm, MinStepMm, MaxStepMm) : MinStepMm;

    // The spacing Eulerian path takes when it is picked: the minimum distance, which is also its smallest spacing.
    internal static double DefaultEulerianSpacingMm(double minDistanceMm) => StepMinimumOf(minDistanceMm);

    // Why the hatching angle cannot be stored, or null when it can: a number from 0 to 180 degrees, as the core takes it.
    internal static string? AngleProblem(double angleDeg) => new FieldRule("Hatching angle (degrees)", 0, 180).Problem(angleDeg);

    // Why a motif step or a grid spacing cannot be stored, or null when it can: a value from 1 to 100 mm, at least the minimum distance
    // (the core refuses a motif step below it). `label` names the field in the message.
    internal static string? StepProblem(string label, double stepMm, double minDistanceMm)
    {
        if (new FieldRule(label, MinStepMm, MaxStepMm).Problem(stepMm) is { } range)
            return range;
        return stepMm < minDistanceMm
            ? label + ": must be at least the minimum distance, " + FieldRule.Show(minDistanceMm) + " mm."
            : null;
    }

    // Sets the minimum of the motif step, the cell size and the grid spacing from the minimum distance. The box of the chosen fill is raised to
    // that minimum when it holds less. The change is quiet, so the caller stores the value it shows.
    internal void ShowStepMinimums(string? fill)
    {
        double minimum = StepMinimumOf(MinDistanceBox.Value);
        Quietly(() =>
        {
            MotifStepBox.Minimum = minimum;
            CellSizeBox.Minimum = minimum;
            GridSpacingBox.Minimum = minimum;
            NumberBox? step = fill switch
            {
                JobsEntry.PlacementMotif => MotifSizeBox(),
                JobsEntry.PlacementMesh => GridSpacingBox,
                _ => null,
            };
            if (step is { } box && box.Value < minimum)
                box.Value = minimum;
        });
    }

    // The header of the options group of a fill: the name of the fill, for a fill with options on this page. Null for no fill and
    // for a fill with no option: the group is hidden then.
    internal static string? FillOptionsHeader(string? fill) => fill switch
    {
        JobsEntry.PlacementEdge or JobsEntry.PlacementDensity or JobsEntry.PlacementMotif or JobsEntry.PlacementMesh => AnchoredLabel(fill),
        _ => null,
    };

    // The Edge options sit above the Nails group for the Edge fill only.
    internal static bool EdgeOptionsFirst(string? fill) => fill == JobsEntry.PlacementEdge;

    // The layout of the chosen fill: its fields, its options group and the expanded state of the two groups. None while no fill is
    // chosen (FR-014). A shown fill opens the Nails group and closes the options group. It runs when the fill changes or the editor
    // opens an image, never after a value commit.
    internal void ShowAnchoredFields()
    {
        string? fill = CurrentFill();
        string? options = FillOptionsHeader(fill);
        AnchoredFillBox.Visibility = VisibleIf(_setId != null);
        AnchoredFields.Visibility = VisibleIf(fill != null);
        DensityOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementDensity);
        MotifOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementMotif);
        GridSpacingBox.Visibility = VisibleIf(fill == JobsEntry.PlacementMesh);
        EdgeOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementEdge);
        FillOptionsSection.Visibility = VisibleIf(options != null);
        FillOptionsSection.Header = options;
        AutomationProperties.SetName(FillOptionsSection, options ?? string.Empty);
        OrderAnchoredGroups(EdgeOptionsFirst(fill));
        FillOptionsSection.IsExpanded = false;
        NailsSection.IsExpanded = true;
    }

    // Puts the options group above the Nails group, or below it, when the order differs from `edgeFirst`. A group that does
    // not move keeps the focus, so a move happens only when the order must change.
    private void OrderAnchoredGroups(bool edgeFirst)
    {
        bool edgeFirstNow = AnchoredFields.Children.IndexOf(FillOptionsSection) < AnchoredFields.Children.IndexOf(NailsSection);
        if (edgeFirstNow == edgeFirst)
            return;
        AnchoredFields.Children.Remove(FillOptionsSection);
        int nailsAt = AnchoredFields.Children.IndexOf(NailsSection);
        AnchoredFields.Children.Insert(edgeFirst ? nailsAt : nailsAt + 1, FillOptionsSection);
    }

    // The default rules of a fill picked on the page: its defaults, a new seed (research R16), and the maximum and the sizes of
    // spec FR-015.
    internal static AnchoredRules DefaultRules(string fill) => new AnchoredRules(
        ComputeNailsParams.Default with
        {
            Placement = fill,
            Count = MaxNailsDefault,
            Seed = JobsEntry.NewSeed(),
            DensityMethod = DensityBlue,
            GridSpacingMm = DefaultGridSpacingMm,
            Motif = fill == JobsEntry.PlacementMotif
                ? JobsEntry.MotifObject(new MotifParams(MotifHatching, DefaultHatchAngleDeg, DefaultMotifStepMm, JobsEntry.SquaresShape, DefaultCellSizeMm))
                : null,
        },
        DefaultMinDistanceMm,
        DefaultDiameterMm);

    // The pattern of a motif object (JobsEntry.MotifObject), hatching when it holds none.
    internal static string MotifPatternOf(JsonObject? motif) =>
        motif?["pattern"] is JsonValue pattern && pattern.TryGetValue(out string? name) && name != null ? name : MotifHatching;

    // The number that a motif object holds under `member` of the object of `pattern`, or null when it holds none.
    private static double? MotifNumberOf(JsonObject? motif, string pattern, string member) =>
        motif?[pattern] is JsonObject parameters && parameters[member] is JsonValue value && value.TryGetValue(out double number)
            ? number
            : null;

    // The step of a motif object in millimetres: the hatching step, or the spacing of triangulation and Eulerian path. Null for
    // polygonal patterns, which have none, and for a motif that holds none.
    internal static double? MotifStepOf(JsonObject? motif)
    {
        string pattern = MotifPatternOf(motif);
        return pattern switch
        {
            MotifHatching => MotifNumberOf(motif, pattern, "step_mm"),
            MotifTriangulation or MotifEulerian => MotifNumberOf(motif, pattern, "spacing_mm"),
            _ => null,
        };
    }

    // The hatching angle of a motif object in degrees, DefaultHatchAngleDeg when it holds none.
    internal static double MotifAngleOf(JsonObject? motif) => MotifNumberOf(motif, MotifHatching, "angle_deg") ?? DefaultHatchAngleDeg;

    // The cell size of a motif object in millimetres, DefaultCellSizeMm when it holds none.
    internal static double MotifCellOf(JsonObject? motif) => MotifNumberOf(motif, MotifPolygonal, "cell_size_mm") ?? DefaultCellSizeMm;

    // The shape of the polygonal patterns of a motif object, Squares when it holds none.
    internal static string MotifShapeOf(JsonObject? motif) =>
        motif?[MotifPolygonal] is JsonObject parameters && parameters["shape"] is JsonValue value && value.TryGetValue(out string? shape)
        && shape != null
            ? shape
            : JobsEntry.SquaresShape;

    // The rules the controls hold. The members the controls do not show come from `basis`. The maximum number of nails is read as
    // a whole number: AnchoredProblem refuses any other value before the rules are read.
    private AnchoredRules ReadRules(AnchoredRules basis)
    {
        string fill = basis.Fill.Placement;
        ComputeNailsParams parameters = basis.Fill with
        {
            Count = (int)MaxNailsBox.Value,
            GridSpacingMm = GridSpacingBox.Value,
            Motif = fill == JobsEntry.PlacementMotif ? JobsEntry.MotifObject(MotifControls()) : null,
        };
        if (fill == JobsEntry.PlacementEdge)
            parameters = WithEdge(parameters, DetectorToken(), EdgeLowBox.Value, EdgeHighBox.Value);
        if (fill == JobsEntry.PlacementDensity)
            parameters = WithDensity(parameters, DensityToken(basis.Fill.DensityMethod), DensityPercentBox.Value);
        return new AnchoredRules(parameters, MinDistanceBox.Value, DiameterBox.Value);
    }

    private string MotifToken() => MotifRadio.SelectedItem is RadioButton { Tag: string pattern } ? pattern : MotifHatching;

    // The shape the list holds for polygonal patterns, Squares while none is chosen.
    private string ShapeToken() => PolygonShapeBox.SelectedItem is ComboBoxItem { Tag: string shape } ? shape : JobsEntry.SquaresShape;

    // The motif the controls hold: the chosen pattern with its parameters. The parameters of the other patterns are not used.
    private MotifParams MotifControls() => new(MotifToken(), MotifAngleBox.Value, MotifStepBox.Value, ShapeToken(), CellSizeBox.Value);

    // The controls of the chosen motif pattern: the angle of hatching, the step or spacing of hatching, triangulation and Eulerian
    // path, and the shape and the cell size of polygonal patterns.
    internal void ShowMotifFields()
    {
        string pattern = MotifToken();
        MotifAngleBox.Visibility = VisibleIf(pattern == MotifHatching);
        MotifStepBox.Visibility = VisibleIf(pattern != MotifPolygonal);
        PolygonShapeBox.Visibility = VisibleIf(pattern == MotifPolygonal);
        CellSizeBox.Visibility = VisibleIf(pattern == MotifPolygonal);
    }

    // The number boxes of the chosen motif pattern that the motif holds.
    private double[] MotifNumbers() => MotifToken() switch
    {
        MotifHatching => new[] { MotifAngleBox.Value, MotifStepBox.Value },
        MotifPolygonal => new[] { CellSizeBox.Value },
        _ => new[] { MotifStepBox.Value },
    };

    // Why the motif cannot be stored, or null when it can: the hatching angle, then the size of the chosen pattern, which is at least
    // the minimum distance (the core refuses a smaller one).
    private string? MotifProblem()
    {
        string pattern = MotifToken();
        if (pattern == MotifHatching && AngleProblem(MotifAngleBox.Value) is { } angleProblem)
            return angleProblem;
        return pattern == MotifPolygonal
            ? StepProblem("Cell size (mm)", CellSizeBox.Value, MinDistanceBox.Value)
            : StepProblem("Motif step (mm)", MotifStepBox.Value, MinDistanceBox.Value);
    }

    // The size box of the chosen motif pattern: the cell size of polygonal patterns, the step or spacing of the others.
    private NumberBox MotifSizeBox() => MotifToken() == MotifPolygonal ? CellSizeBox : MotifStepBox;

    private string DetectorToken() => EdgeDetectorBox.SelectedItem is ComboBoxItem { Tag: string detector } ? detector : DetectorCanny;

    // The method of Density the radio buttons hold, or `fallback` while none is chosen.
    private string DensityToken(string fallback) =>
        DensityRadio.SelectedItem is RadioButton { Tag: string method } ? method : fallback;

    // The Density options of a fill: the method and the percent. The other members of the fill are kept.
    internal static ComputeNailsParams WithDensity(ComputeNailsParams fill, string method, double percent) =>
        fill with { DensityMethod = method, DensityPercent = percent };

    // Why the percent of Density cannot be stored, or null when it can: a number from 0 to 100 (the core checks the same).
    internal static string? PercentProblem(double percent) =>
        double.IsFinite(percent) && percent >= 0 && percent <= MaxPercent ? null : "The percent must be a number from 0 to 100.";

    // The Edge options of a fill: the detector and the thresholds, the thresholds as whole numbers. The other members of the fill
    // are kept, the black and white threshold among them.
    internal static ComputeNailsParams WithEdge(ComputeNailsParams fill, string detector, double low, double high) =>
        fill with { Detector = detector, LowThreshold = WholeOf(low), HighThreshold = WholeOf(high) };

    // A number rounded to a whole number, clamped to the int range.
    private static int WholeOf(double value) => (int)Math.Round(Math.Clamp(value, int.MinValue, int.MaxValue));

    // Why the thresholds of Edge cannot be stored, or null when they can: whole numbers from 0 to 255, the high one at least the low
    // one. The core checks the same rule.
    internal static string? EdgeThresholdsProblem(double low, double high)
    {
        if (!IsThreshold(low) || !IsThreshold(high))
            return "The thresholds must be whole numbers from 0 to 255.";
        return high < low ? "The high threshold must be at least the low threshold." : null;
    }

    // Whether a threshold is a whole number from 0 to 255. NaN and the infinities are not.
    private static bool IsThreshold(double value) =>
        double.IsFinite(value) && value == Math.Floor(value) && value >= 0 && value <= MaxThreshold;

    // The numbers of the options of a fill, in the number boxes that the fill shows. The numbers of the other fills are not read.
    private IEnumerable<double> OptionNumbers(string fill) => fill switch
    {
        JobsEntry.PlacementEdge => new[] { EdgeLowBox.Value, EdgeHighBox.Value },
        JobsEntry.PlacementDensity => new[] { DensityPercentBox.Value },
        JobsEntry.PlacementMotif => MotifNumbers(),
        JobsEntry.PlacementMesh => new[] { GridSpacingBox.Value },
        _ => Array.Empty<double>(),
    };

    // Whether every number box of the chosen fill holds a number. An empty box reads as NaN.
    private bool NumbersFilled(string fill) =>
        new[] { MaxNailsBox.Value, DiameterBox.Value, MinDistanceBox.Value }.Concat(OptionNumbers(fill))
            .All(value => !double.IsNaN(value));

    // The reason the anchored rules cannot be stored, or null. The number boxes count only while a fill is chosen. A maximum number of
    // nails that is not a whole number in its range is refused with its reason, as on Fixed nails (SupportsPage.FixedProblem). A motif
    // step or a grid spacing below the minimum distance is refused too (StepProblem).
    private string? AnchoredProblem()
    {
        string? fill = CurrentFill();
        if (fill == null)
            return null;
        if (!NumbersFilled(fill))
            return NumbersNeeded;
        if (MaxNailsRule.Problem(MaxNailsBox.Value) is string countProblem)
            return countProblem;
        return fill switch
        {
            JobsEntry.PlacementEdge => EdgeThresholdsProblem(EdgeLowBox.Value, EdgeHighBox.Value),
            JobsEntry.PlacementDensity => PercentProblem(DensityPercentBox.Value),
            JobsEntry.PlacementMotif => MotifProblem(),
            JobsEntry.PlacementMesh => StepProblem("Grid spacing (mm)", GridSpacingBox.Value, MinDistanceBox.Value),
            _ => null,
        };
    }

    // Stores the anchored rules when a set and a fill are chosen and the numbers are filled. Until a fill is chosen, nothing is
    // stored. True when nothing needs storing, or the rules are stored.
    private async Task<bool> StoreAnchoredAsync(EditedImage edited)
    {
        if (CurrentFill() == null)
            return true;
        if (AnchoredProblem() != null)
            return false;
        return await SaveAnchoredAsync("Edit of \"" + edited.Facts.Name + "\"");
    }

    // Stores the anchored rules of the controls on the chosen set. True when stored.
    private async Task<bool> SaveAnchoredAsync(string operation)
    {
        if (CurrentFill() == null)
            throw new InvalidOperationException("The anchored choice is made before the editor is saved.");
        AnchoredSet set = ChosenSet() ?? throw new InvalidOperationException("The anchored set is chosen before the editor is saved.");
        AnchoredRules rules = ReadRules(_rules ?? throw new InvalidOperationException("A fill chosen on the page has its rules."));
        (SessionResult result, string? problem) = await JobsEntry.SetAnchoredRulesAsync(Session, set, rules);
        if (result.Succeeded)
            return true;
        return Refused(result, problem, operation, result.Unchanged, "Correct the anchored nails, then try again.");
    }

    // ---- the anchored sets of the image ----

    // The anchored sets of an image, in identifier order: the sets of the other images are left out (ADR 0048).
    internal static IReadOnlyList<AnchoredSet> OwnSets(IEnumerable<AnchoredSet> sets, uint image) =>
        sets.Where(set => set.Image == image).ToList();

    // The name a new set takes: DefaultSetBaseName with the lowest number from 1 whose name no set of the image holds.
    internal static string DefaultSetName(IEnumerable<string> usedNames)
    {
        var used = new HashSet<string>(usedNames, StringComparer.Ordinal);
        for (int number = 1; ; number++)
        {
            string name = DefaultSetBaseName + " " + number.ToString(CultureInfo.InvariantCulture);
            if (!used.Contains(name))
                return name;
        }
    }

    // The page's text for a refusal of a name another set of the image uses (the core says so). Other refusals pass through.
    internal static string SetNameMessage(string text) =>
        text.Contains("is already used by another set", StringComparison.Ordinal) ? DuplicateSetNameText : text;

    // The note under the dropdown of a set that Strings use: the set is read only, and the note names those Strings. Empty when no
    // String uses it.
    internal static string SetUsersNote(string name, IReadOnlyList<string> users)
    {
        if (users.Count == 0)
            return string.Empty;
        var quoted = users.Select(user => "\"" + user + "\"").ToList();
        string names = quoted.Count == 1 ? quoted[0] : string.Join(", ", quoted.Take(quoted.Count - 1)) + " and " + quoted[^1];
        return users.Count == 1
            ? "\"" + name + "\" is read only: the String " + names + " uses it."
            : "\"" + name + "\" is read only: the Strings " + names + " use it.";
    }

    // The note of the Anchored nails tab for the image as the project holds it: a Solid shape image with no set needs one. Null when no
    // note is due (ImageSetRules).
    private string? NeedsSetNote() =>
        _edited is { } edited ? ImageSetRules.MissingSetNote(TypeToken(edited.Current.Type), _sets.Count) : null;

    // The set dropdown is on when the image has a set and no reason keeps the editor off.
    internal static bool SetBoxEnabled(int setCount, string? offReason) => offReason == null && setCount > 0;

    // The chosen set of the image, or null while none is chosen.
    private AnchoredSet? ChosenSet() => _sets.FirstOrDefault(set => set.Id == _setId);

    // The name of the chosen set, or an empty text while none is chosen.
    private string CurrentSetName() => ChosenSet()?.Name ?? string.Empty;

    // The rules of the chosen set, or null when it has none or none is chosen.
    private AnchoredRules? ChosenRules() => _setId is uint set ? JobsEntry.AnchoredRulesOf(Session, set) : null;

    // The names of the Strings that use the chosen set (ImageSource.Sets). A set that a String uses is read only.
    private IReadOnlyList<string> UsersOfChosenSet()
    {
        if (_edited is not { } edited || _setId is not uint set
            || !JobsEntry.NailSourcesOf(Session).Images.TryGetValue(edited.Facts.Id, out ImageSource? source))
            return Array.Empty<string>();
        return source.Sets.FirstOrDefault(item => item.Id == set)?.BlockedBy.Select(block => block.Name).ToArray()
            ?? Array.Empty<string>();
    }

    // Shows the sets of the image in the dropdown, with the chosen one. The items are rebuilt only when the names change: a rebuild
    // while the box is typed in would break the typing.
    private void ShowAnchoredSetNames()
    {
        var listed = _sets.Select(set => (set.Id, set.Name)).ToList();
        Quietly(() =>
        {
            if (!listed.SequenceEqual(_listedSets))
            {
                AnchoredSetBox.Items.Clear();
                foreach ((uint id, string name) in listed)
                    AnchoredSetBox.Items.Add(SetEntry(id, name));
                _listedSets = listed;
            }
            AnchoredSetBox.SelectedItem = AnchoredSetBox.Items.OfType<ComboBoxItem>()
                .FirstOrDefault(item => item.Tag is uint tag && tag == _setId);
            AnchoredSetBox.Text = CurrentSetName();
        });
    }

    // An entry of the dropdown of the sets: the identifier of the set as its tag, and its name, which is its accessible name too.
    private static ComboBoxItem SetEntry(uint id, string name)
    {
        var item = new ComboBoxItem { Tag = id, Content = new TextBlock { Text = name } };
        AutomationProperties.SetName(item, name);
        return item;
    }

    // Shows the chosen set: the dropdown, the Fill list for the type in the box with the fill of its rules, the values, the groups,
    // the state of the controls and its preview. Runs when the set changes or the editor opens, never after a value commit.
    private void ShowAnchoredSetLayout()
    {
        if (_edited == null)
            return;
        ShowAnchoredSetNames();
        ShowAnchoredChoices(TypeToken(TagOf(EditTypeBox)), _rules?.Fill.Placement);
        ShowAnchoredValues();
        ShowAnchoredFields();
        ApplyEditorState();
        RefreshAnchoredPreview();
    }

    // Chooses the set `set` of the image: its rules are loaded and its layout is shown.
    private void ChooseSet(uint set)
    {
        _setId = set;
        _rules = ChosenRules();
        ShowAnchoredSetLayout();
    }

    // Enter and the loss of focus of the text box of the dropdown store the name typed in it. The hooks are removed before they are
    // added, so a second load keeps one hook.
    private void HookSetNameBox()
    {
        if (FindNameBox(AnchoredSetBox) is not { } box)
            return;
        box.KeyDown -= AnchoredSetBox_KeyDown;
        box.KeyDown += AnchoredSetBox_KeyDown;
        box.LostFocus -= AnchoredSetBox_LostFocus;
        box.LostFocus += AnchoredSetBox_LostFocus;
    }

    // The text box that edits the dropdown (its template part EditableText), or null when the template has none.
    private static TextBox? FindNameBox(DependencyObject parent)
    {
        for (int i = 0; i < Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            DependencyObject child = Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChild(parent, i);
            if (child is TextBox { Name: "EditableText" } box)
                return box;
            if (FindNameBox(child) is { } found)
                return found;
        }
        return null;
    }

    // Focuses the name in the dropdown with its whole text selected, so that the name typed next replaces it.
    private void SelectSetName()
    {
        if (FindNameBox(AnchoredSetBox) is not { } box)
            return;
        box.Focus(FocusState.Programmatic);
        box.SelectAll();
    }

    // The name typed in the dropdown is stored on Enter or when the box loses focus. A blank name is not stored: the box shows the name
    // the set has. A name is stored only when it differs from the stored one.
    private async Task CommitSetNameAsync()
    {
        if (_quiet || _edited == null || _setId is not uint set)
            return;
        string name = AnchoredSetBox.Text.Trim();
        if (name.Length == 0)
            ShowAnchoredSetNames();
        else if (name != CurrentSetName())
            await CommitAsync(_ => RenameSetAsync(set, name));
    }

    // Renames a set. The core refuses a name another set of the image uses, and the page shows its text.
    private async Task<bool> RenameSetAsync(uint set, string name)
    {
        SessionResult renamed = await Session.EditAsync(editor => Native.EditorAnchoredRename(editor, set, name));
        string operation = "Rename of the anchored nail set \"" + CurrentSetName() + "\"";
        return renamed.Succeeded
            || Refused(renamed, SetNameMessage(renamed.Reason), operation, renamed.Unchanged, "Type another name, then press Enter.");
    }

    // Adds a set to the image, named with the lowest free number, and chooses it. A new set has no fill, so no rules, until
    // one is picked.
    private async Task<bool> AddSetAsync(EditedImage edited)
    {
        uint image = edited.Facts.Id;
        string json = new JsonObject { ["name"] = DefaultSetName(_sets.Select(set => set.Name)) }.ToJsonString();
        uint added = 0;
        SessionResult result = await Session.EditAsync(editor => Native.EditorAddAnchored(editor, image, json, out added));
        if (!result.Succeeded)
            return Refused(result, null, "Add of an anchored nail set", result.Unchanged, "Try again.");
        _setId = added;
        return true;
    }

    // Removes a set through the dependents dialog, which lists the Strings it removes and asks first. True when removed. The last set of
    // a Solid shape image is kept, as the image needs one (ImageSetRules): the refusal is shown before the dialog opens.
    private async Task<bool> RemoveSetAsync(EditedImage edited, uint set, string name)
    {
        string operation = "Removal of the anchored nail set \"" + name + "\"";
        if (ImageSetRules.RemovalProblem(TypeToken(edited.Current.Type), _sets.Count) is { } problem)
        {
            Notice.Error(operation, problem, ImageSetRules.LastSetUnchanged, ImageSetRules.LastSetNextStep);
            return false;
        }
        SessionResult removed = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorRemoveItem(editor, Native.KindAnchored, set, confirm),
            Native.KindAnchored, set, DependentsChange.Remove, "Removing the anchored nail set \"" + name + "\"");
        if (removed.Cancelled)
            return false;
        return removed.Succeeded || Refused(removed, null, operation, removed.Unchanged, "Try again.");
    }

    // ---- events ----

    // A set is picked in the dropdown. The pending values of the set shown are stored first. A set is left only when its values are
    // valid: otherwise the dropdown shows the set shown again, and the reason shows under the fields.
    private async void AnchoredSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited == null || AnchoredSetBox.SelectedItem is not ComboBoxItem { Tag: uint id } || id == _setId)
            return;
        await FlushStoresAsync();
        if (AnchoredProblem() != null)
        {
            ShowAnchoredSetNames();
            ApplyEditorState();
            return;
        }
        ChooseSet(id);
    }

    private async void AnchoredSetBox_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (FieldGate.IsCommitKey(e.Key))
            await CommitSetNameAsync();
    }

    private async void AnchoredSetBox_LostFocus(object sender, RoutedEventArgs e) => await CommitSetNameAsync();

    // + adds a set named with the lowest free number, and shows it with its name selected: the name is typed over.
    private async void AnchoredAddSet_Click(object sender, RoutedEventArgs e)
    {
        if (_edited == null || !await CommitAsync(AddSetAsync))
            return;
        ShowAnchoredSetLayout();
        SelectSetName();
    }

    // - removes the chosen set. The pending values are stored first, so the set removed is the set shown.
    private async void AnchoredRemoveSet_Click(object sender, RoutedEventArgs e)
    {
        await FlushStoresAsync();
        if (_edited == null || ChosenSet() is not { } set)
            return;
        if (await CommitAsync(edited => RemoveSetAsync(edited, set.Id, set.Name)))
            ShowAnchoredSetLayout();
    }

    // A fill is picked: its rules take the defaults of the fill, and a new seed.
    private async void AnchoredFill_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited == null || CurrentFill() is not { } fill)
            return;
        _rules = DefaultRules(fill);
        ShowAnchoredValues();
        ShowAnchoredFields();
        ApplyEditorState();
        RefreshAnchoredPreview();
        await CommitAsync(StoreAnchoredAsync);
    }

    // Opening one of the two groups closes the other, so one group is open at a time.
    private void AnchoredGroup_Expanding(Expander sender, ExpanderExpandingEventArgs args)
    {
        Expander other = sender == NailsSection ? FillOptionsSection : NailsSection;
        other.IsExpanded = false;
    }

    // The width is committed when the box commits its value (Enter, lost focus or a spin): the height follows at once.
    private async void Width_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_quiet || _edited == null)
            return;
        _ = ShowHeightAsync();
        ApplyEditorState();
        RefreshAnchoredPreview();
        await CommitAsync(StoreWidthAsync);
    }

    private async void Anchored_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => await AnchoredChangedAsync();

    private async void Anchored_SelectionChanged(object sender, SelectionChangedEventArgs e) => await AnchoredChangedAsync();

    // A motif pattern is picked: Eulerian path takes its default spacing, and the controls of the pattern show.
    private async void MotifRadio_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited == null)
            return;
        if (MotifToken() == MotifEulerian)
            Quietly(() => MotifStepBox.Value = DefaultEulerianSpacingMm(MinDistanceBox.Value));
        ShowMotifFields();
        await AnchoredChangedAsync();
    }

    // An option or a number changed: the minimums of the steps follow the minimum distance, then the rules are stored when they are valid.
    private async Task AnchoredChangedAsync()
    {
        if (_quiet || _edited == null)
            return;
        ShowStepMinimums(CurrentFill());
        ApplyEditorState();
        RefreshAnchoredPreview();
        await CommitAsync(StoreAnchoredAsync);
    }
}
