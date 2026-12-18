// The work of the image editor on a picture: where the picture comes from, the preview and the target it makes, and
// what is stored. The window keeps the settings (ImageEdit, view state only) and shows what this returns. The
// backend calls run on worker threads (ImageOperations); the stores go through ProjectSession.
//
// What is stored (ADR 0025 and the data model of spec 002):
//  - an import edit (the mirror, the rotation and the crop frame) is baked into the target of the image:
//    loomora_editor_replace_image, with the target and its thumbnail as PNG and the source kept as it is;
//  - the adjustments of a job are the images.<id>.adjustments object of compute.json, with the keys and the
//    ranges of ADR 0025.
//
// The threshold has no member of its own in the schema: "threshold" is written only while the step is on (ImageEdit
// keeps it null while off), so an absent key means no threshold.
using System;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

// Where the picture of the editor comes from: a file read for a new import, or an image stored in the open project
// (its source is decoded from the saved file).
internal sealed record ImageEditInput(string? FilePath, ProjectSession? Session = null, uint? ImageId = null);

internal static class ImageEditPipeline
{
    // The box the picture is fitted in on the stage (the Picture element of the window), in stage px.
    public const double BoxWidth = 300;
    public const double BoxHeight = 225;

    // The default longest side of the preview copy, in px: the box is 300 px wide and the zoom enlarges it up to 200 %.
    public const int PreviewMaxSide = 600;

    // The longest side of the picture of a placement run (loomora_placement_input.gray: at most 4096 pixels a side).
    private const int PlacementMaxSide = 4096;

    private const string ComputeEntry = "compute.json";
    private const string EmptyJobs = "{\"version\":1}";
    private const string Unchanged = "The project is unchanged.";

    // The decoded picture the editor starts from. A file is read and decoded; a stored image is decoded from its source
    // entry in the saved file (a picture added in this session is not in the file yet, and is refused).
    public static async Task<DecodedPicture> LoadSourceAsync(ImageEditInput input)
    {
        if (input.FilePath != null)
            return await Pictures.DecodeFileAsync(input.FilePath);
        if (input.Session == null || input.ImageId == null)
            throw new PictureException("No picture was given to the editor.");
        SessionResult ensured = await input.Session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            throw new PictureException(ensured.Reason);
        JsonObject item = ImageItem(input.Session.EditorHandle, input.ImageId.Value)
            ?? throw new PictureException("This image is not in the project.");
        string name = Text(item, "name", "This picture");
        byte[]? bytes = input.Session.ImageSource(input.ImageId.Value);
        if (bytes == null)
            throw new PictureException("The picture of \"" + name + "\" is not in the saved file: save the project first.");
        return await Pictures.DecodeAsync(bytes, name);
    }

    // The target pixels of a picture under an edit: the geometry, then the adjustments. The mirror, the rotation and the
    // crop to the support go through loomora_image_crop_rotate;
    // without a support the whole rotated picture is kept. The colour adjustments then go through loomora_image_adjust.
    // The zoom and the pan of the stage are not in it. The composition overload below is the one of a composition (spec 007, D5).
    // A cache, when given, keeps the blur of the target (AdjustTargetAsync).
    public static async Task<RgbaImage> BuildTargetAsync(RgbaImage picture, ImageEdit edit, SupportRow? support,
                                                         BlurCache? cache = null)
    {
        uint flags = FlipFlags(edit);
        PixelCrop crop;
        if (support == null)
        {
            crop = new PixelCrop(flags, edit.Rotation, 0, 0, 0, 0);
        }
        else
        {
            (int width, int height) = await ImageOperations.CanvasSizeAsync(picture, flags, edit.Rotation);
            (int x, int y, int w, int h) = SupportCrop(width, height, support);
            crop = new PixelCrop(flags, edit.Rotation, x, y, w, h);
        }
        return await AdjustTargetAsync(picture, crop,
            new Levels(edit.Brightness, edit.Contrast, edit.Gamma, edit.Blur, (int)Math.Round(edit.Threshold ?? 128),
                AdjustFlags(edit)), cache);
    }

    // The picture as the job preview shows it: the target of BuildTargetAsync, made from the preview copy with the edit that
    // WithPreviewBlur scaled to it.
    public static Task<RgbaImage> PreviewAsync(RgbaImage source, ImageEdit edit, SupportRow? support,
                                               BlurCache? cache = null) =>
        BuildTargetAsync(source, edit, support, cache);

    // The blur factor of a preview copy: the copy's longer side over the picture's, so the blur reaches the same part of the
    // picture at the copy's size. 1 when the copy has the picture's size. A side of 0 px or less is refused.
    public static double PreviewBlurScale(int fullWidth, int fullHeight, int copyWidth, int copyHeight)
    {
        if (fullWidth <= 0 || fullHeight <= 0 || copyWidth <= 0 || copyHeight <= 0)
            throw new ArgumentOutOfRangeException(nameof(fullWidth), "The picture and its copy must have sides of 1 px or more.");
        return Math.Max(copyWidth, copyHeight) / (double)Math.Max(fullWidth, fullHeight);
    }

    // The edit the previews run with: its blur times the scale of the preview copy. The other settings are kept.
    public static ImageEdit WithPreviewBlur(ImageEdit edit, double scale) => edit with { Blur = edit.Blur * scale };

    // The target of a composition (spec 007, T039): the mirror, the rotation and the crop come from the composition, not from
    // a support, then the adjustments of the composition. The crop is the composition's frame as fractions of the picture
    // after the rotation (data-model.md), converted to pixels of that picture here; the zoom and the pan are already inside
    // that frame, so they are not needed. Compute nails and Compute path use this builder for the picture of a composition.
    public static async Task<RgbaImage> BuildTargetAsync(RgbaImage picture,
                                                         Loomora.WinUI.Session.CompositionGeometry geometry,
                                                         Loomora.WinUI.Session.CompositionAdjustments adjustments,
                                                         BlurCache? cache = null)
    {
        uint flags = (geometry.FlipHorizontal ? ImageOperations.FlipHorizontal : 0u)
                     | (geometry.FlipVertical ? ImageOperations.FlipVertical : 0u);
        (int width, int height) = await ImageOperations.CanvasSizeAsync(picture, flags, geometry.Rotation);
        // The frame is taken as it is saved: it may reach beyond the picture (data-model.md, geometry.crop), and the backend
        // gives transparent pixels there. It is not clamped to the picture, which would stretch the picture over the frame
        // when the picture is zoomed out. The size is at least one pixel: a 0 would select the whole canvas.
        Loomora.WinUI.Session.CompositionCrop crop = geometry.Crop;
        int x = ToInt(crop.Left * width);
        int y = ToInt(crop.Top * height);
        int w = Math.Max(1, ToInt(crop.Width * width));
        int h = Math.Max(1, ToInt(crop.Height * height));
        uint adjust = (adjustments.Grayscale ? ImageOperations.Grayscale : 0u)
                      | (adjustments.Threshold != null ? ImageOperations.Threshold : 0u)
                      | (adjustments.Invert ? ImageOperations.Invert : 0u);
        return await AdjustTargetAsync(picture, new PixelCrop(flags, geometry.Rotation, x, y, w, h),
            new Levels(adjustments.Brightness, adjustments.Contrast, adjustments.Gamma, adjustments.Blur,
                adjustments.Threshold ?? 128, adjust), cache);
    }

    // The raster of a composition's nail placement as 8-bit luminance (spec 005, research R3; spec 007, T045). The picture is
    // the composition's target, built by the shared builder (BuildTargetAsync with the composition's geometry and adjustments,
    // the source of the image as its start: the same pixels the Composition tab shows), then its luminance: loomora_image_adjust
    // with the grayscale flag writes red = green = blue = luma, so the red channel is the luminance. A picture over 4096 px a
    // side is scaled down first. Null when the picture cannot be read (not in the saved file, or not a readable picture): the
    // backend then refuses the placement with "image", and the page holds no rule of its own.
    public static async Task<PlacementPicture?> LuminanceAsync(ProjectSession session,
                                                               Loomora.WinUI.Session.CompositionParams composition)
    {
        try
        {
            DecodedPicture source = await LoadSourceAsync(new ImageEditInput(null, session, composition.Image));
            RgbaImage picture = await BuildTargetAsync(source.Image, composition.Geometry, composition.Adjustments);
            if (picture.Width > PlacementMaxSide || picture.Height > PlacementMaxSide)
                picture = await Pictures.MakeThumbnailAsync(picture, PlacementMaxSide);
            RgbaImage luma = await ImageOperations.AdjustAsync(picture, 0, 0, 1, 0, 0, ImageOperations.Grayscale);
            // A target with no opaque pixel has nothing to place from (the crop lies off the picture): no luminance, so the
            // backend refuses the run with the reason "image" instead of placing no nail in silence.
            bool opaque = false;
            for (int i = 0; i < luma.Width * luma.Height; i++)
                opaque |= luma.Pixels[4 * i + 3] != 0;
            if (!opaque)
                return null;
            byte[] gray = new byte[luma.Width * luma.Height];
            // The part of the frame that is not on the picture is transparent: it has no ink, so it is white, which gives no nail.
            for (int i = 0; i < gray.Length; i++)
                gray[i] = luma.Pixels[4 * i + 3] == 0 ? (byte)255 : luma.Pixels[4 * i];
            // The picture type saved with the picture (images.<id>.adjustments.type) goes with it: the run gives it to the core.
            return new PlacementPicture(gray, luma.Width, luma.Height, JobsEntry.ImageType(session, composition.Image));
        }
        catch (PictureException)
        {
            return null;
        }
    }

    // Stores the adjustments of a job for an image: images.<id>.adjustments of compute.json. The text is checked
    // by the backend first (loomora_jobs_validate refuses a value out of range and names its field); nothing is clamped.
    public static async Task<SessionResult> StoreAdjustmentsAsync(ProjectSession session, uint id, ImageEdit edit)
    {
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        string merged = MergeAdjustments(JobsText(session), id, edit);
        JobsCheck check = await session.CheckJobsAsync(merged);
        if (!check.Succeeded || check.Normalised == null)
            return SessionResult.Fail(Native.ErrInvalidItem,
                string.IsNullOrEmpty(check.Message) ? "The adjustments are refused." : check.Message, Unchanged);
        return await session.SetComputeAsync(check.Normalised);
    }

    // The crop of a job: the largest rectangle of the support's proportions, centred on the canvas. (0, 0, 0, 0) (the whole
    // canvas) when the support has no size.
    internal static (int X, int Y, int Width, int Height) SupportCrop(int canvasWidth, int canvasHeight,
                                                                      SupportRow support)
    {
        if (support.WidthMm <= 0 || support.HeightMm <= 0)
            return (0, 0, 0, 0);
        double ratio = (double)support.WidthMm / support.HeightMm;
        double width = canvasWidth;
        double height = canvasHeight;
        if (canvasWidth / (double)canvasHeight > ratio)
            width = canvasHeight * ratio;
        else
            height = canvasWidth / ratio;
        int w = Math.Max(1, ToInt(width));
        int h = Math.Max(1, ToInt(height));
        return ((canvasWidth - w) / 2, (canvasHeight - h) / 2, w, h);
    }

    private static int ToInt(double value) => (int)Math.Clamp(Math.Round(value), -1e9, 1e9);

    private static uint FlipFlags(ImageEdit edit) =>
        (edit.FlipHorizontal ? ImageOperations.FlipHorizontal : 0u) | (edit.FlipVertical ? ImageOperations.FlipVertical : 0u);

    private static uint AdjustFlags(ImageEdit edit) =>
        (edit.Grayscale ? ImageOperations.Grayscale : 0u)
        | (edit.Threshold != null ? ImageOperations.Threshold : 0u)
        | (edit.Invert ? ImageOperations.Invert : 0u);

    // The colour adjustments of a target, as loomora_image_adjust takes them.
    private sealed record Levels(double Brightness, double Contrast, double Gamma, double Blur, int Threshold, uint Flags);

    // The target of a crop under its adjustments. Without a cache, or with the blur off, the crop and the adjustments are one call
    // each. With a cache, a kept blur whose key matches is reused, and the adjustments then run with no blur. Otherwise the blur
    // runs alone (neutral levels and no flag leave the blurred bytes as they are), is kept, and the adjustments follow. The backend
    // blurs before the levels, so the result equals the one of a single call. A blur started before a Clear is not kept (BlurCache).
    private static async Task<RgbaImage> AdjustTargetAsync(RgbaImage picture, PixelCrop crop, Levels levels, BlurCache? cache)
    {
        if (cache == null || !BlurCache.IsBlurOn(levels.Blur))
            return await LevelsAsync(await CropAsync(picture, crop), levels);
        var key = new BlurKey(picture, crop, levels.Blur);
        RgbaImage? blurred = cache.Find(key);
        if (blurred == null)
        {
            int generation = cache.Generation;
            blurred = await LevelsAsync(await CropAsync(picture, crop), new Levels(0, 0, 1, levels.Blur, 0, 0));
            cache.Keep(key, blurred, generation);
        }
        return await LevelsAsync(blurred, levels with { Blur = 0 });
    }

    private static Task<RgbaImage> LevelsAsync(RgbaImage source, Levels levels) =>
        ImageOperations.AdjustAsync(source, levels.Brightness, levels.Contrast, levels.Gamma, levels.Blur, levels.Threshold,
            levels.Flags);

    private static Task<RgbaImage> CropAsync(RgbaImage picture, PixelCrop crop) =>
        ImageOperations.CropRotateAsync(picture, crop.Flags, crop.Rotation, crop.X, crop.Y, crop.Width, crop.Height);

    // The JSON of the image's compute.json entry after the change: the adjustments of this image, the other members kept.
    private static string MergeAdjustments(string text, uint id, ImageEdit edit)
    {
        JsonObject root = JsonNode.Parse(text) as JsonObject ?? new JsonObject();
        if (!root.ContainsKey("version"))
            root["version"] = JsonValue.Create(1);
        if (root["images"] is not JsonObject images)
        {
            images = new JsonObject();
            root["images"] = images;
        }
        string key = id.ToString(CultureInfo.InvariantCulture);
        if (images[key] is not JsonObject image)
        {
            image = new JsonObject();
            images[key] = image;
        }
        if (image["adjustments"] is not JsonObject adjustments)
        {
            adjustments = new JsonObject();
            image["adjustments"] = adjustments;
        }
        adjustments["brightness"] = JsonValue.Create(edit.Brightness);
        adjustments["contrast"] = JsonValue.Create(edit.Contrast);
        adjustments["gamma"] = JsonValue.Create(edit.Gamma);
        adjustments["blur"] = JsonValue.Create(edit.Blur);
        if (edit.Threshold is double threshold)
            adjustments["threshold"] = JsonValue.Create(ToInt(threshold));
        else
            adjustments.Remove("threshold");
        adjustments["grayscale"] = JsonValue.Create(edit.Grayscale);
        adjustments["invert"] = JsonValue.Create(edit.Invert);
        return root.ToJsonString();
    }

    // The compute.json text to change: the entry as the project holds it now (shared with every page that writes it), else
    // an empty one.
    private static string JobsText(ProjectSession session)
    {
        byte[]? bytes = session.ReadEntry(ComputeEntry);
        return bytes == null ? EmptyJobs : Encoding.UTF8.GetString(bytes);
    }

    // The JSON object of an image of the editor (its id, name, colour mode, shape and source entry), or null.
    private static JsonObject? ImageItem(nint editor, uint id)
    {
        byte[]? items = EditorItemsJson(editor);
        if (items == null || !(JsonNode.Parse(Encoding.UTF8.GetString(items)) is JsonArray list))
            return null;
        return list.OfType<JsonObject>().FirstOrDefault(item => item["id"] is JsonNode node
            && node.GetValue<long>() == id);
    }

    // The items of the image kind of the editor, as one JSON array (the two-call convention of the API).
    private static unsafe byte[]? EditorItemsJson(nint editor)
    {
        long needed = Native.EditorItemsJson(editor, Native.KindImage, null, 0);
        if (needed < 0)
            return null;
        byte[] bytes = new byte[needed];
        fixed (byte* buffer = bytes)
        {
            if (Native.EditorItemsJson(editor, Native.KindImage, buffer, (nuint)bytes.Length) != needed)
                return null;
        }
        return bytes;
    }

    private static string? TextOf(JsonNode? node) =>
        node is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    private static string Text(JsonObject item, string key, string fallback) => TextOf(item[key]) ?? fallback;
}
