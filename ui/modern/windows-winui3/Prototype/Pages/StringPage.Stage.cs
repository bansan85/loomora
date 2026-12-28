// The stage of the String editor (JobStage in LayoutMode), shared by the three sub-tabs: the support outline filled with its
// colour, the nails of the chosen fixed nail set or the anchored nails of the String, and the image with its placement. The path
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

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // The longest side of the stage preview copy, in px: the size of research R5 that the preview benchmark measures (spec 012, Q15).
    private const int StagePreviewMaxSide = 512;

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
        Stage.SetSupportColour(frame?.Background);
        RefreshAnchoredNails();
        await StringStage.ShowSupportAsync(Stage, Session, frame, layout, () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        _canvas = await StringStage.ShowImageAsync(Stage, Session, _imageId, _geometry, _adjustments, _placement,
                                                   () => ticket == _stageTicket);
        if (ticket != _stageTicket)
            return;
        DrawKeptAnchoredNails(frame);
        ShowPlacement();
        ShowNoNailZone();
        await RefreshPreviewAsync();
    }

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
        AnchoredRunKey? wanted = CurrentAnchoredKey();
        if (StringStage.SameAnchoredRun(_anchoredKey, wanted))
            return;
        _anchoredKey = wanted;
        CancelAnchoredNails();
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
            StringStage.DrawAnchoredNails(Stage, frame, shown.Nails);
    }

    // Places the anchored nails of the String and draws them, or shows the reason they are not placed. A String that shows no anchored
    // nail (StringStage.AnchoredSourceOf) leaves the stage as it is, so the fixed nails of a fixed set stay. A cancelled run shows nothing.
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
            if (StringStage.NoNailAreaOf(new NoNailRefs(frame.Id, source.Image, type, null, source.Set)) == NoNailArea.SolidShapes)
                await ShowSolidZoneAsync(key, gray, width, height, cancel);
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
            StringStage.DrawAnchoredNails(Stage, frame, layout);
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

    // The rings of the solid shapes of the last run that read them, with the key of that run. Null when that read was refused or failed.
    private (AnchoredRunKey Key, List<SupportOutlineMm> Rings)? _solidShown;

    // Sets the no-nail zone of the stage: the area its nails cannot leave, with the minimum distance of the set that places them
    // (StringStage.NoNailAreaOf). Without an area the zone is cleared. A photograph needs the canvas of its image: the page clears
    // the canvas when the image changes, so the zone waits for the canvas that ShowStageAsync reads. A solid-shape image takes the rings
    // its run read for the inputs now shown.
    private void ShowNoNailZone()
    {
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        string? type = _imageId is uint picture ? JobsEntry.ImageType(Session, picture) : null;
        NoNailArea kind = StringStage.NoNailAreaOf(new NoNailRefs(frame?.Id, _imageId, type, _fixedSetId, _anchoredSetId));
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

    // The rings of the solid shapes of the String and the minimum distance of its anchored set. No rings while the run of the inputs now
    // shown has not read them, or while the anchored set has no rules.
    private (IReadOnlyList<SupportOutlineMm>? Rings, double MinDistanceMm) SolidZoneOf(uint anchored)
    {
        if (_solidShown is not { } shown || !StringStage.SameAnchoredRun(shown.Key, CurrentAnchoredKey())
            || JobsEntry.AnchoredRulesOf(Session, anchored) is not { } rules)
            return (null, 0);
        return (shown.Rings, rules.MinDistanceMm);
    }

    // Reads the solid shapes of the gray of a run off the UI thread, keeps them with the key of the run, and draws the zone. A read that is
    // refused or fails clears the zone and is logged. The anchored nails of the run do not depend on it, so the refusal line keeps its text.
    private async Task ShowSolidZoneAsync(AnchoredRunKey key, PlacementGray gray, double widthMm, double heightMm, CancellationToken cancel)
    {
        List<SupportOutlineMm>? rings;
        try
        {
            rings = await Task.Run(() => StringStage.SolidAreasOf(gray, widthMm, heightMm));
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("loomora: reading the solid shapes of String " + (_stringId?.ToString() ?? "new") + " failed: " + ex);
            rings = null;
        }
        if (cancel.IsCancellationRequested)
            return;
        if (rings == null)
        {
            _solidShown = null;
            Console.Error.WriteLine("loomora: the solid shapes of String " + (_stringId?.ToString() ?? "new")
                                    + " could not be read: the no-nail zone is cleared.");
        }
        else
            _solidShown = (key, rings);
        ShowNoNailZone();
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
