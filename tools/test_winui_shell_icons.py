#!/usr/bin/env python
"""Guard of the navigation icons of the WinUI 3 shell (ui/modern/windows-winui3/Prototype/ShellWindow.xaml).

Usage:
  python tools/test_winui_shell_icons.py

An `Icon="Name"` attribute on a NavigationViewItem is converted by the XAML parser to an IconElement. The
text must be a member of the Microsoft.UI.Xaml.Controls.Symbol enumeration, otherwise the parser throws a
XamlParseException in ShellWindow.InitializeComponent and the application crashes at start-up.
Nothing is built: the test reads the XAML file. Standard library only (Python 3.8+).
"""
import re
import unittest
from pathlib import Path

SHELL_XAML = Path(__file__).resolve().parent.parent / "ui" / "modern" / "windows-winui3" / "Prototype" / "ShellWindow.xaml"

# Members of Microsoft.UI.Xaml.Controls.Symbol used by the shell. A new icon is added here once checked
# against the Symbol enumeration of the Windows App SDK.
KNOWN_SYMBOLS = frozenset({
    "Calculator", "Crop", "Download", "Globe", "Home", "Pictures", "Pin", "Play", "Send", "Setting",
})

ICON_ATTRIBUTE = re.compile(r'<NavigationViewItem\b[^>]*?\bIcon="([^"]*)"')


class ShellIconsTest(unittest.TestCase):
    def test_shell_declares_icons(self):
        text = SHELL_XAML.read_text(encoding="utf-8")
        self.assertTrue(ICON_ATTRIBUTE.search(text), "no NavigationViewItem Icon found in %s" % SHELL_XAML)

    def test_every_navigation_icon_is_a_symbol(self):
        text = SHELL_XAML.read_text(encoding="utf-8")
        unknown = sorted({name for name in ICON_ATTRIBUTE.findall(text) if name not in KNOWN_SYMBOLS})
        self.assertEqual(unknown, [], "Icon values that are not members of the Symbol enumeration")

    def test_images_item_uses_the_pictures_symbol(self):
        text = SHELL_XAML.read_text(encoding="utf-8")
        match = re.search(r'<NavigationViewItem\b[^>]*?\bTag="images"[^>]*?\bIcon="([^"]*)"', text)
        self.assertIsNotNone(match)
        self.assertEqual(match.group(1), "Pictures")


if __name__ == "__main__":
    unittest.main()
