# Themes

[Português](temas.md)

A theme is a `.json` file in `Xtreme360/themes`, on the console's hard drive. Copy it there by FTP or a USB drive, and choose it in
**Settings > Themes**. Going over one shows it on all of the screen, **A** keeps it, and **Save this one** makes a file of the look you have now.

```json
{
  "name": "Ocean at night",
  "accent": "#4FC3F7",
  "background_top": "#0F3A57",
  "background_bottom": "#071B28",
  "surface": "#12303F",
  "corner_radius": 20,
  "shadow": 40,
  "transition": 2,
  "transition_speed": 1
}
```

| | |
|---|---|
| `accent` | What's selected |
| `background_top`, `background_bottom` | Behind everything, from the top to the bottom |
| `surface` | Panels |
| `corner_radius` | 0 is straight, 32 the roundest |
| `shadow` | 0 to 100 |
| `transition` | 0 none, 1 fading, 2 sliding, 3 growing |
| `transition_speed` | 0 fast, 1 normal, 2 slow |

There's room for 12: the launcher's 6 and 6 of yours. **Y** deletes one of yours, to make another.

What's missing stays as the launcher comes. Text is always light, so a background that's too light for it is darkened.

**Ubuntu** and **Zorin**, among the launcher's own, are an honorable mention of two Linux systems: only their colors, with no link to them.
