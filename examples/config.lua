-- Shared panels appear on every connected monitor.
-- Use a monitor name or list of names to target selected monitors.
-- deny_monitors is applied after monitors and uses the same syntax.
-- Panels stack from the top in the order listed.
return {
  panels = {
    {
      id = "main",
      monitors = "all",
      -- deny_monitors = { "DP-2" },
      background = "#000000",
    },
    -- {
    --   id = "external",
    --   monitors = "DP-1",
    --   background = "#18202a",
    -- },
  },
}
