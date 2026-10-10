-- Shared panels appear on every connected monitor.
-- A monitor name such as "eDP-1" targets one monitor.
-- Panels stack from the top in the order listed.
return {
  panels = {
    {
      id = "main",
      monitor = "all",
      background = "#000000",
    },
    -- {
    --   id = "external",
    --   monitor = "DP-1",
    --   background = "#18202a",
    -- },
  },
}
