// The stage of the String editor (JobStage in LayoutMode), shared by the three sub-tabs: the support outline filled with its
// color, the nails of the chosen fixed nail set or the anchored nails of the String, and the image with its placement. The path
// of the job is drawn over them. The anchored nails are the nails of a placement run, computed again at each change of the
// placement, the image, the support or the anchored set. The stage keeps the rulers, the zoom, the pan and the image handles of
// the Nails stage. A drag or a key of the image changes the placement, which is saved with the String. The nails do not move on
// their own: the fixed nails stay with their support (ADR 0046, point 4).
using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // The longest side of the stage preview copy, in px: the size of research R5 that the preview benchmark measures (spec 012, Q15).
    private const int StagePreviewMaxSide = 512;

    // The view boxes under the stage (ShowNailsBox, ShowPictureBox): the nails and the image are shown. Not stored.
    private bool _showNails = true;
    private bool _showImage = true;

    // Sets the stage: the layout mode, its automation id and the image preview size. The stage's changes feed the placement.
    private void ConfigureStage()
    {
        Stage.LayoutMode = true;
        Stage.LayoutMovable = false;
        Stage.StageId = "string.stage";
        Stage.ViewIdPrefix = "string";
        Stage.PreviewMaxSide = StagePreviewMaxSide;
        Stage.StoredOf = (geometry, canvas) => StringStage.PlacementOf(geometry, canvas, Stage.ImageBoxSize);
        Stage.GeometryChanged += Stage_GeometryChanged;
        ApplyEnlargeNails();
    }

    private void Stage_GeometryChanged(object? sender, EventArgs e) => PlacementChanged();

    // Draws the stage: the support and its fixed nail set, the image with the placement of the String, then the path of the job
    // (RefreshPreviewAsync). The stage is read-only on Run (StageEditable). A call overtaken by a later one is dropped, so the
    // stage shows the last choice only.
    private async Task ShowStageAsync()
    {
        int ticket = ++_stageTicket;
        Stage.ReadOnly = !StageEditable(_tab);
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        LayoutInfo? layout = _fixedSetId is uint set ? _layouts.Find(item => item.Id == set) : null;
        Stage.SetSupportColor(frame?.Background);
        RefreshAnchoredNails();
        await StringStage.ShowSupportAsync(Stage, Session, frame, layout, _showNails, () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        _canvas = await StringStage.ShowImageAsync(Stage, Session, _imageId, _geometry, _adjustments, _placement, _showImage,
                                                   () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        DrawKeptAnchoredNails(frame);
        ShowPlacement();
        ShowNoNailZone();
        await RefreshPreviewAsync();
    }

    // A view box under the stage: the stage is drawn again with it. Show nails hides the nails, Show image hides the image. The fixed
    // nails and the anchored nails do not depend on the image, so Show image leaves them drawn.
    private void ShowNailsBox_Click(object sender, RoutedEventArgs e)
    {
        ApplyShowNails();
        _ = ShowStageAsync();
    }

    // Takes the Show nails box as the nails shown (NailsShown). Only that state changes.
    internal void ApplyShowNails() => _showNails = ShowNailsBox.IsChecked == true;

    // Whether the nails are shown (Show nails).
    internal bool ShowsNails => _showNails;

    // Enlarge nails: the stage draws each nail at least 5 px across when checked. Show nails keeps its state.
    private void EnlargeNailsBox_Click(object sender, RoutedEventArgs e) => ApplyEnlargeNails();

    // Takes the Enlarge nails box as the drawing of the stage. Only the size of the nails changes, not which nails are shown.
    internal void ApplyEnlargeNails() => Stage.EnlargeNails = EnlargeNailsBox.IsChecked == true;

    private void ShowPictureBox_Click(object sender, RoutedEventArgs e)
    {
        _showImage = ShowPictureBox.IsChecked == true;
        _ = ShowStageAsync();
    }

    // The nails to draw: all of them when Show nails is checked, none otherwise. The nails of a run are kept whole, so they come back.
    private IReadOnlyList<LayoutNailMm> NailsShown(IReadOnlyList<LayoutNailMm> nails) => _showNails ? nails : Array.Empty<LayoutNailMm>();

    // ---- the anchored nails ----

    // The runs of the anchored nails go one after the other (_anchoredRuns): the session refuses a run while another one holds it.
    private readonly SerialWork _anchoredRuns = new SerialWork();

    // The source of the cancellation of the next run. A refresh cancels the source of the run in progress and makes a new one.
    private CancellationTokenSource _anchoredCancel = new CancellationTokenSource();

    // True while a run waits in _anchoredRuns. At most one waits: it reads the String when it starts.
    private bool _anchoredQueued;

    // The reason of the anchored nails shown in RefusalText, so that a later answer clears only its own line.
    private string? _anchoredRefusal;

    // The inputs of the run asked for last. Null when a refused run cleared it, so the next refresh runs again.
    private AnchoredRunKey? _anchoredKey;

    // The nails the last run placed, with the inputs they were placed for. ShowSupportAsync clears the stage's nails, so they are drawn
    // again from here while their inputs hold.
    private (AnchoredRunKey Key, List<LayoutNailMm> Nails)? _anchoredShown;

    // Asks for the anchored nails again. The no-nail zone is set here too, as it is cut from the placement, which may have changed.
    // The same inputs as the run asked for last keep the nails: nothing starts. Other inputs cancel the run in progress, and the next
    // run reads the String when it starts. Nothing else is drawn here: a run draws its nails, or the reason they are not placed.
    private void RefreshAnchoredNails()
    {
        ShowNoNailZone();
        UpdateAnchoredCount();
        AnchoredRunKey? wanted = CurrentAnchoredKey();
        if (StringStage.SameAnchoredRun(_anchoredKey, wanted))
            return;
        _anchoredKey = wanted;
        CancelAnchoredNails();
        if (wanted is { } key && NoNailAreaNow() == NoNailArea.SolidShapes)
            _ = ShowSolidZoneAsync(key);
        if (_anchoredQueued)
            return;
        _anchoredQueued = true;
        _ = _anchoredRuns.Run(async () =>
        {
            _anchoredQueued = false;
            await ShowAnchoredNailsAsync(_anchoredCancel.Token);
            return true;
        });
    }

    // Runs a call of the session after the anchored runs queued before it (_anchoredRuns). The session refuses a save while a run holds
    // it, so a save waits for the run, as a store of the Images page waits for its preview. Returns the result of the call.
    private async Task<T> AfterAnchoredRunsAsync<T>(Func<Task<T>> call)
    {
        T? result = default;
        await _anchoredRuns.Run(async () =>
        {
            result = await call();
            return true;
        });
        return result!;
    }

    // Cancels the run in progress, so the session is free once it ends. A run that waits starts later and reads the String then.
    private void CancelAnchoredNails()
    {
        _anchoredCancel.Cancel();
        _anchoredCancel = new CancellationTokenSource();
    }

    // The inputs of the anchored run of the String as it is now. Null when the String shows no anchored nails, or its support is not in
    // the project.
    private AnchoredRunKey? CurrentAnchoredKey()
    {
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        AnchoredSource? source = StringStage.AnchoredSourceOf(_anchoredSetId, _fixedSetId, _imageId, _supportId);
        return source != null && frame != null ? new AnchoredRunKey(source, _geometry, _adjustments, _placement, frame) : null;
    }

    // Draws the nails of the last run again when their inputs still hold, as ShowSupportAsync clears the stage's nails.
    private void DrawKeptAnchoredNails(FrameInfo? frame)
    {
        if (frame != null && _anchoredShown is { } shown && StringStage.SameAnchoredRun(shown.Key, CurrentAnchoredKey()))
            StringStage.DrawAnchoredNails(Stage, frame, NailsShown(shown.Nails));
    }

    // Places the anchored nails of the String and draws them, or shows the reason they are not placed. A String that shows no anchored
    // nail (StringStage.AnchoredSourceOf) leaves the stage as it is, so the fixed nails of a fixed set stay. A canceled run shows nothing.
    private async Task ShowAnchoredNailsAsync(CancellationToken cancel)
    {
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        if (!_editing || StringStage.AnchoredSourceOf(_anchoredSetId, _fixedSetId, _imageId, _supportId) is not { } source)
        {
            ShowAnchoredRefusal(null);
            return;
        }
        if (frame == null)
        {
            ShowAnchoredRefusal("The support is not in the project.");
            return;
        }
        if (JobsEntry.AnchoredRulesOf(Session, source.Set) is not AnchoredRules rules)
        {
            ShowAnchoredRefusal("The anchored nail set has no rules yet.");
            return;
        }
        // The String as it is when the run starts: a later change cancels this run.
        ImageGeometry geometry = _geometry;
        ImageAdjustments adjustments = _adjustments;
        StringPlacement placement = _placement;
        var key = new AnchoredRunKey(source, geometry, adjustments, placement, frame);
        string? type = JobsEntry.ImageType(Session, source.Image);
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        try
        {
            RgbaImage target = await StringStage.TargetAsync(Session, source.Image, geometry, adjustments, placement);
            PlacementGray gray = StringStage.CoverGrayOf(ImagesPage.PlacementGrayOf(target, ImagesPage.PlacementMaxSide), width, height);
            SessionResult ensured = await Session.EnsureEditorAsync();
            if (cancel.IsCancellationRequested)
                return;
            if (!ensured.Succeeded)
            {
                ShowAnchoredRefusal(ensured.Reason);
                return;
            }
            PlacementRequest request = StringStage.AnchoredRequestOf(rules, frame, source.Image, type, gray);
            PlacementAnswer check = PlacementBackend.Validate(Session.EditorHandle, request);
            if (!check.Passed)
            {
                ShowAnchoredRefusal(check.Message);
                return;
            }
            PlacementRunOutcome outcome = await Session.RunPlacementAsync(request, null, cancel);
            if (cancel.IsCancellationRequested || !_editing)
            {
                outcome.Nails?.Dispose();
                return;
            }
            if (!outcome.Succeeded)
            {
                ShowAnchoredRefusal(FixedNailsSession.RunRefusal(outcome));
                return;
            }
            using NailSet nails = outcome.Nails!;
            List<LayoutNailMm> layout = StringStage.LayoutNailsOf(FixedNailsSession.CopyOf(nails));
            _anchoredShown = (key, layout);
            UpdateAnchoredCount();
            StringStage.DrawAnchoredNails(Stage, frame, NailsShown(layout));
            ShowAnchoredRefusal(null);
        }
        catch (ImageException ex)
        {
            if (!cancel.IsCancellationRequested)
                ShowAnchoredRefusal(ex.Message);
        }
        catch (Exception ex)
        {
            // A run that throws faults the queue (SerialWork), and the runs after it would not start. The failure is logged and shown.
            Console.Error.WriteLine("loomora: the anchored nails of String " + (_stringId?.ToString() ?? "new") + " on set " + source.Set
                                    + " failed: " + ex);
            if (!cancel.IsCancellationRequested)
                ShowAnchoredRefusal("The anchored nails could not be computed: " + ex.Message);
        }
    }

    // Shows the reason the anchored nails are not placed in RefusalText. A null reason clears the line only when this line is the one
    // shown, so a message of a save stays. A reason clears the key, so the next refresh runs again.
    private void ShowAnchoredRefusal(string? reason)
    {
        if (reason == null && (_anchoredRefusal == null || RefusalText.Text != _anchoredRefusal))
            return;
        _anchoredRefusal = reason;
        if (reason != null)
            _anchoredKey = null;
        ShowRefusal(reason);
    }

    // ---- the no-nail zone ----

    // The rings of the solid shapes last read, with the key of that read. Null when the read was refused or failed.
    private (AnchoredRunKey Key, List<SupportOutlineMm> Rings)? _solidShown;

    // The ticket of the last solid read: a read that ends after a newer one is dropped.
    private int _solidTicket;

    // The preview copy of the image the solid rings are read from, with the generation of the project it was made for.
    private (uint Image, int Generation, BandCopy Copy)? _bandCopy;

    // The support of the String as the project holds it now. Null when it is not in the project.
    private FrameInfo? FrameNow() => _supportId is uint support ? _frames.Find(item => item.Id == support) : null;

    // The area the no-nail zone of the String is cut from now (StringStage.NoNailAreaOf).
    private NoNailArea NoNailAreaNow()
    {
        string? type = _imageId is uint picture ? JobsEntry.ImageType(Session, picture) : null;
        return StringStage.NoNailAreaOf(new NoNailRefs(FrameNow()?.Id, _imageId, type, _fixedSetId, _anchoredSetId));
    }

    // Sets the no-nail zone of the stage: the area its nails cannot leave, with the minimum distance of the set that places them
    // (StringStage.NoNailAreaOf). Without an area the zone is cleared. A photograph needs the canvas of its image: the page clears
    // the canvas when the image changes, so the zone waits for the canvas that ShowStageAsync reads. A solid-shape image takes the rings
    // read for its image, adjustments and support (ShowSolidZoneAsync).
    private void ShowNoNailZone()
    {
        FrameInfo? frame = FrameNow();
        NoNailArea kind = NoNailAreaNow();
        SupportOutlineMm? area = null;
        IReadOnlyList<SupportOutlineMm>? rings = null;
        double minDistanceMm = 0;
        if (kind == NoNailArea.NailingArea && _fixedSetId is uint set)
            (area, minDistanceMm) = FixedZoneOf(set);
        else if (kind == NoNailArea.ImageRectangle && frame != null && _anchoredSetId is uint anchored)
            (area, minDistanceMm) = PhotographZoneOf(frame, anchored);
        else if (kind == NoNailArea.SolidShapes && _anchoredSetId is uint solid)
            (rings, minDistanceMm) = SolidZoneOf(solid);
        Stage.SetLayoutNoNailArea(area == null ? rings : new[] { area }, minDistanceMm);
    }

    // The rings of the solid shapes of the String and the minimum distance of its anchored set. No rings while no read has been made for the
    // image, adjustments and support now shown, or while the anchored set has no rules. The rings of the last read stay while the placement
    // changes, until the read of the placement now shown ends.
    private (IReadOnlyList<SupportOutlineMm>? Rings, double MinDistanceMm) SolidZoneOf(uint anchored)
    {
        if (_solidShown is not { } shown || !StringStage.SameBandSource(shown.Key, CurrentAnchoredKey())
            || JobsEntry.AnchoredRulesOf(Session, anchored) is not { } rules)
            return (null, 0);
        return (shown.Rings, rules.MinDistanceMm);
    }

    // Reads the solid shapes of the image under the placement of the key off the UI thread, from a preview copy of the image, and draws the
    // zone. The read runs at each change of the placement, so the zone follows it. A read that is refused or fails clears the zone and is
    // logged. The anchored nails of a run do not depend on it.
    private async Task ShowSolidZoneAsync(AnchoredRunKey key)
    {
        int ticket = ++_solidTicket;
        List<SupportOutlineMm>? rings;
        try
        {
            BandCopy copy = await BandCopyAsync(key.Source.Image);
            PlacementGray gray = await StringStage.PreviewGrayAsync(copy, key, StagePreviewMaxSide);
            (double width, double height) = PlacementGeometry.BoxOf(key.Frame);
            rings = await Task.Run(() => StringStage.SolidAreasOf(gray, width, height));
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("loomora: reading the solid shapes of String " + (_stringId?.ToString() ?? "new") + " failed: " + ex);
            rings = null;
        }
        if (ticket != _solidTicket)
            return;
        if (rings == null)
        {
            _solidShown = null;
            Console.Error.WriteLine("loomora: the solid shapes of String " + (_stringId?.ToString() ?? "new")
                                    + " could not be read: the no-nail zone is cleared.");
        }
        else
        {
            _solidShown = (key, rings);
        }
        ShowNoNailZone();
    }

    // The preview copy of an image, made once for the project generation it is read in (the copy is kept while the image and the
    // generation are the same). Throws ImageException when the image cannot be read.
    private async Task<BandCopy> BandCopyAsync(uint image)
    {
        int generation = Session.HandleGeneration;
        if (_bandCopy is { } kept && kept.Image == image && kept.Generation == generation)
            return kept.Copy;
        DecodedImage decoded = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, Session, image));
        RgbaImage copy = await Images.MakeThumbnailAsync(decoded.Image, StagePreviewMaxSide);
        var made = new BandCopy(copy, ImageEditPipeline.PreviewBlurScale(decoded.Image.Width, decoded.Image.Height, copy.Width, copy.Height));
        _bandCopy = (image, generation, made);
        return made;
    }

    // The nailing area of a fixed set at the offset of the set, and its minimum distance. No area when the set is not in the project.
    private (SupportOutlineMm? Area, double MinDistanceMm) FixedZoneOf(uint set)
    {
        LayoutInfo? layout = _layouts.Find(item => item.Id == set);
        if (layout == null)
            return (null, 0);
        ShapeSpec? spec = Fixed.ShapeOfFixedSet((int)set);
        return (StringStage.FixedAreaOf(spec, layout.Offset), Fixed.OptionsOfFixedSet((int)set).MinDistanceMm);
    }

    // The image rectangle of a photograph as the stage places it, and the minimum distance of its anchored set. No area while the
    // canvas of the image is not read, or while the anchored set has no rules.
    private (SupportOutlineMm? Area, double MinDistanceMm) PhotographZoneOf(FrameInfo frame, uint anchored)
    {
        if (_canvas is not { } canvas || JobsEntry.AnchoredRulesOf(Session, anchored) is not { } rules)
            return (null, 0);
        SupportOutlineMm? area = StringStage.ImageRectangleMm(_placement, canvas,
            JobStage.SupportExtentMm(StringStage.StageOutlineOf(frame)));
        return (area, rules.MinDistanceMm);
    }
}
