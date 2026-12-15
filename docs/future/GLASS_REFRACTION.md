# Glass refraction (on again: 0.32.1, thin pane iGlassRefraction=1, with the 0.6.139 edge-taper warp)

Built in 0.6.137 to 0.6.142, taken out in 0.6.148 (owner didn't like the look), put back off in 0.6.150 so it can be
tried again. Planned feature P31. Turn it on with `[RT] iGlassRefraction` (1 window pane, 2 thick glass); it has no menu
switch, key or benchmark step.

## What it does and what we learned
- The pane is treated as a slab (index 1.5): the view ray bends in and back out, so it leaves shifted sideways, more at a
  slant, none head-on. Window pane = 3 cm (very subtle), thick glass = 25 cm.
- The shift is measured 1 m behind the glass and applied to the finished image in GlassComposite.
- 0.6.137 traced to the true surface behind: people and objects showed twice. A smooth warp fixed that (0.6.138).
- Tapering the shift near pane edges (0.6.139) made square ceiling lights wavy; an even shift (0.6.140) fixed that.
- Cost in the benchmark: next to nothing (0.05 ms, within noise). Verdict: barely noticeable, and not liked.
- Not tried: an "uneven glass" warp, or only bending thick doors and curved glass.
- To bring back the menu switch: OSF Settings schema, `tools/make_options_esm.py` (form ids 0x0100081E, 1F),
  `papyrus/SFRT_OptionsQuest.psc` and main.cpp's MenuEffect list.
