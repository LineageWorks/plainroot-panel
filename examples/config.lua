-- Shared panels appear on every connected monitor.
-- Use a monitor name or list of names to target selected monitors.
-- deny_monitors is applied after monitors and uses the same syntax.
-- anchor accepts top, bottom, start, or end; start/end follow direction.
-- direction is ltr by default; set it to rtl for right-to-left layouts.
-- Panels sharing an edge stack inward in the order listed.
return {
  panels = {
    {
      id = "main",
      monitors = "all",
      -- deny_monitors = { "DP-2" },
      anchor = "top",
      background = "#000000",
    },
    -- {
    --   id = "external",
    --   monitors = "DP-1",
    --   anchor = "start",
    --   direction = "rtl",
    --   background = "#18202a",
    -- },
  },
}
