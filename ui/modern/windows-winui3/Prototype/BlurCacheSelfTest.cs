// The checks of the blur cache of the picture preview that need no UI: a key reuses the kept blur only when the picture, the crop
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
        CheckOtherPictureDoesNotReuse(failures);
        CheckOtherZoomDoesNotReuse(failures);
        CheckOtherFlipDoesNotReuse(failures);
        CheckOtherPanDoesNotReuse(failures);
        CheckClearDropsEntry(failures);
        CheckStaleKeepIsDropped(failures);
        CheckBlurOff(failures);
        CheckSeparateCachesKeepTheirOwnEntry(failures);
    }

    // The same picture, crop, rotation and blur reuse the kept blur.
    private static void CheckSameKeyReuses(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        RgbaImage blurred = NewPicture();
        var cache = new BlurCache();
        cache.Keep(KeyOf(picture), blurred, cache.Generation);
        Expect(failures, ReferenceEquals(cache.Find(KeyOf(picture)), blurred),
               "the same picture, crop, rotation and blur must reuse the kept blur");
    }

    private static void CheckOtherBlurDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(picture, blur: 3)) == null,
               "a different blur must not reuse the kept blur");
    }

    private static void CheckOtherRotationDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(picture, rotation: 90)) == null,
               "a different rotation must not reuse the kept blur");
    }

    // A picture with the same pixels is another picture: the identity of the source decides.
    private static void CheckOtherPictureDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(NewPicture())) == null,
               "a different picture must not reuse the kept blur");
    }

    // A zoom changes the crop in pixels, so the crop size is what the key compares.
    private static void CheckOtherZoomDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(picture, width: 50, height: 50)) == null,
               "a different zoom, which changes the crop in pixels, must not reuse the kept blur");
    }

    private static void CheckOtherFlipDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(picture, flags: ImageOperations.FlipHorizontal)) == null,
               "a different mirror must not reuse the kept blur");
    }

    // A pan moves the crop origin in pixels.
    private static void CheckOtherPanDoesNotReuse(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        Expect(failures, FindAfterKeep(KeyOf(picture), KeyOf(picture, x: 5)) == null,
               "a different pan, which moves the crop in pixels, must not reuse the kept blur");
    }

    private static void CheckClearDropsEntry(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        var cache = new BlurCache();
        cache.Keep(KeyOf(picture), NewPicture(), cache.Generation);
        cache.Clear();
        Expect(failures, cache.Find(KeyOf(picture)) == null, "a cleared cache must not reuse the kept blur");
    }

    // A blur started before a Clear finishes after it: its result is not kept.
    private static void CheckStaleKeepIsDropped(List<string> failures)
    {
        RgbaImage picture = NewPicture();
        var cache = new BlurCache();
        int generation = cache.Generation;
        cache.Clear();
        cache.Keep(KeyOf(picture), NewPicture(), generation);
        Expect(failures, cache.Find(KeyOf(picture)) == null, "a blur started before a Clear must not be kept");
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
        RgbaImage picture = NewPicture();
        var target = new BlurCache();
        var source = new BlurCache();
        target.Keep(KeyOf(picture), NewPicture(), target.Generation);
        Expect(failures, source.Find(KeyOf(picture)) == null, "a key kept in one cache must not be found in another cache");
        RgbaImage sourceBlurred = NewPicture();
        source.Keep(KeyOf(picture), sourceBlurred, source.Generation);
        target.Clear();
        Expect(failures, ReferenceEquals(source.Find(KeyOf(picture)), sourceBlurred),
               "clearing one cache must not drop the entry of another cache");
    }

    // The blur found for `wanted` after `kept` was kept: null when the wanted key does not reuse it.
    private static RgbaImage? FindAfterKeep(BlurKey kept, BlurKey wanted)
    {
        var cache = new BlurCache();
        cache.Keep(kept, NewPicture(), cache.Generation);
        return cache.Find(wanted);
    }

    // A key for a 100 by 100 crop at the origin, with no mirror and no turn, and a blur of 2.
    private static BlurKey KeyOf(RgbaImage picture, double blur = 2, double rotation = 0, uint flags = 0, int x = 0,
                                 int width = 100, int height = 100) =>
        new BlurKey(picture, new PixelCrop(flags, rotation, x, 0, width, height), blur);

    private static RgbaImage NewPicture() => new RgbaImage(new byte[4], 1, 1);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("blur cache, " + what);
    }
}
