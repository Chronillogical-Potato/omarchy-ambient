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

-- Keep Ambient's video layer instant on boot/theme handoffs, matching OWE's rule.
hl.layer_rule({ match = { namespace = "^omarchy-ambient-video$" }, no_anim = true, animation = "none" })

-- While Ambient replaces OWE, put ~/.local/bin before /usr/bin in Hyprland's PATH
-- so omarchy-shell and omarchy-theme-bg-boot-intro reach Ambient's reversible `owe` shim.
do
  local home = os.getenv("HOME") or ""
  if home ~= "" then
    local marker = io.open(home .. "/.local/state/omarchy/ambient-replaced-owe", "r")
    if marker then
      marker:close()
      local shim_dir = home .. "/.local/bin"
      local omarchy_bin = (os.getenv("OMARCHY_PATH") or "/usr/share/omarchy") .. "/bin"
      local cur = os.getenv("PATH") or "/usr/local/bin:/usr/bin"
      local kept = {}
      for entry in cur:gmatch("[^:]+") do
        if entry ~= shim_dir then table.insert(kept, entry) end
      end
      local pos = (kept[1] == omarchy_bin) and 2 or 1
      table.insert(kept, pos, shim_dir)
      hl.env("PATH", table.concat(kept, ":"))
    end
  end
end
