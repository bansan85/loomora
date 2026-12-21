// The fill and the options of the Nailing area tab of the Nails page (spec 012, User Story 4, FR-018 to FR-021), and the run of Generate
// (FR-022 to FR-024): the fill dropdown with its availability and reasons, the sub-options of the chosen fill, the run (which saves the
// composition first), the rename and the delete.
// The availability, the refusals and the storage come from NailsSession, and the names from the core. The page only shows them.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The fills, by their UI names (tasks.md section A). The mesh fill is the grid that follows the contours.
    private const string FillOutline = "outline";
    private const string FillGrid = "grid";
    private const string FillEdge = "edge";
    private const string FillDensity = "density";
    private const string FillMotif = "motif";
    private const string FillMesh = "mesh";

    // The density method tokens of the core (the names of ComputeNailsParams.DensityMethod) and the motif pattern tokens.
    private const string DensityBlue = "blue_noise";
    private const string DensityVoronoi = "voronoi_halftoning";
    private const string DensityPoisson = "poisson_disk_sampling";
    private const string MotifHatching = "hatching";
    private const string MotifTriangulation = "triangulation";

    // The image types of the Images page, as the core names them.
    private const string PhotographType = "photograph";
    private const string SolidShapesType = "solid_shapes";

    private const string NameMissing = "The name is missing.";
    private const string NewCompositionName = "Composition";
    private const string StoredNote = "The nails are stored in the nailing area and shared by every composition that uses it.";
    private const string RecomputedNote = "The nails are recomputed when needed. Nothing is stored. The same inputs give the same nails.";
    private const int DefaultCount = 500;
    private const double DefaultDiameterMm = 1;
    private const double DefaultMinDistanceMm = 1;
    private const double DefaultGridSpacingMm = 5;
    private const double DefaultMotifStepMm = 5;

    // The side of a placement icon in a fill entry, in px (PlacementIcons draws it in a 36 px square).
    private const double FillIconSize = 36;

    // The kind of the chosen image: a photograph, solid shapes, or none (no image, or an image with no type).
    private enum ImageKind
    {
        None,
        Photograph,
        SolidShapes,
    }

    // The image type of the Images page for an image. An image with no type counts as no image.
    private static ImageKind KindOf(ImageItem image) => JobsEntry.ImageType(Session, image.Id) switch
    {
        PhotographType => ImageKind.Photograph,
        SolidShapesType => ImageKind.SolidShapes,
        _ => ImageKind.None,
    };

    // The image kind of the chosen image (None without an image).
    private ImageKind ImageKindNow => ChosenImage is ImageItem image ? KindOf(image) : ImageKind.None;

    // The type of an image as the Images page names it, in the Image dropdown. Empty for no type.
    private static string TypeLabel(ImageKind kind) => kind switch
    {
        ImageKind.Photograph => "Photograph",
        ImageKind.SolidShapes => "Solid shapes",
        _ => string.Empty,
    };

    private static string TypeOf(ImageKind kind) => kind switch
    {
        ImageKind.Photograph => PhotographType,
        ImageKind.SolidShapes => SolidShapesType,
        _ => "none",
    };

    // A fill whose nails depend on the image: they are recomputed from the composition and never stored.
    private static bool IsDependentFill(string fill) => fill is FillEdge or FillDensity or FillMotif or FillMesh;

    // The names of the fills as the page shows them (the Fill dropdown and the list of compositions).
    private static string FillLabel(string fill) => fill switch
    {
        "" => "none",
        FillOutline => "Outline",
        FillGrid => "Grid",
        FillEdge => "Edge",
        FillDensity => "Density",
        FillMotif => "Motif",
        FillMesh => "Grid following the contours",
        _ => fill,
    };

    private static string StorageBadge(bool dependent) => dependent ? "Recomputed on use" : "Stored in the nailing area";

    // The storage note of the Nailing area tab, for the chosen fill.
    private static string StorageNote(string fill) => IsDependentFill(fill) ? RecomputedNote : StoredNote;

    // The availability of a fill for the chosen image kind, from the session (the native fill table).
    private FillAvailability AvailabilityOf(string fill) => Nails.FillsFor(TypeOf(ImageKindNow)).First(entry => entry.Fill == fill);

    // The reason a fill cannot be chosen for the chosen image, or null when it can.
    private string? FillRefusal(string fill) => AvailabilityOf(fill) is { Allowed: false } entry ? entry.Reason : null;

    // The text of a fill in the Fill dropdown: a disabled fill shows its reason in parentheses after its name.
    internal static string FillShownText(string label, FillAvailability availability) =>
        availability.Allowed ? label : $"{label} ({availability.Reason.TrimEnd('.')})";

    // The Fill dropdown: the six fills, each with its name and its storage. A fill the image does not allow is disabled with its reason.
    private void ShowFills()
    {
        var entries = new List<ComboBoxItem>();
        foreach (string fill in new[] { FillOutline, FillGrid, FillEdge, FillDensity, FillMotif, FillMesh })
        {
            FillAvailability availability = AvailabilityOf(fill);
            string label = FillLabel(fill);
            string? reason = availability.Allowed ? null : Capitalized(availability.Reason);
            UIElement content = RowOf(FillIcon(IconIndexOf(fill)), FillShownText(label, availability), StorageBadge(availability.Dependent));
            entries.Add(EntryOf(fill, label, content, "nails.fill-" + fill, reason));
        }
        Quietly(() =>
        {
            FillBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                FillBox.Items.Add(entry);
            SelectEntry(FillBox, _fill);
        });
    }

    // The placement icon of a fill (PlacementIcons.Fill): Outline 0, Edge 1, Density 2, Grid 3, Motif 4, Grid following the contours 5.
    internal static int IconIndexOf(string fill) => fill switch
    {
        FillOutline => 0,
        FillEdge => 1,
        FillDensity => 2,
        FillGrid => 3,
        FillMotif => 4,
        FillMesh => 5,
        _ => throw new ArgumentOutOfRangeException(nameof(fill), fill, "There is no icon for this fill."),
    };

    // The icon of a fill, centred in a square of ThumbnailSize as the other dropdown thumbnails are, on white as the icons of the Compute page.
    private static UIElement FillIcon(int placement)
    {
        var icon = new Canvas { Width = FillIconSize, Height = FillIconSize, Background = new SolidColorBrush(Microsoft.UI.Colors.White) };
        PlacementIcons.Fill(icon, placement);
        var frame = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        Canvas.SetLeft(icon, (ThumbnailSize - FillIconSize) / 2);
        Canvas.SetTop(icon, (ThumbnailSize - FillIconSize) / 2);
        frame.Children.Add(icon);
        return frame;
    }

    // The first letter in upper case, and no full stop at the end: the form of a help text.
    private static string Capitalized(string text)
    {
        string trimmed = text.TrimEnd('.');
        return trimmed.Length == 0 ? trimmed : char.ToUpperInvariant(trimmed[0]) + trimmed.Substring(1);
    }

    private void FillBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || FillBox.SelectedItem is not ComboBoxItem { Tag: string fill } || FillRefusal(fill) != null)
            return;
        _fill = fill;
        ShowParameters();
        Changed();
    }

    // The sub-options of the chosen fill only: the density method, the motif pattern and step, or the grid spacing.
    private void ShowParameters()
    {
        DensityOptions.Visibility = VisibleIf(_fill == FillDensity);
        MotifOptions.Visibility = VisibleIf(_fill == FillMotif);
        GridSpacingBox.Visibility = VisibleIf(_fill is FillGrid or FillMesh);
        Quietly(() =>
        {
            DensityRadio.SelectedIndex = _densityMethod switch
            {
                DensityBlue => 0,
                DensityVoronoi => 1,
                _ => 2,
            };
            MotifRadio.SelectedIndex = _motifPattern == MotifHatching ? 0 : 1;
        });
    }

    private void Density_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || DensityRadio.SelectedItem is not RadioButton { Tag: string method })
            return;
        _densityMethod = method;
        Changed();
    }

    private void Motif_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || MotifRadio.SelectedItem is not RadioButton { Tag: string pattern })
            return;
        _motifPattern = pattern;
        Changed();
    }

    // Whether every number box holds a number. An empty box reads as NaN.
    private bool NumbersFilled() =>
        new[]
        {
            OffsetXBox.Value, OffsetYBox.Value, CountBox.Value, NailDiameterBox.Value, MinDistanceBox.Value,
            GridSpacingBox.Value, MotifStepBox.Value,
        }.All(value => !double.IsNaN(value));

    // The reason the run cannot start, or null when it can. The core gives the ranges of the values.
    private string? RunProblem()
    {
        if (ChosenFrame == null)
            return NoSupport;
        if (_fill.Length == 0)
            return NoFill;
        if (_nailingAreaId == null && NailingAreaShape.Problem is string shapeProblem)
            return shapeProblem;
        return NumbersFilled() ? null : NumbersNeeded;
    }

    // The name of a new composition: the first "Composition <n>" that none of the taken names has.
    internal static string DefaultCompositionName(IEnumerable<string> taken) => UniqueName(NewCompositionName, taken);

    // The name is empty or only spaces. The core refuses it too, but the page says so before the save.
    private bool IsNameMissing() => string.IsNullOrWhiteSpace(NameBox.Text);

    // Once the nails are generated without a name, the page says that the name is missing. Any other notice stays.
    private void UpdateNameNotice()
    {
        if (_generated && IsNameMissing())
            ShowRefusal(NameMissing);
        else if (RefusalText.Text == NameMissing)
            ShowRefusal(null);
    }

    private void NameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateNameNotice();
        ApplyState();
    }

    // A whole number of a number box, clamped to the int range (the core refuses the out-of-range values).
    private static int Whole(NumberBox box) => (int)Math.Round(Math.Clamp(box.Value, int.MinValue, int.MaxValue));

    private async void Generate_Click(object sender, RoutedEventArgs e) => await GenerateAsync();

    // Saves the composition, then runs its fill and shows its report. The save comes first on every run: a save that is refused
    // stops the run, with its reason shown. A nailing-area-only fill stores its nails in the nailing area. An image-dependent fill keeps its nails
    // in memory, and the stage draws them until a choice changes. A successful run that creates the first composition of the
    // project opens the Compute path tab (FirstRunFlow), once the run is over.
    private async Task GenerateAsync()
    {
        if (ChosenFrame is not FrameInfo support)
            return;
        bool creating = _compositionId == null;
        int countBefore = _compositions.Count;
        bool succeeded = false;
        SetBusy(true);
        try
        {
            ShowRefusal(null);
            if (IsNameMissing())
            {
                ShowRefusal(NameMissing);
                return;
            }
            if (!await SaveCompositionAsync(support))
                return;
            FillRunResult result = await Nails.RunFillAsync(await DraftAsync(support), _lifetime.Token);
            succeeded = result.Succeeded;
            if (result.Succeeded)
            {
                _runNails = result.Nails.Select(nail => new LayoutNailMm((int)nail.Id, nail.X, nail.Y, nail.Diameter)).ToList();
                ReportText.Text = result.Report;
                _generated = true;
            }
            else
            {
                _runNails = null;
                ReportText.Text = string.Empty;
                _generated = false;
                ShowRefusal(result.Report);
            }
            ReloadItems();
            await ShowStageAsync();
            UpdateNameNotice();
        }
        catch (OperationCanceledException)
        {
            // The page was left while the run was pending: its result is dropped.
        }
        finally
        {
            SetBusy(false);
        }
        if (creating && succeeded && ShellWindow.Current is { } shell)
            shell.ContinueFirstRun(FirstRunObject.Composition, countBefore);
    }

    // Saves the nailing area when it is new, then the composition, and lists it. The editor stays on the saved composition. Returns false
    // when the nailing area or the composition is refused, with the reason shown.
    private async Task<bool> SaveCompositionAsync(FrameInfo support)
    {
        if (!await StoreNailingAreaAsync(support))
            return false;
        SaveResult saved = await Nails.SaveCompositionAsync(await DraftAsync(support), _lifetime.Token);
        if (!saved.Succeeded)
        {
            ShowRefusal(saved.Message);
            return false;
        }
        ReloadItems();
        _compositionId = _compositions.FirstOrDefault(composition => composition.Name == NameBox.Text)?.Id;
        _reached = (int)Tab.NailingArea;
        ShowLists();
        ShowRefusal("Composition saved.");
        return true;
    }

    // Renames the saved composition to the name of the Name field. The core refuses an empty name and a name another composition uses.
    private async void Rename_Click(object sender, RoutedEventArgs e) => await RenameAsync();

    private async Task RenameAsync()
    {
        if (_compositionId is not int id)
            return;
        SetBusy(true);
        try
        {
            SaveResult renamed = await Nails.RenameCompositionAsync(id, NameBox.Text, _lifetime.Token);
            ShowRefusal(renamed.Succeeded ? null : renamed.Message);
            if (renamed.Succeeded)
            {
                ReloadItems();
                ShowLists();
            }
        }
        catch (OperationCanceledException)
        {
            // The page was left while the rename was pending: nothing is shown.
        }
        finally
        {
            SetBusy(false);
        }
    }

    // Deletes the saved composition. Its nailing area is kept. The editor closes and the list shows the rest.
    private async void DeleteComposition_Click(object sender, RoutedEventArgs e) => await DeleteCompositionAsync();

    private async Task DeleteCompositionAsync()
    {
        if (_compositionId is not int id)
            return;
        SetBusy(true);
        try
        {
            SaveResult deleted = await Nails.DeleteCompositionAsync(id, _lifetime.Token);
            if (!deleted.Succeeded)
            {
                ShowRefusal(deleted.Message);
                return;
            }
            ReloadItems();
            CloseEditor();
        }
        catch (OperationCanceledException)
        {
            // The page was left while the delete was pending: nothing is shown.
        }
        finally
        {
            SetBusy(false);
        }
    }

    // The draft of the composition as the editor shows it. The image's geometry and adjustments are read from the stage.
    private async Task<CompositionDraft> DraftAsync(FrameInfo support)
    {
        Loomora.WinUI.Session.CompositionGeometry geometry = await StoredGeometryAsync();
        Loomora.WinUI.Session.CompositionAdjustments? adjustments = ChosenImage == null ? null : AdjustmentsOfStage();
        return new CompositionDraft(
            _compositionId,
            (int)support.Id,
            _nailingAreaId ?? throw new InvalidOperationException("The nailing area is stored before its composition is run or saved."),
            _imageId is uint imageId ? (int?)(int)imageId : null,
            _fill,
            _densityMethod,
            _motifPattern,
            GridSpacingBox.Value,
            MotifStepBox.Value,
            Whole(CountBox),
            NailDiameterBox.Value,
            MinDistanceBox.Value,
            adjustments?.Brightness ?? 0,
            _seed,
            NameBox.Text,
            geometry,
            adjustments);
    }

    // The image's geometry as the composition stores it: the stage's geometry in stored fractions. Without an image the
    // geometry is the default one.
    private async Task<Loomora.WinUI.Session.CompositionGeometry> StoredGeometryAsync()
    {
        Loomora.WinUI.Session.CompositionGeometry stored = DefaultGeometry();
        if (ChosenImage is ImageItem image && Stage.Geometry is CompositionGeometry stage)
        {
            (int Width, int Height)? canvas = await CompositionStage.CanvasOfAsync(Session, image.Id, stage.Rotation);
            if (canvas != null)
                stored = CompositionStage.ToStored(stage, canvas.Value, Stage.ImageBoxSize);
        }
        return stored;
    }

    private static Loomora.WinUI.Session.CompositionGeometry DefaultGeometry() => new Loomora.WinUI.Session.CompositionGeometry(
        0, false, false, DefaultSizePercent, new CompositionPoint(0, 0), new CompositionCrop(0, 0, 1, 1));

    // The adjustments of the stage as the composition stores them.
    private Loomora.WinUI.Session.CompositionAdjustments AdjustmentsOfStage()
    {
        StageAdjustments values = Stage.Adjustments;
        return new Loomora.WinUI.Session.CompositionAdjustments(values.Brightness, values.Contrast, values.Gamma, values.Blur,
            values.Threshold, values.Grayscale, values.Invert, "auto");
    }

    // Saves the nailing area when it is new the first time a run or a save needs it, then reads its id back by its name. Once stored, the nailing area
    // is read only. Returns false when the nailing area is refused, with the reason shown.
    private async Task<bool> StoreNailingAreaAsync(FrameInfo support)
    {
        if (_nailingAreaId != null)
            return true;
        NailingAreaDraft draft = NailingAreaDraftOf(support);
        SaveResult saved = await Nails.SaveNailingAreaAsync(draft, _lifetime.Token);
        if (!saved.Succeeded)
        {
            ShowRefusal(saved.Message);
            return false;
        }
        ReloadItems();
        NailingAreaSummary? nailingArea = _nailingAreas.FirstOrDefault(candidate => candidate.FrameId == (int)support.Id && candidate.Name == draft.Name);
        if (nailingArea == null)
        {
            ShowRefusal("The nailing area was saved, but the list of nailing areas does not show it.");
            return false;
        }
        _nailingAreaId = nailingArea.Id;
        ShowNailingAreas();
        ShowNailingAreaBoxes();
        return true;
    }
}
