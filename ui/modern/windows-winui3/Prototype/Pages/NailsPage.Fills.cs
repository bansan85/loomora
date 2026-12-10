// The fills of the Nails page (contracts/nails-page.md, sections 3 to 5): the six fills with their availability and storage
// badge, the parameters of the chosen fill, and the run and the save through NailsSession. The availability, the refusals and
// the storage come from NailsSession. The page only shows them, and keeps the state of the choices.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The fills, by their UI names (contracts/nails-page.md, section A of tasks.md). The mesh fill is the grid that follows the contours.
    private const string FillOutline = "outline";
    private const string FillGrid = "grid";
    private const string FillEdge = "edge";
    private const string FillDensity = "density";
    private const string FillMotif = "motif";
    private const string FillMesh = "mesh";

    // The method of the density fill and the pattern of the motif fill, by the suffix of their automation ids.
    private const string DensityBlue = "blue";
    private const string DensityVoronoi = "voronoi";
    private const string DensityPoisson = "poisson";
    private const string MotifHatching = "hatching";
    private const string MotifTriangulation = "triangulation";

    // The shapes of a zone that the page creates.
    private const string ShapeRectangle = "rectangle";
    private const string ShapeCircle = "circle";

    // The picture types of the Images page, which are also the picture types FillsFor takes.
    private const string PhotographType = "photograph";
    private const string SolidShapesType = "solid_shapes";
    private const string NoPictureType = "none";

    private const string MotifReason = "needs the Motif placement of spec 010";
    private const string StoredNote = "The nails are stored in the zone and shared by every composition that uses it.";
    private const string RecomputedNote = "The nails are recomputed when needed. Nothing is stored. The same inputs give the same nails.";

    // The Motif placement of spec 010 is in core/src/c_api_placement.cpp (T001 reported motif: present), so the motif fill is enabled.
    private static readonly bool MotifPlacementPresent = true;

    // The kind of picture of a composition: a photograph, solid shapes, or none.
    private enum PictureKind
    {
        None,
        Photograph,
        SolidShapes,
    }

    private static PictureKind PictureOf(string tag) => tag switch
    {
        "photograph" => PictureKind.Photograph,
        "solid" => PictureKind.SolidShapes,
        _ => PictureKind.None,
    };

    // The picture type of the Images page for an image, read only. An image with no type counts as no picture.
    private static PictureKind KindOf(ImageItem image) => JobsEntry.ImageType(Session, image.Id) switch
    {
        PhotographType => PictureKind.Photograph,
        SolidShapesType => PictureKind.SolidShapes,
        _ => PictureKind.None,
    };

    private static string TypeOf(PictureKind kind) => kind switch
    {
        PictureKind.Photograph => PhotographType,
        PictureKind.SolidShapes => SolidShapesType,
        _ => NoPictureType,
    };

    // The first picture of a kind on the Images page, or null when the page has none of that kind.
    private ImageItem? FirstImageOf(PictureKind kind) =>
        kind == PictureKind.None ? null : _images.FirstOrDefault(image => KindOf(image) == kind);

    // A fill whose nails depend on the picture: they are recomputed from the composition and never stored.
    private static bool IsDependentFill(string fill) => fill is FillEdge or FillDensity or FillMotif or FillMesh;

    private static string FillLabel(string fill) => fill switch
    {
        FillOutline => "Outline",
        FillGrid => "Grid",
        FillEdge => "Along the contour",
        FillDensity => "Density",
        FillMotif => "Motif",
        FillMesh => "Grid following the contours",
        _ => fill,
    };

    private static string StorageBadge(bool dependent) => dependent ? "Recomputed on use" : "Stored in the zone";

    // The storage note of step 5, for the chosen fill.
    private static string StorageNote(string fill) => IsDependentFill(fill) ? RecomputedNote : StoredNote;

    private IReadOnlyList<(RadioButton Button, string Fill)> FillButtons() => new[]
    {
        (OutlineRadio, FillOutline),
        (GridRadio, FillGrid),
        (EdgeRadio, FillEdge),
        (DensityRadio, FillDensity),
        (MotifRadio, FillMotif),
        (MeshRadio, FillMesh),
    };

    // The availability of a fill for the chosen picture kind. The motif fill is refused while the Motif placement of spec 010 is absent.
    private FillAvailability AvailabilityOf(string fill)
    {
        FillAvailability entry = _nails.FillsFor(TypeOf(_picture)).First(candidate => candidate.Fill == fill);
        return fill == FillMotif && !MotifPlacementPresent ? entry with { Allowed = false, Reason = MotifReason } : entry;
    }

    // The reason a fill cannot be chosen for the chosen picture kind, or null when it can.
    private string? FillRefusal(string fill) => AvailabilityOf(fill) is { Allowed: false } entry ? entry.Reason : null;

    // Enables the fills that the picture kind allows. Each fill shows its storage badge. A disabled one gives its reason.
    private void ShowFills()
    {
        Quietly(() =>
        {
            foreach ((RadioButton button, string fill) in FillButtons())
            {
                FillAvailability entry = AvailabilityOf(fill);
                button.IsEnabled = entry.Allowed;
                button.IsChecked = fill == _fill;
                button.Content = $"{FillLabel(fill)} ({StorageBadge(entry.Dependent)})";
                ToolTipService.SetToolTip(button, entry.Allowed ? null : entry.Reason);
                AutomationProperties.SetHelpText(button, entry.Allowed ? StorageBadge(entry.Dependent) : entry.Reason);
            }
        });
    }

    // The parameters of the chosen fill only: the density method, the motif pattern, or the grid spacing of the grid fills.
    private void ShowParameters()
    {
        DensityOptions.Visibility = VisibleIf(_fill == FillDensity);
        MotifOptions.Visibility = VisibleIf(_fill == FillMotif);
        GridOptions.Visibility = VisibleIf(_fill is FillGrid or FillMesh);
        Quietly(() =>
        {
            DensityBlueRadio.IsChecked = _densityMethod == DensityBlue;
            DensityVoronoiRadio.IsChecked = _densityMethod == DensityVoronoi;
            DensityPoissonRadio.IsChecked = _densityMethod == DensityPoisson;
            MotifHatchingRadio.IsChecked = _motifPattern == MotifHatching;
            MotifTriangulationRadio.IsChecked = _motifPattern == MotifTriangulation;
        });
    }

    private void Fill_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: string fill })
            return;
        _fill = fill;
        ShowParameters();
        DraftChanged();
    }

    private void Density_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: string method })
            return;
        _densityMethod = method;
        DraftChanged();
    }

    private void Motif_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading || sender is not RadioButton { Tag: string pattern })
            return;
        _motifPattern = pattern;
        DraftChanged();
    }

    // The spacing of the chosen fill: the step of the motif fill, or the grid spacing of the other fills. CompositionDraft has one
    // spacing member for both.
    private double SpacingMm => _fill == FillMotif ? MotifStepBox.Value : GridSpacingBox.Value;

    // Whether every number box of the chosen fill holds a number. An empty box reads as NaN.
    private bool NumbersFilled() =>
        new[]
        {
            WidthBox.Value, HeightBox.Value, OffsetXBox.Value, OffsetYBox.Value,
            CountBox.Value, DiameterBox.Value, MinDistanceBox.Value, SpacingMm,
        }.All(value => !double.IsNaN(value));

    // The reason the run and the save cannot start, or null when they can. The core gives the ranges of the values.
    private string? RunProblem()
    {
        if (ChosenFrame == null)
            return NoSupport;
        return NumbersFilled() ? null : NumbersNeeded;
    }

    // A whole number of a number box, clamped to the int range (the core refuses the out-of-range values).
    private static int Whole(NumberBox box) => (int)Math.Round(Math.Clamp(box.Value, int.MinValue, int.MaxValue));

    private ZoneDraft ZoneDraftOf(FrameInfo support)
    {
        double width = WidthBox.Value;
        double height = _shape == ShapeCircle ? width : HeightBox.Value;
        return new ZoneDraft(null, (int)support.Id, _zoneName, _shape, width, height,
            OffsetXBox.Value, OffsetYBox.Value, MinDistanceBox.Value);
    }

    // The composition carries no offset: the offset belongs to the zone (ADR 0038), so both offsets are zero.
    private CompositionDraft CompositionDraftOf(FrameInfo support) => new CompositionDraft(
        _compositionId,
        (int)support.Id,
        _zoneId ?? throw new InvalidOperationException("The zone is stored before its composition is run or saved."),
        _imageId is uint imageId ? (int?)(int)imageId : null,
        0,
        0,
        _fill,
        _densityMethod,
        _motifPattern,
        SpacingMm,
        Whole(CountBox),
        DiameterBox.Value,
        MinDistanceBox.Value,
        BrightnessSlider.Value);

    private async void Generate_Click(object sender, RoutedEventArgs e) => await GenerateAsync();

    private async void Save_Click(object sender, RoutedEventArgs e) => await SaveAsync();

    // Runs the fill of the composition and shows its report. A zone-only fill stores its nails in the zone. A picture-dependent fill
    // keeps its nails in memory, and the stage draws them until a choice changes.
    private async Task GenerateAsync()
    {
        if (ChosenFrame is not FrameInfo support)
            return;
        SetBusy(true);
        try
        {
            ShowRefusal(null);
            if (!await StoreZoneAsync(support))
                return;
            FillRunResult result = await _nails.RunFillAsync(CompositionDraftOf(support), _lifetime.Token);
            if (result.Succeeded)
            {
                _runNails = result.Nails.Select(nail => new LayoutNailMm((int)nail.Id, nail.X, nail.Y, nail.Diameter)).ToList();
                ReportText.Text = result.Report;
            }
            else
            {
                _runNails = null;
                ReportText.Text = string.Empty;
                ShowRefusal(result.Report);
            }
            ReloadItems();
            await ShowStageAsync();
        }
        catch (OperationCanceledException)
        {
            // The page was left while the run was pending: its result is dropped.
        }
        finally
        {
            SetBusy(false);
        }
    }

    // Saves the zone when it is new, then the composition. A saved new composition is listed after the wizard closes, because
    // the draft does not carry its name and the session gives its id.
    private async Task SaveAsync()
    {
        if (ChosenFrame is not FrameInfo support)
            return;
        SetBusy(true);
        try
        {
            ShowRefusal(null);
            if (!await StoreZoneAsync(support))
                return;
            SaveResult saved = await _nails.SaveCompositionAsync(CompositionDraftOf(support), _lifetime.Token);
            if (!saved.Succeeded)
            {
                ShowRefusal(saved.Message);
                return;
            }
            ReloadItems();
            CloseWizard();
            ShowRefusal("Composition saved.");
        }
        catch (OperationCanceledException)
        {
            // The page was left while the save was pending: nothing is shown.
        }
        finally
        {
            SetBusy(false);
        }
    }

    // Saves the new zone the first time a run or a save needs it, then reads its id back by its name. Once stored, the zone is
    // read only in the wizard. Returns false when the zone is refused, with the reason shown.
    private async Task<bool> StoreZoneAsync(FrameInfo support)
    {
        if (_zoneId != null)
            return true;
        ZoneDraft draft = ZoneDraftOf(support);
        SaveResult saved = await _nails.SaveZoneAsync(draft, _lifetime.Token);
        if (!saved.Succeeded)
        {
            ShowRefusal(saved.Message);
            return false;
        }
        ReloadItems();
        ZoneSummary? zone = _zones.FirstOrDefault(candidate => candidate.FrameId == (int)support.Id && candidate.Name == draft.Name);
        if (zone == null)
        {
            ShowRefusal("The zone was saved, but the list of zones does not show it.");
            return false;
        }
        _zoneId = zone.Id;
        ShowZoneOptions();
        ShowZoneStep();
        return true;
    }
}
