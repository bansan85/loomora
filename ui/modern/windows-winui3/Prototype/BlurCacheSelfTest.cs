// The checks of the blur cache of the image preview that need no UI: a key reuses the kept blur only when the image, the crop
// and the rotation in pixels, and the blur are all equal, a blur kept before a Clear is dropped, a blur below the minimum is
// off, and two caches keep their own entries. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Prototype;

internal static class BlurCacheSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSameKeyReuses(failures);
        CheckOtherBlurDoesNotReuse(failures);
        CheckOtherRotationDoesNotReuse(failures);
        CheckOtherImageDoesNotReuse(failures);
        CheckOtherZoomDoesNotReuse(failures);
        CheckOtherFlipDoesNotReuse(failures);
        CheckOtherPanDoesNotReuse(failures);
        CheckClearDropsEntry(failures);
        CheckStaleKeepIsDropped(failures);
        CheckBlurOff(failures);
        CheckSeparateCachesKeepTheirOwnEntry(failures);
    }

    // The same image, crop, rotation and blur reuse the kept blur.
    private static void CheckSameKeyReuses(List<string> failures)
    {
        RgbaImage image = NewImage();
        RgbaImage blurred = NewImage();
        var cache = new BlurCache();
        cache.Keep(KeyOf(image), blurred, cache.Generation);
        Expect(failures, ReferenceEquals(cache.Find(KeyOf(image)), blurred),
               "the same image, crop, rotation and blur must reuse the kept blur");
    }

    private static void CheckOtherBlurDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(image, blur: 3)) == null,
               "a different blur must not reuse the kept blur");
    }

    private static void CheckOtherRotationDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(image, rotation: 90)) == null,
               "a different rotation must not reuse the kept blur");
    }

    // An image with the same pixels is another image: the identity of the source decides.
    private static void CheckOtherImageDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(NewImage())) == null,
               "a different image must not reuse the kept blur");
    }

    // A zoom changes the crop in pixels, so the crop size is what the key compares.
    private static void CheckOtherZoomDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(image, width: 50, height: 50)) == null,
               "a different zoom, which changes the crop in pixels, must not reuse the kept blur");
    }

    private static void CheckOtherFlipDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(image, flags: ImageOperations.FlipHorizontal)) == null,
               "a different mirror must not reuse the kept blur");
    }

    // A pan moves the crop origin in pixels.
    private static void CheckOtherPanDoesNotReuse(List<string> failures)
    {
        RgbaImage image = NewImage();
        Expect(failures, FindAfterKeep(KeyOf(image), KeyOf(image, x: 5)) == null,
               "a different pan, which moves the crop in pixels, must not reuse the kept blur");
    }

    private static void CheckClearDropsEntry(List<string> failures)
    {
        RgbaImage image = NewImage();
        var cache = new BlurCache();
        cache.Keep(KeyOf(image), NewImage(), cache.Generation);
        cache.Clear();
        Expect(failures, cache.Find(KeyOf(image)) == null, "a cleared cache must not reuse the kept blur");
    }

    // A blur started before a Clear finishes after it: its result is not kept.
    private static void CheckStaleKeepIsDropped(List<string> failures)
    {
        RgbaImage image = NewImage();
        var cache = new BlurCache();
        int generation = cache.Generation;
        cache.Clear();
        cache.Keep(KeyOf(image), NewImage(), generation);
        Expect(failures, cache.Find(KeyOf(image)) == null, "a blur started before a Clear must not be kept");
    }

    // The blur is off below the minimum the backend applies: such a target takes the path with no cache.
    private static void CheckBlurOff(List<string> failures)
    {
        Expect(failures, !BlurCache.IsBlurOn(0), "a blur of 0 must be off");
        Expect(failures, !BlurCache.IsBlurOn(0.005), "a blur below the minimum must be off");
        Expect(failures, BlurCache.IsBlurOn(ImageOperations.MinimumBlur), "a blur at the minimum must be on");
        Expect(failures, BlurCache.IsBlurOn(2), "a blur of 2 must be on");
    }

    // The target and the source each have their own cache: a key kept in one is not found in the other, and a Clear of one keeps
    // the entry of the other.
    private static void CheckSeparateCachesKeepTheirOwnEntry(List<string> failures)
    {
        RgbaImage image = NewImage();
        var target = new BlurCache();
        var source = new BlurCache();
        target.Keep(KeyOf(image), NewImage(), target.Generation);
        Expect(failures, source.Find(KeyOf(image)) == null, "a key kept in one cache must not be found in another cache");
        RgbaImage sourceBlurred = NewImage();
        source.Keep(KeyOf(image), sourceBlurred, source.Generation);
        target.Clear();
        Expect(failures, ReferenceEquals(source.Find(KeyOf(image)), sourceBlurred),
               "clearing one cache must not drop the entry of another cache");
    }

    // The blur found for `wanted` after `kept` was kept: null when the wanted key does not reuse it.
    private static RgbaImage? FindAfterKeep(BlurKey kept, BlurKey wanted)
    {
        var cache = new BlurCache();
        cache.Keep(kept, NewImage(), cache.Generation);
        return cache.Find(wanted);
    }

    // A key for a 100 by 100 crop at the origin, with no mirror and no turn, and a blur of 2.
    private static BlurKey KeyOf(RgbaImage image, double blur = 2, double rotation = 0, uint flags = 0, int x = 0,
                                 int width = 100, int height = 100) =>
        new BlurKey(image, new PixelCrop(flags, rotation, x, 0, width, height), blur);

    private static RgbaImage NewImage() => new RgbaImage(new byte[4], 1, 1);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("blur cache, " + what);
    }
}
