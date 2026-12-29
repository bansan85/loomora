// The preview of the anchored nails on the stage (Anchored nails sub-tab, spec 014). The placement run computes the nails of the
// image as customised, on the box of its width in cm and of the height that follows its pixel ratio, and the stage draws them as
// dots of their diameter. Nothing is stored: the run reads the editor and writes nothing. The preview is asked again on each
// change, with no debounce. A newer request cancels the run in progress, and the runs go on the store queue (_stores), so a run
// never overlaps a store of the page. A run that cannot start, or that is refused, shows its reason on the stage, under the last
// nails shown for the same frame. DrawAnchoredPreview sets the frame and the nails together, and it draws a nail only on the
// frame it was placed for.
// The pure functions (LumaOf, CapSize, PlacementGrayOf, PreviewFrameMm) hold no rule of placement: they prepare the image the run
// receives and size its frame. The run and the drawing are not pure.
using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// What the stage shows of the anchored nails: the nails of the last run that placed them, the frame (in mm) the run placed them for,
// and the line under the stage. Refused tells that the line is a reason (not the report of a run).
internal sealed record AnchoredPreviewShown(IReadOnlyList<Native.LoomoraNail> Nails, (double WidthMm, double HeightMm) FrameMm,
                                            string Message, bool Refused);

public sealed partial class ImagesPage
{
    // The longest side of the image the run receives, in px: the core takes 4096 px a side at most.
    internal const int PlacementMaxSide = 4096;

    // The last shown preview (null while none is shown), the cancellation source of the run in progress, and whether a run is
    // waiting on the store queue (one waits at most: it reads the newest settings when it starts).
    private AnchoredPreviewShown? _anchoredShown;
    private CancellationTokenSource? _anchoredCancel;
    private bool _anchoredQueued;

    // ---- pure functions ----

    // The 8-bit luminance of an RGBA pixel: Rec. 601 weights, rounded, then blended over white by its alpha. A transparent pixel
    // reads as white, so it is not solid for the placement.
    internal static byte LumaOf(byte red, byte green, byte blue, byte alpha)
    {
        int luma = (299 * red + 587 * green + 114 * blue + 500) / 1000;
        return (byte)((luma * alpha + 255 * (255 - alpha) + 127) / 255);
    }

    // The size of an image whose longer side is capped to `maxSide` px, the other side scaled with it (at least 1 px). An image within
    // the cap keeps its size.
    internal static (int Width, int Height) CapSize(int width, int height, int maxSide)
    {
        int longest = Math.Max(width, height);
        if (longest <= maxSide)
            return (width, height);
        double scale = maxSide / (double)longest;
        return (Math.Max(1, (int)Math.Round(width * scale)), Math.Max(1, (int)Math.Round(height * scale)));
    }

    // The image of a run: the luminance of `image`, capped to `maxSide` px a side by nearest sampling. Row 0 is at the top.
    internal static PlacementGray PlacementGrayOf(RgbaImage image, int maxSide)
    {
        (int width, int height) = CapSize(image.Width, image.Height, maxSide);
        var luma = new byte[width * height];
        for (int y = 0; y < height; y++)
        {
            int sourceRow = (int)((long)y * image.Height / height);
            for (int x = 0; x < width; x++)
            {
                int sourceColumn = (int)((long)x * image.Width / width);
                int i = (sourceRow * image.Width + sourceColumn) * 4;
                luma[y * width + x] = LumaOf(image.Pixels[i], image.Pixels[i + 1], image.Pixels[i + 2], image.Pixels[i + 3]);
            }
        }
        return new PlacementGray(luma, width, height);
    }

    // The box of an image in mm: its width is `widthCm`, and its height is the width times the height over the width of the image
    // in px (its pixel ratio). The box is the frame of the run, so the image is not stretched.
    internal static (double WidthMm, double HeightMm) PreviewFrameMm(double widthCm, int widthPx, int heightPx)
    {
        double widthMm = widthCm * 10;
        return (widthMm, widthMm * heightPx / widthPx);
    }

    // The frame of the image on the stage in mm: its box at the width in cm, from the pixel size of the image as customised. Zero
    // while the stage holds no image.
    internal static (double WidthMm, double HeightMm) StageFrameOf(double widthCm, (int Width, int Height)? pixels) =>
        pixels is { } size ? PreviewFrameMm(widthCm, size.Width, size.Height) : (0.0, 0.0);

    // ---- the run ----

    // Asks for the preview again. The run in progress is cancelled. The newest settings are read when the next run starts.
    private void RefreshAnchoredPreview()
    {
        _anchoredCancel?.Cancel();
        if (_anchoredQueued)
            return;
        _anchoredQueued = true;
        _ = _stores.Run(async () =>
        {
            _anchoredQueued = false;
            await ShowAnchoredPreviewAsync();
            return true;
        });
    }

    // Computes the anchored nails of the image as customised and shows them, or the reason they cannot be computed. A run that a newer
    // request cancelled shows nothing.
    private async Task ShowAnchoredPreviewAsync()
    {
        if (_edited is not { } edited || _tab != Tab.Anchored || CurrentFill() == null
            || _rules is not { } basis)
        {
            _anchoredShown = null;
            DrawAnchoredPreview();
            return;
        }
        string? problem = AnchoredProblem() ?? WidthProblem(WidthCmBox.Value);
        if (problem != null)
        {
            ShowAnchoredLine(problem, refused: true);
            return;
        }

        // The controls and the stored edits are read here, on the UI thread, and the run uses these values.
        AnchoredRules rules = ReadRules(basis);
        double widthCm = WidthCmBox.Value;
        ImageGeometry geometry = _geometry;
        ImageAdjustments adjustments = _adjustments;
        uint id = edited.Facts.Id;
        var cancel = new CancellationTokenSource();
        _anchoredCancel = cancel;
        try
        {
            PreviewSource source = await PreviewSourceAsync(id);
            RgbaImage shown = await CustomisedAsync(source, geometry, adjustments);
            PlacementGray gray = PlacementGrayOf(shown, PlacementMaxSide);
            (double widthMm, double heightMm) = PreviewFrameMm(widthCm, gray.Width, gray.Height);
            SessionResult ensured = await Session.EnsureEditorAsync();
            if (cancel.IsCancellationRequested || !IsEditing(edited))
                return;
            if (!ensured.Succeeded)
            {
                ShowAnchoredLine(ensured.Reason, refused: true);
                return;
            }
            PlacementRequest request = PreviewRequest(rules, id, JobsEntry.ImageType(Session, id), gray, widthMm, heightMm);
            PlacementAnswer check = PlacementBackend.Validate(Session.EditorHandle, request);
            if (!check.Passed)
            {
                ShowAnchoredLine(check.Message, refused: true);
                return;
            }
            PlacementRunOutcome outcome = await Session.RunPlacementAsync(request, null, cancel.Token);
            if (cancel.IsCancellationRequested || !IsEditing(edited))
            {
                outcome.Nails?.Dispose();
                return;
            }
            if (!outcome.Succeeded)
            {
                ShowAnchoredLine(FixedNailsSession.RunRefusal(outcome), refused: true);
                return;
            }
            using NailSet nails = outcome.Nails!;
            _anchoredShown = new AnchoredPreviewShown(FixedNailsSession.CopyOf(nails), (widthMm, heightMm), outcome.Report!.CountText(),
                                                      Refused: false);
            DrawAnchoredPreview();
        }
        catch (ImageException ex)
        {
            ShowAnchoredLine(ex.Message, refused: true);
        }
    }

    // The request of a preview: the fill of the rules, with the image as its gray and the box of the image. The layout is the rules'
    // own: the minimum distance, the nail diameter and the maximum number of nails, with no offset (the box starts at its origin).
    // The box is a frame, not a support: support_edge_rule is false, so the minimum distance applies between nails only.
    private static PlacementRequest PreviewRequest(AnchoredRules rules, uint image, string? type, PlacementGray gray, double widthMm,
                                                   double heightMm)
    {
        ComputeNailsParams parameters = rules.Fill with { Image = image, Frame = 0, Layout = 0 };
        var layout = new LayoutParams(rules.MinDistanceMm, rules.NailDiameterMm, Stored: true, MaxNails: parameters.Count);
        string json = JobsEntry.PlacementJson(parameters, layout, hasImage: true, layoutOffset: (0.0, 0.0), imageType: type,
                                              supportEdgeRule: false);
        double halfWidth = widthMm / 2;
        double halfHeight = heightMm / 2;
        double[] outline = { -halfWidth, -halfHeight, halfWidth, -halfHeight, halfWidth, halfHeight, -halfWidth, halfHeight };
        return new PlacementRequest(json, widthMm, heightMm, outline, Array.Empty<double[]>(), gray);
    }

    // Shows a reason under the nails last shown. Without nails yet, the stage shows the reason alone.
    private void ShowAnchoredLine(string message, bool refused)
    {
        _anchoredShown = _anchoredShown is { } last
            ? last with { Message = message, Refused = refused }
            : new AnchoredPreviewShown(Array.Empty<Native.LoomoraNail>(), StageFrameMm(), message, refused);
        DrawAnchoredPreview();
    }

    // ---- the stage ----

    // The frame of the image on the stage now: the width in the box and the image on the stage (StageFrameOf).
    private (double WidthMm, double HeightMm) StageFrameMm() => StageFrameOf(WidthCmBox.Value, _stagePixels);

    // The nails of the state shown when they were placed for `frameMm`, else none. A frame of another size shows no nail of an
    // earlier run.
    internal static IReadOnlyList<Native.LoomoraNail> NailsOnFrame(AnchoredPreviewShown? shown, (double WidthMm, double HeightMm) frameMm) =>
        shown is { } state && state.FrameMm == frameMm ? state.Nails : Array.Empty<Native.LoomoraNail>();

    // Shows the frame of the image, the nails shown on it, and the line under the stage. The frame and the nails are set in one step,
    // and a nail placed for another frame is not drawn. The nails are drawn on the Anchored nails sub-tab only.
    private void DrawAnchoredPreview()
    {
        bool onTab = _tab == Tab.Anchored;
        string message = onTab ? (_anchoredShown?.Message ?? string.Empty) : string.Empty;
        SetTextOrCollapse(AnchoredPreviewText, message);
        AnchoredPreviewText.Foreground = (Brush)Application.Current.Resources[
            _anchoredShown is { Refused: true } ? "SystemFillColorCriticalBrush" : "TextFillColorPrimaryBrush"];
        (double widthMm, double heightMm) = StageFrameMm();
        PreviewStage.SetFrame(widthMm, heightMm);
        PreviewStage.SetNails(onTab ? NailsOnFrame(_anchoredShown, (widthMm, heightMm)) : Array.Empty<Native.LoomoraNail>());
    }

    // A check box under the stage changes the stage. Nothing is stored, and the set and its fields do not change.
    private void ViewOptionBox_Click(object sender, RoutedEventArgs e) => ApplyViewOptions();

    // The view options act on the Anchored nails sub-tab only, as their check boxes show. On the other sub-tabs the stage shows the
    // nails with every option on.
    private void ApplyViewOptions()
    {
        bool onTab = _tab == Tab.Anchored;
        PreviewStage.ShowNails = !onTab || ShowNailsBox.IsChecked == true;
        PreviewStage.EnlargeNails = !onTab || EnlargeNailsBox.IsChecked == true;
    }
}
