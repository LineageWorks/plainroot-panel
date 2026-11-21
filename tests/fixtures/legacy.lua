return {
  panels = {
    { id = "shared", monitors = "all", deny_monitors = {"eDP-1", "DP-2"}, anchor = "bottom" },
    { id = "laptop", monitors = "eDP-1", direction = "rtl", background = "#020406" },
    { id = "overlap", monitors = {"eDP-1", "HDMI-A-1"} },
  },
}
