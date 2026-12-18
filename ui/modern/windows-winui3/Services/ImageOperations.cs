// The pixel operations of the image editor, through the backend (spec 004, loomora_image.h): the mirror, the
// rotation and the crop (loomora_image_crop_rotate) and the colour adjustments (loomora_image_adjust). Each call
// takes an RGBA8 picture and returns a new one; the input is never changed. The work runs on a worker thread.
//
// The backend follows the buffer convention of the API: a call with no output buffer only measures the result
// (the size, and the dimensions for crop_rotate), then the result is written into a buffer of that size.
using System;
using System.Threading.Tasks;

namespace Loomora.WinUI.Services;

internal static class ImageOperations
{
    // The flags of crop_rotate (LOOMORA_IMAGE_FLIP_H, LOOMORA_IMAGE_FLIP_V, LOOMORA_IMAGE_MASK_CIRCLE).
    public const uint FlipHorizontal = 1;
    public const uint FlipVertical = 2;
    public const uint MaskCircle = 4;

    // The flags of adjust (LOOMORA_IMAGE_ADJ_GRAYSCALE, LOOMORA_IMAGE_ADJ_THRESHOLD, LOOMORA_IMAGE_ADJ_INVERT).
    public const uint Grayscale = 1;
    public const uint Threshold = 2;
    public const uint Invert = 4;

    // The smallest blur the backend applies. A lower blur is off.
    public const double MinimumBlur = 0.01;

    // The size of the picture after the mirror and the rotation, before any crop.
    public static Task<(int Width, int Height)> CanvasSizeAsync(RgbaImage source, uint flags, double rotation)
    {
        CheckBuffer(source);
        return Task.Run(() => Canvas(source, flags, rotation));
    }

    // The mirror, the rotation and the crop rectangle (crop 0 x 0 selects the whole canvas), with the circle mask
    // when the flag is set. The crop may reach beyond the canvas: the pixels there are transparent.
    public static Task<RgbaImage> CropRotateAsync(RgbaImage source, uint flags, double rotation, int cropX, int cropY,
                                                  int cropWidth, int cropHeight)
    {
        CheckBuffer(source);
        return Task.Run(() => CropRotate(source, flags, rotation, cropX, cropY, cropWidth, cropHeight));
    }

    // The colour adjustments in the backend's order (blur, grayscale, brightness and contrast and gamma, threshold,
    // invert). A neutral value skips its step; the threshold is used only when the Threshold flag is set.
    public static Task<RgbaImage> AdjustAsync(RgbaImage source, double brightness, double contrast, double gamma,
                                              double blur, int threshold, uint flags)
    {
        CheckBuffer(source);
        return Task.Run(() => Adjust(source, brightness, contrast, gamma, blur, threshold, flags));
    }

    private static unsafe (int Width, int Height) Canvas(RgbaImage source, uint flags, double rotation)
    {
        int width, height;
        long size;
        fixed (byte* rgba = source.Pixels)
            size = Native.ImageCropRotate(rgba, source.Width, source.Height, flags, rotation, 0, 0, 0, 0, &width,
                                          &height, null, 0);
        if (size < 0)
            throw Failure("rotated", size);
        return (width, height);
    }

    private static unsafe RgbaImage CropRotate(RgbaImage source, uint flags, double rotation, int cropX, int cropY,
                                               int cropWidth, int cropHeight)
    {
        int width, height;
        long size;
        fixed (byte* rgba = source.Pixels)
            size = Native.ImageCropRotate(rgba, source.Width, source.Height, flags, rotation, cropX, cropY,
                                          cropWidth, cropHeight, &width, &height, null, 0);
        if (size < 0)
            throw Failure("cropped", size);
        byte[] output = new byte[size];
        fixed (byte* rgba = source.Pixels)
        fixed (byte* pixels = output)
            size = Native.ImageCropRotate(rgba, source.Width, source.Height, flags, rotation, cropX, cropY,
                                          cropWidth, cropHeight, &width, &height, pixels, (nuint)output.Length);
        if (size != output.Length)
            throw Failure("cropped", size);
        return new RgbaImage(output, width, height);
    }

    private static unsafe RgbaImage Adjust(RgbaImage source, double brightness, double contrast, double gamma,
                                           double blur, int threshold, uint flags)
    {
        // The blur needs a scratch buffer of the picture's size; the backend does not read it when the blur is off.
        byte[]? scratch = blur >= MinimumBlur ? new byte[source.Pixels.Length] : null;
        byte[] output = new byte[source.Pixels.Length];
        long size;
        fixed (byte* rgba = source.Pixels)
        fixed (byte* pixels = output)
        fixed (byte* work = scratch)
            size = Native.ImageAdjust(rgba, source.Width, source.Height, brightness, contrast, gamma, blur,
                                      threshold, flags, pixels, (nuint)output.Length, work,
                                      (nuint)(scratch?.Length ?? 0));
        if (size != output.Length)
            throw Failure("adjusted", size);
        return new RgbaImage(output, source.Width, source.Height);
    }

    private static PictureException Failure(string verb, long code) =>
        new PictureException("The picture could not be " + verb + " (code " + code + ").");

    private static void CheckBuffer(RgbaImage image)
    {
        if (image.Width < 1 || image.Height < 1 || image.Pixels.LongLength != (long)image.Width * image.Height * 4)
            throw new ArgumentException("The pixel buffer does not match the picture size.", nameof(image));
    }
}
