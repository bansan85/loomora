# App icon

`mark.svg` is the app mark: a ring of thread through six nails. It is 256 by 256 with a transparent background.

The thread uses the accent token and the nails use the text token of the web UI (`ui/modern/web-ts/index.html`). Dark values apply under `prefers-color-scheme: dark`. A tool that ignores the `<style>` block renders the light values.

The nails have a light outline. Without it, the dark nails disappear on a dark background, which happens when the app forces its dark theme while the system is in light mode.

The title bar draws the same geometry in code (`ShellTitleBar.DrawLogo`). The MAUI app icon does not use this mark yet.
