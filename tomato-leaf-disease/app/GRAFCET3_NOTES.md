# Grafcet3 changes (keep the diagram in step with Controller.swift)

- 2026-12-08: new transition **X33 → X38** on `cropFail` (the JPEG cannot be decoded or cropped; treated as a failed fetch, so the screen shows 「未連線」).
  It replaces the old code that changed steps inside the datapath (`X33=false; X32=true`), which broke the MIAT rule.
  Please add this arrow to Grafcet3 in the architecture diagram (figure 10).
