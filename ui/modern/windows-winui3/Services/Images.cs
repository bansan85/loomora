// The image service of the UI. The backend never decodes a pixel (research D2): the UI decodes PNG, JPEG and
// WebP to RGBA8 and encodes PNG with the Windows imaging API (Windows.Graphics.Imaging), and hands the backend
// straight (not premultiplied) RGBA8 buffers, 4 bytes per pixel, row by row, top to bottom, no padding.
//
// The EXIF orientation is applied while decoding: the buffer is upright, so the target and the thumbnail that
// are stored are upright too. When the image has an orientation other than 1 the source is the upright
// image encoded as a PNG with no metadata (the backend never decodes a pixel, so the UI straightens it);
// otherwise the original bytes are kept untouched as the source. The editor (loomora_editor_add_image /
// replace_image) strips the metadata (EXIF, XMP, IPTC, text) of the source, the target and the thumbnail when it
// stores them, so no EXIF reaches the project file.
//
// WebP import is the fallback `webp-import` (docs/implementation/validation/fallbacks.json, research D16): the
// service asks the imaging API whether a WebP decoder exists; where it has none (Windows 10 1809 without the
// WebP image extension) only the WebP choice is disabled, with WebpReason as its reason.
//
// Every method that reads, decodes, encodes or scales an image is async and keeps the work off the UI thread.
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;

namespace Loomora.WinUI.Services;

internal enum ImageFormat
{
    Png,
    Jpeg,
    Webp,
}

// An RGBA8 image: Pixels.Length == Width * Height * 4.
internal sealed record RgbaImage(byte[] Pixels, int Width, int Height);

// A decoded image: the upright pixels, the container format of Source, and the source of the image: the
// original bytes as they were read, or, when the EXIF orientation is not 1, the upright image as a PNG.
internal sealed record DecodedImage(RgbaImage Image, ImageFormat Format, byte[] Source)
{
    // The `format` value of image.json.
    public string FormatName => Format switch
    {
        ImageFormat.Png => "png",
        ImageFormat.Jpeg => "jpeg",
        _ => "webp",
    };
}

// An image that cannot be used; Message is a sentence for the person.
internal sealed class ImageException : Exception
{
    public ImageException(string message) : base(message) { }
    public ImageException(string message, Exception inner) : base(message, inner) { }
}

internal static class Images
{
    // The longest side of a thumbnail, and the limits of the backend's image functions.
    public const int ThumbnailMaxSide = 256;
    // The project format keeps a thumbnail PNG within 64 KiB (LOOMORA_LIMIT_THUMB_MAX_BYTES); a stored thumbnail is made
    // smaller, down to ThumbnailMinSide, until it fits.
    public const int ThumbnailMaxBytes = 64 * 1024;
    public const int ThumbnailMinSide = 64;
    public const int MaxSide = 32768;
    public const long MaxPixels = 268_435_456;

    private static readonly Lazy<bool> WebpDecoderPresent = new Lazy<bool>(QueryWebpDecoder);

    // True when the imaging API has a WebP decoder (and the WebP choice may be offered).
    public static bool WebpSupported => WebpDecoderPresent.Value;

    // Why the WebP choice is disabled; null when WebP is supported.
    public static string? WebpReason => WebpSupported
        ? null
        : "This system has no WebP decoder (install the WebP Image Extensions from the Microsoft Store). "
          + "PNG and JPEG images can still be imported.";

    // Asks the imaging API for a WebP decoder. The test-double build (T101) reads LOOMORA_TEST_NO_WEBP=1 and
    // behaves as if there were none (scenario `fallbacks`); the default and published builds never contain it.
    private static bool QueryWebpDecoder()
    {
#if LOOMORA_UI_TEST_DOUBLE
        if (Environment.GetEnvironmentVariable("LOOMORA_TEST_NO_WEBP") == "1")
            return false;
#endif
        try
        {
            foreach (BitmapCodecInformation codec in BitmapDecoder.GetDecoderInformationEnumerator())
            {
                if (codec.CodecId == BitmapDecoder.WebpDecoderId)
                    return true;
                foreach (string extension in codec.FileExtensions)
                    if (string.Equals(extension, ".webp", StringComparison.OrdinalIgnoreCase))
                        return true;
                foreach (string mime in codec.MimeTypes)
                    if (string.Equals(mime, "image/webp", StringComparison.OrdinalIgnoreCase))
                        return true;
            }
        }
        catch (Exception)
        {
            // The enumeration itself failed: an unknown state is treated as "no decoder".
        }
        return false;
    }

    // Reads a file and decodes it (see Decode). The message names the file when it cannot be used.
    public static async Task<DecodedImage> DecodeFileAsync(string path)
    {
        string name = Path.GetFileName(path);
        byte[] bytes;
        try
        {
            bytes = await File.ReadAllBytesAsync(path).ConfigureAwait(false);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException
                                      or NotSupportedException)
        {
            throw new ImageException("\"" + name + "\" cannot be read: " + e.Message, e);
        }
        return await DecodeAsync(bytes, name).ConfigureAwait(false);
    }

    // Decodes PNG, JPEG or WebP bytes to an upright RGBA8 image. `name` is only used in messages.
    // Throws ImageException with a message for the person when the bytes are not a readable image, when the
    // image is larger than the backend accepts, or when it is a WebP and there is no WebP decoder.
    public static async Task<DecodedImage> DecodeAsync(byte[] bytes, string name = "This file")
    {
        ImageFormat? format = DetectFormat(bytes);
        if (format is null)
            throw new ImageException("\"" + name + "\" is not a PNG, JPEG or WebP image.");
        if (format == ImageFormat.Webp && !WebpSupported)
            throw new ImageException("\"" + name + "\" is a WebP image. " + WebpReason);
        try
        {
            using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(bytes.AsBuffer());
            stream.Seek(0);
            BitmapDecoder decoder = await BitmapDecoder.CreateAsync(stream);
            long width = decoder.OrientedPixelWidth;   // after the EXIF orientation
            long height = decoder.OrientedPixelHeight;
            if (width < 1 || height < 1 || width > MaxSide || height > MaxSide || width * height > MaxPixels)
                throw new ImageException("\"" + name + "\" is too large: " + width + " x " + height
                    + " px (at most " + MaxSide + " px a side and " + MaxPixels / 1_000_000 + " million pixels).");
            // RespectExifOrientation turns the pixels upright; no scaling, no colour management.
            PixelDataProvider pixels = await decoder.GetPixelDataAsync(
                BitmapPixelFormat.Rgba8, BitmapAlphaMode.Straight, new BitmapTransform(),
                ExifOrientationMode.RespectExifOrientation, ColorManagementMode.DoNotColorManage);
            byte[] rgba = pixels.DetachPixelData();
            if (rgba.LongLength != width * height * 4)
                throw new ImageException("\"" + name + "\" could not be decoded completely.");
            RgbaImage image = new RgbaImage(rgba, (int)width, (int)height);
            if (await HasOrientationAsync(decoder))
                return new DecodedImage(image, ImageFormat.Png, await EncodePngAsync(image));
            return new DecodedImage(image, format.Value, bytes);
        }
        catch (ImageException)
        {
            throw;
        }
        catch (Exception e) when (e is not OutOfMemoryException)
        {
            throw new ImageException("\"" + name + "\" cannot be read as a " + FormatLabel(format.Value)
                + " image: it is damaged or not supported.", e);
        }
    }

    // True when the image is stored turned: the EXIF orientation is other than 1 (the oriented size differs for
    // the four turned values, the orientation property tells the mirrored ones apart). An image whose
    // orientation cannot be read is taken as upright.
    private static async Task<bool> HasOrientationAsync(BitmapDecoder decoder)
    {
        if (decoder.OrientedPixelWidth != decoder.PixelWidth || decoder.OrientedPixelHeight != decoder.PixelHeight)
            return true;
        try
        {
            const string key = "System.Photo.Orientation";
            BitmapPropertySet properties = await decoder.BitmapProperties.GetPropertiesAsync(new[] { key });
            return properties.TryGetValue(key, out BitmapTypedValue? value) && value.Value is ushort orientation
                   && orientation > 1;
        }
        catch (Exception)
        {
            return false;
        }
    }

    // Encodes an RGBA8 image as PNG (no metadata is written).
    public static async Task<byte[]> EncodePngAsync(RgbaImage image)
    {
        CheckBuffer(image);
        try
        {
            using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
            BitmapEncoder encoder = await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, stream);
            encoder.SetPixelData(BitmapPixelFormat.Rgba8, BitmapAlphaMode.Straight, (uint)image.Width,
                                 (uint)image.Height, 96, 96, image.Pixels);
            await encoder.FlushAsync();
            stream.Seek(0);
            byte[] png = new byte[stream.Size];
            IBuffer read = await stream.ReadAsync(png.AsBuffer(), (uint)png.Length, InputStreamOptions.None);
            if (read.Length != png.Length)
                throw new ImageException("The image could not be encoded as PNG.");
            return png;
        }
        catch (Exception e) when (e is not ImageException and not OutOfMemoryException)
        {
            throw new ImageException("The image could not be encoded as PNG.", e);
        }
    }

    // Scales an image down to fit in maxSide x maxSide px (never enlarged, aspect kept) with the backend's
    // loomora_image_thumbnail.
    public static Task<RgbaImage> MakeThumbnailAsync(RgbaImage image, int maxSide = ThumbnailMaxSide)
    {
        CheckBuffer(image);
        return Task.Run(() => Thumbnail(image, maxSide));
    }

    // The PNG thumbnail of an image (256 px longest side), ready for the editor's add_image / replace_image.
    public static async Task<byte[]> MakeThumbnailPngAsync(RgbaImage image, int maxSide = ThumbnailMaxSide)
    {
        RgbaImage thumb = await MakeThumbnailAsync(image, maxSide).ConfigureAwait(false);
        return await EncodePngAsync(thumb).ConfigureAwait(false);
    }

    // The PNG thumbnail that is stored with an image: 256 px on the longest side, then 3/4 of the side again while the PNG is
    // above ThumbnailMaxBytes. Throws ImageException when even ThumbnailMinSide px is above it.
    public static async Task<byte[]> MakeStoredThumbnailPngAsync(RgbaImage image)
    {
        for (int side = ThumbnailMaxSide; side >= ThumbnailMinSide; side = side * 3 / 4)
        {
            byte[] png = await MakeThumbnailPngAsync(image, side).ConfigureAwait(false);
            if (png.Length <= ThumbnailMaxBytes)
                return png;
        }
        throw new ImageException("The thumbnail is larger than " + ThumbnailMaxBytes / 1024 + " KiB even at "
            + ThumbnailMinSide + " px.");
    }

    // The detected type (LOOMORA_IMAGE_TYPE_*) and the suggested computation mode (LOOMORA_IMAGE_MODE_*)
    // of an image, through loomora_image_detect.
    public static Task<(int Type, int Mode)> DetectAsync(RgbaImage image)
    {
        CheckBuffer(image);
        return Task.Run(() =>
        {
            int type, mode;
            int rc;
            unsafe
            {
                fixed (byte* rgba = image.Pixels)
                    rc = Native.ImageDetect(rgba, image.Width, image.Height, out type, out mode);
            }
            if (rc != 0)
                throw new ImageException("The image could not be analysed (code " + rc + ").");
            return (type, mode);
        });
    }

    private static unsafe RgbaImage Thumbnail(RgbaImage image, int maxSide)
    {
        int width, height;
        long size;
        fixed (byte* rgba = image.Pixels)
            size = Native.ImageThumbnail(rgba, image.Width, image.Height, maxSide, &width, &height, null, 0);
        if (size < 0)
            throw new ImageException("The thumbnail could not be made (code " + size + ").");
        byte[] output = new byte[size];
        fixed (byte* rgba = image.Pixels)
        fixed (byte* outPixels = output)
            size = Native.ImageThumbnail(rgba, image.Width, image.Height, maxSide, &width, &height, outPixels,
                                         (nuint)output.Length);
        if (size != output.Length)
            throw new ImageException("The thumbnail could not be made (code " + size + ").");
        return new RgbaImage(output, width, height);
    }

    private static void CheckBuffer(RgbaImage image)
    {
        if (image.Width < 1 || image.Height < 1 || image.Pixels.LongLength != (long)image.Width * image.Height * 4)
            throw new ArgumentException("The pixel buffer does not match the image size.", nameof(image));
    }

    // The container by signature, as the backend does it (PNG 89 50 4E 47 0D 0A 1A 0A, JPEG FF D8 FF,
    // WebP "RIFF" .... "WEBP"); null for anything else.
    private static ImageFormat? DetectFormat(IReadOnlyList<byte> b)
    {
        if (b.Count >= 8 && b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47 && b[4] == 0x0D
            && b[5] == 0x0A && b[6] == 0x1A && b[7] == 0x0A)
            return ImageFormat.Png;
        if (b.Count >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
            return ImageFormat.Jpeg;
        if (b.Count >= 12 && b[0] == 'R' && b[1] == 'I' && b[2] == 'F' && b[3] == 'F' && b[8] == 'W'
            && b[9] == 'E' && b[10] == 'B' && b[11] == 'P')
            return ImageFormat.Webp;
        return null;
    }

    private static string FormatLabel(ImageFormat format) => format switch
    {
        ImageFormat.Png => "PNG",
        ImageFormat.Jpeg => "JPEG",
        _ => "WebP",
    };
}
