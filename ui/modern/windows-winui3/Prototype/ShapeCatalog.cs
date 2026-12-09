// The shapes a support can take, in the order of the shape box and of the picker of the Supports page. Each shape has its
// English name (the Tag of its combo item, the name the code and the tests use), its pictogram and the feature of
// Session/Unavailable.cs that holds it back, or null when it is available.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Markup;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;

namespace Loomora.WinUI.Prototype;

// One shape choice. PathData is the path of the pictogram in a 16 by 16 box: the Data of a Path (the ShapeIcon style).
internal sealed record ShapeChoice(string Name, string PathData, string? UnavailableId)
{
    // The pictogram as a new geometry: the XAML parser reads the path data, as it does in markup.
    public Geometry? Pictogram => ((Path)XamlReader.Load(
        "<Path xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" Data=\"" + PathData + "\" />")).Data;

    // The automation id of the tile: supports.shape-<slug>, the name in lower case with a dash for each space.
    public string AutomationId => "supports.shape-" + Name.ToLowerInvariant().Replace(' ', '-');

    // False for a shape that this version does not offer: its tile is disabled.
    public bool Available => UnavailableId == null;

    // The reason a shape is not available, the help text of its tile. Null when it is available.
    public string? UnavailableReason => UnavailableId == null
        ? null
        : (Unavailable.Find(UnavailableId) ?? throw new InvalidOperationException("Unknown unavailable feature: " + UnavailableId)).Reason;
}

// The shape choices. Circle is first: the shape box starts on it.
internal static class ShapeCatalog
{
    public static IReadOnlyList<ShapeChoice> All { get; } = new[]
    {
        new ShapeChoice("Circle", "M 1.5,8 A 6.5,6.5 0 1 0 14.5,8 A 6.5,6.5 0 1 0 1.5,8 Z", null),
        new ShapeChoice("Ellipse", "M 0.5,8 A 7.5,4.5 0 1 0 15.5,8 A 7.5,4.5 0 1 0 0.5,8 Z", null),
        new ShapeChoice("Rectangle", "M 0.5,3.5 H 15.5 V 12.5 H 0.5 Z", null),
        new ShapeChoice("Square", "M 2.5,2.5 H 13.5 V 13.5 H 2.5 Z", null),
        new ShapeChoice("Regular polygon", "M 8,1 L 14.06,4.5 L 14.06,11.5 L 8,15 L 1.94,11.5 L 1.94,4.5 Z", null),
        new ShapeChoice("Heart", "M 8,14 C 3,10.5 1,8 1,5.2 C 1,3 2.7,1.5 4.6,1.5 C 6.2,1.5 7.4,2.5 8,3.6 C 8.6,2.5 9.8,1.5 11.4,1.5 C 13.3,1.5 15,3 15,5.2 C 15,8 13,10.5 8,14 Z", null),
        new ShapeChoice("Drop", "M 8,1 C 8,1 3,7 3,10 C 3,12.8 5.2,15 8,15 C 10.8,15 13,12.8 13,10 C 13,7 8,1 8,1 Z", null),
        new ShapeChoice("Star", "M 8,1.5 L 9.7,6.15 L 14.66,6.34 L 10.76,9.4 L 12.12,14.16 L 8,11.4 L 3.88,14.16 L 5.24,9.4 L 1.34,6.34 L 6.3,6.15 Z", null),
        new ShapeChoice("Clover", "M 0.8,4.6 A 3.8,3.8 0 1 0 8.4,4.6 A 3.8,3.8 0 1 0 0.8,4.6 Z M 7.6,4.6 A 3.8,3.8 0 1 0 15.2,4.6 A 3.8,3.8 0 1 0 7.6,4.6 Z M 0.8,11.4 A 3.8,3.8 0 1 0 8.4,11.4 A 3.8,3.8 0 1 0 0.8,11.4 Z M 7.6,11.4 A 3.8,3.8 0 1 0 15.2,11.4 A 3.8,3.8 0 1 0 7.6,11.4 Z", null),
        new ShapeChoice("Crescent moon", "M 8,1 A 7,7 0 0 0 8,15 A 7.62,7.62 0 0 1 8,1 Z", null),
        new ShapeChoice("CSV coordinates", "M 2.5,12.5 L 3,6 L 7,3 L 11,6 L 13.5,4.5 L 13.5,12.5 Z", "support.csv"),
    };
}
