-- Open the Ambient Background and Theme selectors (direct Quickshell IPC with CLI fallback).
local bg_cmd = 'omarchy-shell -q avillagran.ambient-selector toggleBackgrounds || "$HOME/.local/bin/omarchy-ambient-select" backgrounds || omarchy-ambient-select backgrounds'
local theme_cmd = 'omarchy-shell -q avillagran.ambient-selector toggleThemes || "$HOME/.local/bin/omarchy-ambient-select" themes || omarchy-ambient-select themes'

hl.unbind("SUPER + CTRL + SPACE")
o.bind("SUPER + CTRL + SPACE", "Background selector", bg_cmd)

hl.unbind("SUPER + CTRL + W")
o.bind("SUPER + CTRL + W", "Background selector", bg_cmd)

hl.unbind("SUPER + SHIFT + CTRL + SPACE")
o.bind("SUPER + SHIFT + CTRL + SPACE", "Theme selector", theme_cmd)

hl.unbind("SUPER + CTRL + T")
o.bind("SUPER + CTRL + T", "Theme selector", theme_cmd)
