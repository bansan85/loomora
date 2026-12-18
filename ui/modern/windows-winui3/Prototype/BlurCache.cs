// The blurred picture of the picture preview, kept for the next preview of the same picture. When only the levels, the
// grayscale, the threshold or the invert change, the blur is not computed again. One entry per instance: an entry is an
// RGBA buffer of the preview copy's size. The page keeps one instance for the target and one for the source. The key
// holds everything the blur reads: the source picture, the crop and the rotation in pixels (the zoom, the pan, the
// mirror and the support's crop all reach the backend through them), and the blur. Used on the UI thread only.
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Prototype;

// The arguments of loomora_image_crop_rotate for a target, in canvas px: the flags (mirror, circle mask), the rotation and the crop.
internal sealed record PixelCrop(uint Flags, double Rotation, int X, int Y, int Width, int Height);

// The source picture (by reference, its pixels are not compared), its crop, and the blur radius.
internal sealed record BlurKey(RgbaImage Picture, PixelCrop Crop, double Blur);

internal sealed class BlurCache
{
    private BlurKey? _key;
    private RgbaImage? _blurred;
    private int _generation;

    // Increases on each Clear. A blur is kept only when its generation is the current one.
    public int Generation => _generation;

    // The blurred picture kept for this key, or null when the kept entry has another key.
    public RgbaImage? Find(BlurKey key) => _key is { } kept && kept.Equals(key) ? _blurred : null;

    // Replaces the entry with this key and its blurred picture. Dropped when a Clear came after the blur started.
    public void Keep(BlurKey key, RgbaImage blurred, int generation)
    {
        if (generation != _generation)
            return;
        _key = key;
        _blurred = blurred;
    }

    // Drops the entry. A blur still running is not kept when it ends.
    public void Clear()
    {
        _key = null;
        _blurred = null;
        _generation++;
    }

    // The blur is on from the minimum the backend applies. Below it the backend does not blur.
    public static bool IsBlurOn(double blur) => blur >= ImageOperations.MinimumBlur;
}
