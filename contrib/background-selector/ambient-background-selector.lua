-- Open the Ambient Background and Theme selectors (direct Quickshell IPC with CLI fallback).
local bg_cmd = 'omarchy-shell avillagran.ambient-selector toggleBackgrounds >/dev/null 2>&1 || "$HOME/.local/bin/omarchy-ambient-select" backgrounds || omarchy-ambient-select backgrounds'
local theme_cmd = 'omarchy-shell avillagran.ambient-selector toggleThemes >/dev/null 2>&1 || "$HOME/.local/bin/omarchy-ambient-select" themes || omarchy-ambient-select themes'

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

-- While Ambient replaces OWE (or shutdown outro is enabled), put ~/.local/bin
-- ahead of /usr/bin (and ahead of $OMARCHY_PATH/bin when outro is enabled) in
-- Hyprland's PATH so omarchy-shell and omarchy-menu reach Ambient's reversible shims.
do
  local home = os.getenv("HOME") or ""
  if home ~= "" then
    local marker = io.open(home .. "/.local/state/omarchy/ambient-replaced-owe", "r")
    local outro_enabled = false
    local outro_f = io.open(home .. "/.config/omarchy/ambient/outro.conf", "r")
    if outro_f then
      local txt = outro_f:read("*a") or ""
      outro_f:close()
      if txt:match("enabled=yes") then outro_enabled = true end
    end
    if marker or outro_enabled then
      if marker then marker:close() end
      local shim_dir = home .. "/.local/bin"
      local omarchy_bin = (os.getenv("OMARCHY_PATH") or "/usr/share/omarchy") .. "/bin"
      local cur = os.getenv("PATH") or "/usr/local/bin:/usr/bin"
      local kept = {}
      for entry in cur:gmatch("[^:]+") do
        if entry ~= shim_dir then table.insert(kept, entry) end
      end
      local pos = (not outro_enabled and kept[1] == omarchy_bin) and 2 or 1
      table.insert(kept, pos, shim_dir)
      hl.env("PATH", table.concat(kept, ":"))
    end
  end
end
