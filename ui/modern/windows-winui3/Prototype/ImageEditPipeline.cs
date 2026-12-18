// The work of the image editor on a picture: where the picture comes from, the preview and the target it makes, and
// what is stored. The window keeps the settings (ImageEdit, view state only) and shows what this returns. The
// backend calls run on worker threads (ImageOperations); the stores go through ProjectSession.
//
// What is stored (ADR 0025 and the data model of spec 002):
//  - an import edit (the mirror, the rotation and the crop frame) is baked into the target of the image:
//    loomora_editor_replace_image, with the target and its thumbnail as PNG and the source kept as it is;
//  - the adjustments of a job are the images.<id>.adjustments object of compute.json, with the keys and the
//    ranges of ADR 0025. The fit to the support (circular, rectangular) is shown in the preview only: no member of
//    the frozen schema holds it (ADR 0025, rule 7).
//
// The threshold has no member of its own in the schema: "threshold" is written only while the step is on (ImageEdit
// keeps it null while off), so an absent key means no threshold.
using System;
using System.Globalization;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype;

// Where the picture of the editor comes from: a file read for a new import, or an image stored in the open project
// (its source is decoded from the saved file).
internal sealed record ImageEditInput(string? FilePath, ProjectSession? Session = null, uint? ImageId = null);

internal static class ImageEditPipeline
{
    // The box the picture is fitted in on the stage (the Picture element of the window), in stage px.
    public const double BoxWidth = 300;
    public const double BoxHeight = 225;

    // The longest side of the preview, in px: the box is 300 px wide and the zoom enlarges it up to 200 %.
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

    // The target pixels of a picture under an edit: the geometry, then the adjustments. The mirror and the rotation, then
    // the crop to the support (with the circle mask when the fit is circular), go through loomora_image_crop_rotate;
    // without a support the whole rotated picture is kept. The colour adjustments then go through loomora_image_adjust.
    // The zoom and the pan of the stage are not in it. The composition overload below is the one of a composition (spec 007, D5);
    // the import target (TargetAsync) does not use it. A cache, when given, keeps the blur of the target (AdjustTargetAsync).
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
            uint mask = edit.Fit == "Circular" ? ImageOperations.MaskCircle : 0;
            crop = new PixelCrop(flags | mask, edit.Rotation, x, y, w, h);
        }
        return await AdjustTargetAsync(picture, crop,
            new Levels(edit.Brightness, edit.Contrast, edit.Gamma, edit.Blur, (int)Math.Round(edit.Threshold ?? 128),
                AdjustFlags(edit)), cache);
    }

    // The picture as the job preview shows it: the target of BuildTargetAsync.
    public static Task<RgbaImage> PreviewAsync(RgbaImage source, ImageEdit edit, SupportRow? support,
                                               BlurCache? cache = null) =>
        BuildTargetAsync(source, edit, support, cache);

    // The target of a composition (spec 007, T039): the mirror, the rotation, the crop and the fit come from the
    // composition, not from a support, then the adjustments of the composition. The crop is the composition's frame as
    // fractions of the picture after the rotation (data-model.md), converted to pixels of that picture here; the zoom and
    // the pan are already inside that frame, so they are not needed. A circular fit keeps the circle mask over the square
    // it is saved as. Compute nails and Compute path use this builder for the picture of a composition.
    public static async Task<RgbaImage> BuildTargetAsync(RgbaImage picture,
                                                         Loomora.WinUI.Session.CompositionGeometry geometry,
                                                         Loomora.WinUI.Session.CompositionAdjustments adjustments,
                                                         BlurCache? cache = null)
    {
        uint flags = (geometry.FlipHorizontal ? ImageOperations.FlipHorizontal : 0u)
                     | (geometry.FlipVertical ? ImageOperations.FlipVertical : 0u);
        uint mask = geometry.Fit == "circular" ? ImageOperations.MaskCircle : 0u;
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
        return await AdjustTargetAsync(picture, new PixelCrop(flags | mask, geometry.Rotation, x, y, w, h),
            new Levels(adjustments.Brightness, adjustments.Contrast, adjustments.Gamma, adjustments.Blur,
                adjustments.Threshold ?? 128, adjust), cache);
    }

    // The processed target of an import: the mirror, the rotation and the crop frame, as the stage shows them. The
    // adjustments are not in it: they belong to a job.
    public static async Task<RgbaImage> TargetAsync(RgbaImage source, ImageEdit edit)
    {
        uint flags = FlipFlags(edit);
        (int width, int height) = await ImageOperations.CanvasSizeAsync(source, flags, edit.Rotation);
        (int x, int y, int w, int h) = FrameCrop(edit, width, height);
        return await ImageOperations.CropRotateAsync(source, flags, edit.Rotation, x, y, w, h);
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

    // Stores the processed target of an image (loomora_editor_replace_image, through the dependents dialog of the
    // session): the target and its thumbnail as PNG, the source kept as it is, and the image's JSON with the new sizes.
    public static async Task<SessionResult> StoreTargetAsync(XamlRoot root, ProjectSession session, uint id,
                                                             RgbaImage target)
    {
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        JsonObject? item = ImageItem(session.EditorHandle, id);
        if (item == null)
            return SessionResult.Fail(Native.ErrNotFound, "This image is not in the project.", Unchanged);
        string name = Text(item, "name", "This picture");
        byte[] png = await Pictures.EncodePngAsync(target);
        byte[] thumb = await Pictures.MakeThumbnailPngAsync(target);
        string json = ImageJson(item, target);
        // The thumbnail is kept inside the edit, before the session tells the pages that the project changed.
        return await DependentsDialog.EditAsync(root, session,
            (editor, confirm) =>
            {
                int code = ReplaceImage(editor, id, json, png, thumb, confirm);
                if (code == 0)
                    session.StageImageThumbnail(id, thumb);
                return code;
            },
            Native.KindImage, id, DependentsChange.Change, "Change \"" + name + "\"");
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

    // The crop frame of an import, in canvas px. The canvas is shown fitted in the box, times the zoom, its centre at
    // the pan; the frame is at (FrameLeft, FrameTop) from the centre of the box, in stage px.
    internal static (int X, int Y, int Width, int Height) FrameCrop(ImageEdit edit, int canvasWidth, int canvasHeight)
    {
        double fit = Math.Min(BoxWidth / canvasWidth, BoxHeight / canvasHeight);
        double scale = fit * edit.Zoom / 100.0;
        double x = canvasWidth / 2.0 + (edit.FrameLeft - edit.PanX) / scale;
        double y = canvasHeight / 2.0 + (edit.FrameTop - edit.PanY) / scale;
        int width = Math.Max(1, ToInt(edit.FrameWidth / scale));
        int height = Math.Max(1, ToInt(edit.FrameHeight / scale));
        return (ToInt(x), ToInt(y), width, height);
    }

    // The crop of a job: the largest rectangle of the support's proportions, centred on the canvas. No subject is
    // found, so "Centre on the subject" centres as well. (0, 0, 0, 0) (the whole canvas) when the support has no size.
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

    private static unsafe int ReplaceImage(nint editor, uint id, string json, byte[] png, byte[] thumb, int confirm)
    {
        fixed (byte* target = png)
        fixed (byte* thumbnail = thumb)
        {
            return Native.EditorReplaceImage(editor, id, json, null, 0, target, (nuint)png.Length, thumbnail,
                (nuint)thumb.Length, confirm);
        }
    }

    // The JSON part of the image that replace_image takes: its name, colour mode and shape, and the sizes of the target.
    private static string ImageJson(JsonObject item, RgbaImage target)
    {
        JsonObject json = new JsonObject();
        foreach (string key in new[] { "name", "color_mode", "shape" })
        {
            if (item[key] is JsonNode value)
                json[key] = value.DeepClone();
        }
        json["width_px"] = JsonValue.Create(target.Width);
        json["height_px"] = JsonValue.Create(target.Height);
        return json.ToJsonString();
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

    // The bytes of an entry of the saved file, or null when there is no file or no such entry.
    private static unsafe byte[]? ReadEntry(nint reader, string entry)
    {
        if (reader == 0)
            return null;
        long size = Native.ProjectEntrySize(reader, entry);
        if (size < 0)
            return null;
        byte[] bytes = new byte[size];
        if (size == 0)
            return bytes;
        fixed (byte* buffer = bytes)
        {
            if (Native.ProjectReadEntry(reader, entry, 0, buffer, (nuint)bytes.Length) != size)
                return null;
        }
        return bytes;
    }

    private static string? TextOf(JsonNode? node) =>
        node is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    private static string Text(JsonObject item, string key, string fallback) => TextOf(item[key]) ?? fallback;
}
