# A case to print

![The two cases](../docs/case/render-all.webp)

A two-part case for the YD-ESP32-S3 board (the "N16R8" one, without pin headers) with half of a
GBA link cable soldered into it, 38.3 by 69.1 by 10.5 mm. The lid slides in from the USB end on
dovetail rails and snaps home: two flexible arms at the front of the lid carry a tooth that drops
into a notch in each rail. To open it, push the lid towards the USB end. With the USB cable plugged
in it cannot slide out. No screws, no supports.

The board, every clearance, the rails and the latch are those of the
[SC64 Link case](https://github.com/99retro/sc64-link/tree/main/case), which was printed and fitted
on a Bambu Lab A1 in PLA (0.4 mm nozzle, 0.20 mm layers), and of the PS1 Link case made from it.
What is new here is the cable: a channel along one long wall, a zig-zag that holds the cable, a round
exit, a wire channel under the lid, and the two lids. **None of it has been printed yet**: the parts
pass the checks below and a slicer with no warning, and that is all that is known.

| Lid | What is on it |
|---|---|
| `lid-buttons.stl` | a GBA's face: the D-pad, a screen, A and B, where a GBA has them |
| `lid-mark.stl` | the project's mark alone (`tools/pixel_art.py`, the same grid as `brand/logo-mark.svg`) |

![From above](../docs/case/render-top.webp)

## The cable

The four wires go into J1, the header on the 3V3/5V side: **GPIO 11 (SC) pin 17, GPIO 12 (SD) pin
18, GPIO 13 (SI) pin 19, GND pin 22**. Those are the last pins of the row at the USB end, 4.4 to
17.1 mm from the USB edge of the board (Espressif's DevKitC-1 pin table, the YD board's drawing).

The cable leaves through a **round hole (4.3 mm, for a 4.0 mm cable) in the end opposite the USB
ports**, and runs inside along the J1 wall in its own 4.4 mm channel, beside the board, up to the
pins. Why that way and not a hole in the long wall next to the pins: the USB end is taken by the two
plugs, and a hole in the long wall would only have the 2 mm wall to grip the cable, with no room for
a strain relief, and the cable would stick out sideways. The channel holds 45 mm of cable,
the wires out of the jacket stay short (about 15 mm), and the cable leaves the end parallel to the
USB cable at the other. What it costs: the case is 5.6 mm wider than the PS1 Link one, and the
cable passes about 6 mm beside the module's antenna (outside its footprint; what that does to the
Wi-Fi has not been measured).

- **Strain relief:** three ribs on alternate sides of the channel (y 30, 38 and 46 mm) make the
  cable snake 1 mm sideways at each, and the lid stops it lifting out (0.55 mm over it). A pull on
  the cable stops at the ribs, not at the solder joints.
- **Headroom over the pins:** the lid has a 3.8 mm wide, 0.8 mm deep channel underneath, over the J1
  pins and along its whole length (the lid slides over the pins on its way in), so there is 4.5 mm
  from the board to the lid there, room for a solder blob and a wire bent over. Elsewhere it is
  3.7 mm, as on the siblings, and the lid still holds the board down by the USB sockets.

To fit it: push the cut end of the cable through the hole from outside, leave about 47 mm of
jacket inside and free 20 mm of wires past it, solder them from the top (find which colour is which
pin of the plug with a meter: the colours are not the same on every cable), put the board in, press
the jacket down into the channel past the three ribs so that the jacket ends where the divider
starts, lay the wires flat towards the channel and slide the lid on.

## Printing

The files are in [`docs/case/`](../docs/case/). Base as it is, lid face up.

- **One colour:** `base.stl` and one lid. About 38 minutes and 14 g. For the face in a second colour
  without a multi-colour printer, print the lid alone and change filament at z 2.0 mm for
  `lid-buttons` (the screen stays a recess) and at z 1.6 mm for `lid-mark`.
- **Several colours:** `multicolour/<lid>/` has one file per colour in one frame (`base`, `lid`,
  and `logo-dpad`, `logo-ab`, `logo-screen` or `logo-body`, `logo-pink`, `logo-light`): load them
  together and let the slicer assemble them. Four filaments each, the palette of the mark: indigo
  case with a dark D-pad, fuchsia A and B and a blue screen sitting flush in its recess (about 61 min,
  19 g, 13 changes); or a dark case with the mark in indigo, fuchsia and light blue, where the
  console's bezel, screen and pad are left open so the case colour shows through (about 78 min, 22 g,
  21 changes).
- The rails have 0.1 mm of play per side. If the lid is tight, sand its long edges; if the click
  is too hard, sand the steep face of the two teeth.

## What was checked, and what was not

`build_case.py` checks itself and writes `fit_check_buttons.txt` and `fit_check_mark.txt`:

- every part is a closed solid (no non-manifold edge), in Blender and again in the exported STL
  files (every edge shared by exactly two triangles);
- a model of the board (PCB, module, sockets, LED, buttons) does not touch the base or the lid;
- a 2 x 2 x 4 mm block standing on each wired pin (blob plus bent wire) touches neither the base nor
  the lid, with the lid seated and at every point of its slide;
- a straight 4.0 mm cable clears the channel and the exit hole (the ribs aside, which are meant to
  bite 13.7 mm3 into it), and the lid at every point of its slide;
- the lid only touches the base at the two teeth, over the last 8 mm of travel, as on the siblings;
- the colour bodies of each lid do not overlap each other or the base, and keep clear of the light
  hole over the RGB LED.

`slice_check.sh` slices every file with the Bambu Studio command line (A1, 0.4 mm nozzle, 0.20mm
Standard, Generic PLA, no supports) and writes `fit_check_slicer.txt`: no warning on any of them.
Nothing was sent to a printer.

Not verified:

- **Nothing has been printed**, so the fit of the cable in the channel, how hard it is to press past
  the ribs, how well they hold, and how the 0.8 mm-deep wire channel under the lid prints (a 3.8 mm
  bridge; it leaves 1.2 mm of lid) are all unknown.
- The cable size is a design value: 4.0 mm. A 3.5 mm cable will be held less by the ribs (raise
  `RIB_P`), one over 4.2 mm will not go through the hole (raise `HOLE` and `CH_W`).
- The pin positions are from the drawing and the DevKitC-1 table, not measured on the owner's board.
  The height of a real solder joint with a wire bent over it was not measured either: 4.0 mm is
  assumed, 4.5 mm is available.
- The board numbers are the SC64 Link case's (drawing and listing photos), with the same caveats.
- The 1 mm pixels of the mark's waves and the 2 mm A and B are small; they pass the slicer but
  have not been seen printed. Over the lid's wire channel the mark's label recess leaves 0.8 mm of
  lid for a 1.5 mm strip.

## How they are made

```sh
Blender -b -P case/make_all.py      # Blender 4 or 5 (made with 5.2): STL files, fit checks, renders
case/slice_check.sh                 # optional: Bambu Studio slice of every file, nothing is printed
```

`build_case.py` is the case, with the measures and where each came from; `make_all.py` runs it once
per lid, writes the STL files and renders the pictures (WebP through `cwebp`). The mark's blocks
come from `tools/pixel_art.py`, the same that draws `brand/logo-mark.svg`, so the two stay one logo.

Game Boy Advance is a trademark of Nintendo; this project is not affiliated with Nintendo. No
Nintendo logo or wordmark is on the lids.
