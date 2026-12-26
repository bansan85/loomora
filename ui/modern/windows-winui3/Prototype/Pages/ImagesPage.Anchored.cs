// The Anchored nails sub-tab of the image editor (spec 014 FR-013 to FR-016): the fill of the anchored rules of the image, its
// options, the nail diameter, the minimum distance and the maximum number of nails. "No anchored nails" removes the rules.
// The Fill list follows the image type, and the Strings that use the image on fixed nails (FR-014, FR-014a). Nothing is
// placed on this tab: the String runs place the nails. The rules are stored as they change (StoreAnchoredAsync). The width
// of the image, in centimetres, sits above the Fill list: it is stored on commit (StoreWidthAsync).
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

namespace Loomora.WinUI.Prototype.Pages;

// One choice of the Fill list: its token, its text, and whether the person can pick it.
internal sealed record AnchoredChoice(string Fill, string Text, bool Allowed);

public sealed partial class ImagesPage
{
    // The choice that removes the anchored rules of the image. It is listed first.
    internal const string NoAnchoredFill = "none";

    // The range and the default of the maximum number of nails of a set of anchored rules (spec FR-015).
    internal const int MaxNailsMinimum = 5;
    internal const int MaxNailsMaximum = 100000;
    internal const int MaxNailsDefault = 500;
    internal const string MaxNailsHint = "Required, 5 to 100,000, default 500";

    // The defaults of the options of a picked fill (spec 012 FR-020, the values of the Nailing area tab).
    private const string DensityBlue = "blue_noise";
    private const string DensityVoronoi = "voronoi_halftoning";
    private const string DensityPoisson = "poisson_disk_sampling";
    private const string MotifHatching = "hatching";
    private const string MotifTriangulation = "triangulation";
    private const double DefaultDiameterMm = 1;
    private const double DefaultMinDistanceMm = 1;
    private const double DefaultGridSpacingMm = 5;
    private const double DefaultMotifStepMm = 5;
    private const string DetectorCanny = "canny";
    private const string DetectorSobel = "sobel";

    // The largest Edge threshold, and the largest Density percent, as the core accepts them.
    internal const double MaxThreshold = 255;
    internal const double MaxPercent = 100;

    private const string NumbersNeeded = "The anchored nails need a value in each number box.";

    // The side of the placement icon of a fill, and the square it is centred in, in px (PlacementIcons draws in 36 px).
    private const double FillIconSize = 36;
    private const double FillThumbnailSize = 40;

    // The fills of the Fill list after "No anchored nails", in their order.
    private static readonly string[] AnchoredOrder =
    {
        JobsEntry.PlacementEdge, JobsEntry.PlacementDensity, JobsEntry.PlacementMotif, JobsEntry.PlacementMesh,
    };

    // The anchored rules of the editor: the rules the image holds, or those of a fill just picked. Null for no rules.
    private AnchoredRules? _rules;

    // The name of a fill as the page shows it: in the Fill list, and in the notice of a reset.
    internal static string AnchoredLabel(string fill) => fill switch
    {
        NoAnchoredFill => "No anchored nails",
        JobsEntry.PlacementEdge => "Edge",
        JobsEntry.PlacementDensity => "Density",
        JobsEntry.PlacementMotif => "Motif",
        JobsEntry.PlacementMesh => "Grid following the contours",
        _ => fill,
    };

    // The Fill list: "No anchored nails" first, then the fills the image type allows, among Edge, Density, Motif and Grid following
    // the contours. A fill that Strings with fixed nails block is disabled with the names of those Strings. "No anchored nails"
    // stays available.
    internal static IReadOnlyList<AnchoredChoice> AnchoredChoices(IReadOnlyList<FillAvailability> fills,
                                                                  IReadOnlyList<string> blockedBy)
    {
        var choices = new List<AnchoredChoice> { new AnchoredChoice(NoAnchoredFill, AnchoredLabel(NoAnchoredFill), true) };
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
        if (choice.Fill != NoAnchoredFill)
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

    // The notice of a type change that reset the anchored fill: the core reason of the fill, and the fill the rules now hold.
    // Null when the type change reset nothing. The core reason is used as it is, without its last full stop.
    internal static string? FillResetNotice(string? resetFrom, string storedFill, string reason)
    {
        if (resetFrom == null)
            return null;
        string cause = reason.EndsWith('.') ? reason[..^1] : reason;
        return "Fill set to " + AnchoredLabel(storedFill) + ". " + AnchoredLabel(resetFrom) + " " + cause + ".";
    }

    // The notice of a type change that reset the anchored fill: the rules now hold the fill the core set.
    private void ShowFillReset(uint id, string type, string resetFrom)
    {
        _rules = JobsEntry.AnchoredRulesOf(Session, id);
        string reason = JobsEntry.AnchoredFillsFor(type).FirstOrDefault(entry => entry.Fill == resetFrom)?.Reason ?? string.Empty;
        _resetNotice = FillResetNotice(resetFrom, _rules?.Fill.Placement ?? JobsEntry.PlacementEdge, reason);
    }

    // The controls of the anchored rules, the width and the Fill list first. They are off with the reason while editing is blocked.
    private Control[] AnchoredControls() => new Control[]
    {
        AnchoredFillBox, EdgeDetectorBox, EdgeLowBox, EdgeHighBox, DensityRadio, DensityPercentBox, MotifRadio, MotifStepBox,
        GridSpacingBox, DiameterBox, MinDistanceBox, MaxNailsBox, WidthCmBox,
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

    // The token of the fill the Fill list shows, or null while no choice is made (a new image).
    private string? CurrentFill() => AnchoredFillBox.SelectedItem is ComboBoxItem { Tag: string fill } ? fill : null;

    // The Fill list of the image `id` under the type `type`, with `select` chosen (null for none).
    private void ShowAnchoredChoices(uint id, string type, string? select)
    {
        IReadOnlyList<AnchoredChoice> choices = AnchoredChoices(JobsEntry.AnchoredFillsFor(type), BlockedNamesOf(id));
        Quietly(() =>
        {
            AnchoredFillBox.Items.Clear();
            foreach (AnchoredChoice choice in choices)
                AnchoredFillBox.Items.Add(FillEntry(choice));
            AnchoredFillBox.SelectedItem = AnchoredFillBox.Items.OfType<ComboBoxItem>().FirstOrDefault(item => (item.Tag as string) == select);
        });
    }

    // The names of the Strings that block the anchored fills of the image `id`: those on fixed nails with its support.
    private IReadOnlyList<string> BlockedNamesOf(uint id) =>
        JobsEntry.NailSourcesOf(Session).Images.TryGetValue(id, out ImageSource? source)
            ? source.BlockedBy.Select(block => block.Name).ToArray()
            : Array.Empty<string>();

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
            GridSpacingBox.Value = rules?.Fill.GridSpacingMm ?? DefaultGridSpacingMm;
            MotifStepBox.Value = MotifStepOf(rules?.Fill.Motif) ?? DefaultMotifStepMm;
            DensityRadio.SelectedIndex = rules?.Fill.DensityMethod switch
            {
                DensityVoronoi => 1,
                DensityPoisson => 2,
                _ => 0,
            };
            MotifRadio.SelectedIndex = MotifPatternOf(rules?.Fill.Motif) == MotifTriangulation ? 1 : 0;
        });
    }

    // The header of the options group of a fill: the name of the fill, for a fill with options on this page. Null for no fill and
    // No anchored nails: the group is hidden then.
    internal static string? FillOptionsHeader(string? fill) => fill switch
    {
        JobsEntry.PlacementEdge or JobsEntry.PlacementDensity or JobsEntry.PlacementMotif or JobsEntry.PlacementMesh => AnchoredLabel(fill),
        _ => null,
    };

    // The layout of the chosen fill: its fields, its options group and the expanded state of the two groups. None while no fill is
    // chosen (FR-014). A shown fill opens the Nails group and closes the options group. It runs when the fill changes or the editor
    // opens an image, never after a value commit.
    internal void ShowAnchoredFields()
    {
        string? fill = CurrentFill();
        string? options = FillOptionsHeader(fill);
        AnchoredFields.Visibility = VisibleIf(fill != null && fill != NoAnchoredFill);
        DensityOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementDensity);
        MotifOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementMotif);
        GridSpacingBox.Visibility = VisibleIf(fill == JobsEntry.PlacementMesh);
        EdgeOptions.Visibility = VisibleIf(fill == JobsEntry.PlacementEdge);
        FillOptionsSection.Visibility = VisibleIf(options != null);
        FillOptionsSection.Header = options;
        AutomationProperties.SetName(FillOptionsSection, options ?? string.Empty);
        FillOptionsSection.IsExpanded = false;
        NailsSection.IsExpanded = true;
    }

    // The default rules of a fill picked on the page: its defaults, a new seed (research R16), and the maximum and the sizes of
    // spec FR-015.
    private static AnchoredRules DefaultRules(string fill) => new AnchoredRules(
        ComputeNailsParams.Default with
        {
            Placement = fill,
            Count = MaxNailsDefault,
            Seed = JobsEntry.NewSeed(),
            DensityMethod = DensityBlue,
            GridSpacingMm = DefaultGridSpacingMm,
            Motif = fill == JobsEntry.PlacementMotif ? JobsEntry.MotifObject(MotifHatching, DefaultMotifStepMm) : null,
        },
        DefaultMinDistanceMm,
        DefaultDiameterMm);

    // The pattern of a motif object (JobsEntry.MotifObject), hatching when it holds none.
    private static string MotifPatternOf(JsonObject? motif) =>
        motif?["pattern"] is JsonValue pattern && pattern.TryGetValue(out string? name) && name != null ? name : MotifHatching;

    // The step of a motif object in millimetres, or null when it holds none.
    private static double? MotifStepOf(JsonObject? motif)
    {
        if (motif?["hatching"] is JsonObject hatching && hatching["step_mm"] is JsonValue step && step.TryGetValue(out double stepMm))
            return stepMm;
        if (motif?["triangulation"] is JsonObject triangulation && triangulation["spacing_mm"] is JsonValue spacing
            && spacing.TryGetValue(out double spacingMm))
            return spacingMm;
        return null;
    }

    // The rules the controls hold. The members the controls do not show come from `basis`.
    private AnchoredRules ReadRules(AnchoredRules basis)
    {
        string fill = basis.Fill.Placement;
        ComputeNailsParams parameters = basis.Fill with
        {
            Count = Whole(MaxNailsBox),
            GridSpacingMm = GridSpacingBox.Value,
            Motif = fill == JobsEntry.PlacementMotif ? JobsEntry.MotifObject(MotifToken(), MotifStepBox.Value) : null,
        };
        if (fill == JobsEntry.PlacementEdge)
            parameters = WithEdge(parameters, DetectorToken(), EdgeLowBox.Value, EdgeHighBox.Value);
        if (fill == JobsEntry.PlacementDensity)
            parameters = WithDensity(parameters, DensityToken(basis.Fill.DensityMethod), DensityPercentBox.Value);
        return new AnchoredRules(parameters, MinDistanceBox.Value, DiameterBox.Value);
    }

    private string MotifToken() => MotifRadio.SelectedItem is RadioButton { Tag: string pattern } ? pattern : MotifHatching;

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

    // A whole number of a number box (the core refuses the values out of its range).
    private static int Whole(NumberBox box) => WholeOf(box.Value);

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
        JobsEntry.PlacementMotif => new[] { MotifStepBox.Value },
        JobsEntry.PlacementMesh => new[] { GridSpacingBox.Value },
        _ => Array.Empty<double>(),
    };

    // Whether every number box of the chosen fill holds a number. An empty box reads as NaN.
    private bool NumbersFilled(string fill) =>
        new[] { MaxNailsBox.Value, DiameterBox.Value, MinDistanceBox.Value }.Concat(OptionNumbers(fill))
            .All(value => !double.IsNaN(value));

    // The reason the anchored rules cannot be stored, or null. The number boxes count only while a fill is chosen.
    private string? AnchoredProblem()
    {
        string? fill = CurrentFill();
        if (fill == null || fill == NoAnchoredFill)
            return null;
        if (!NumbersFilled(fill))
            return NumbersNeeded;
        return fill switch
        {
            JobsEntry.PlacementEdge => EdgeThresholdsProblem(EdgeLowBox.Value, EdgeHighBox.Value),
            JobsEntry.PlacementDensity => PercentProblem(DensityPercentBox.Value),
            _ => null,
        };
    }

    // Stores the anchored rules when a fill is chosen and its numbers are filled. Until a choice is made (a new image), nothing is
    // stored. True when nothing needs storing, or the rules are stored.
    private async Task<bool> StoreAnchoredAsync(EditedImage edited)
    {
        if (CurrentFill() == null)
            return true;
        if (AnchoredProblem() != null)
            return false;
        return await SaveAnchoredAsync(edited.Facts.Id, "Edit of \"" + edited.Facts.Name + "\"");
    }

    // Stores the anchored rules of the controls: none for "No anchored nails". True when stored.
    private async Task<bool> SaveAnchoredAsync(uint id, string operation)
    {
        string fill = CurrentFill() ?? throw new InvalidOperationException("The anchored choice is made before the editor is saved.");
        AnchoredRules? rules = fill == NoAnchoredFill
            ? null
            : ReadRules(_rules ?? throw new InvalidOperationException("A fill chosen on the page has its rules."));
        (SessionResult result, string? problem) = await JobsEntry.SetAnchoredRulesAsync(Session, id, rules);
        if (result.Succeeded)
            return true;
        return Refused(result, problem, operation, result.Unchanged, "Correct the anchored nails, then try again.");
    }

    // ---- events ----

    // A fill is picked: its rules take the defaults of the fill, and a new seed. "No anchored nails" removes the rules.
    private async void AnchoredFill_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited == null || CurrentFill() is not { } fill)
            return;
        _rules = fill == NoAnchoredFill ? null : DefaultRules(fill);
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

    // An option or a number changed: the rules are stored when they are valid.
    private async Task AnchoredChangedAsync()
    {
        if (_quiet || _edited == null)
            return;
        ApplyEditorState();
        RefreshAnchoredPreview();
        await CommitAsync(StoreAnchoredAsync);
    }
}
