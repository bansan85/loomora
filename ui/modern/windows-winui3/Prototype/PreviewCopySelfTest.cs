// The checks of the preview copy's blur scale that need no UI: the scale is the ratio of the copy's longer side to the picture's,
// it is 1 when the copy has the picture's size, a blur is scaled by it and the other settings of the edit are kept. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class PreviewCopySelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckScaleOfLargerPicture(failures);
        CheckScaleIsOneWithinLimit(failures);
        CheckScaleUsesLongerSidePortrait(failures);
        CheckScaleRefusesEmptySide(failures);
        CheckBlurIsScaled(failures);
        CheckZeroBlurStaysZero(failures);
        CheckOtherSettingsKept(failures);
    }

    // A 4000 by 3000 picture copied to 512 by 384 scales the blur by 512 / 4000.
    private static void CheckScaleOfLargerPicture(List<string> failures)
    {
        Expect(failures, Near(ImageEditPipeline.PreviewBlurScale(4000, 3000, 512, 384), 0.128),
               "a 4000 by 3000 picture copied to 512 by 384 must scale the blur by 0.128");
    }

    // A picture within the limit has a copy of its own size, so the scale is exactly 1, also at the limit itself.
    private static void CheckScaleIsOneWithinLimit(List<string> failures)
    {
        Expect(failures, ImageEditPipeline.PreviewBlurScale(400, 300, 400, 300) == 1,
               "a picture within the limit must keep a blur scale of 1");
        Expect(failures, ImageEditPipeline.PreviewBlurScale(512, 384, 512, 384) == 1,
               "a picture of exactly the limit must keep a blur scale of 1");
    }

    // The longer side decides for a portrait picture too: 3000 by 4000 copied to 384 by 512 scales by 512 / 4000.
    private static void CheckScaleUsesLongerSidePortrait(List<string> failures)
    {
        Expect(failures, Near(ImageEditPipeline.PreviewBlurScale(3000, 4000, 384, 512), 0.128),
               "a portrait picture must scale the blur by the ratio of its longer side");
    }

    // A picture or a copy with an empty side has no scale to give.
    private static void CheckScaleRefusesEmptySide(List<string> failures)
    {
        Expect(failures, Throws<ArgumentOutOfRangeException>(() => ImageEditPipeline.PreviewBlurScale(0, 3000, 512, 384)),
               "a picture with an empty side must be refused");
        Expect(failures, Throws<ArgumentOutOfRangeException>(() => ImageEditPipeline.PreviewBlurScale(4000, 3000, 0, 384)),
               "a copy with an empty side must be refused");
    }

    // A blur of 50 at a scale of 0.128 is 6.4 on the copy.
    private static void CheckBlurIsScaled(List<string> failures)
    {
        Expect(failures, Near(ImageEditPipeline.WithPreviewBlur(new ImageEdit(Blur: 50), 0.128).Blur, 6.4),
               "a blur of 50 at a scale of 0.128 must be 6.4 on the preview copy");
    }

    // A blur of 0 stays 0: the scale never turns the blur on.
    private static void CheckZeroBlurStaysZero(List<string> failures)
    {
        Expect(failures, ImageEditPipeline.WithPreviewBlur(ImageEdit.None, 0.128).Blur == 0,
               "a blur of 0 must stay 0 on the preview copy");
    }

    // Only the blur changes: the other settings are kept, and the edit given is not modified.
    private static void CheckOtherSettingsKept(List<string> failures)
    {
        var edit = new ImageEdit(Zoom: 150, Brightness: 20, Blur: 50, Threshold: 128);
        ImageEdit scaled = ImageEditPipeline.WithPreviewBlur(edit, 0.128);
        Expect(failures, scaled.Zoom == 150 && scaled.Brightness == 20 && scaled.Threshold == 128,
               "scaling the blur must keep the other settings of the edit");
        Expect(failures, edit.Blur == 50, "scaling the blur must not change the edit it is given");
    }

    private static bool Near(double actual, double expected) => Math.Abs(actual - expected) < 1e-9;

    private static bool Throws<TException>(Action action) where TException : Exception
    {
        try
        {
            action();
            return false;
        }
        catch (TException)
        {
            return true;
        }
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("preview copy, " + what);
    }
}
