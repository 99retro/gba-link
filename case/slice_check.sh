#!/bin/bash
# Slices the STL files headless with the Bambu Studio command line and writes what the slicer says to
# case/fit_check_slicer.txt. Bambu Lab A1, 0.4 mm nozzle, 0.20mm Standard, Generic PLA. Prints nothing:
# no printer is contacted, the sliced files go to a temporary folder and are thrown away.
# Needs Bambu Studio and the flatten_preset.py of the impressao-3d skill (turns the system presets into
# the flat JSON files the command line takes).
set -e; cd "$(dirname "$0")/.."
S=~/.claude/skills/impressao-3d/scripts; TMP=$(mktemp -d); BS=/Applications/BambuStudio.app/Contents/MacOS/BambuStudio
python3 $S/flatten_preset.py machine "Bambu Lab A1 0.4 nozzle" $TMP/machine.json
python3 $S/flatten_preset.py process "0.20mm Standard @BBL A1" $TMP/process.json
python3 $S/flatten_preset.py filament "Generic PLA @BBL A1" $TMP/f.json
# filaments: 1 indigo, 2 dark, 3 fuchsia, 4 screen blue, 5 light blue (the colours of tools/pixel_art.py)
for n in 1 2 3 4 5; do python3 -c "
import json; j=json.load(open('$TMP/f.json')); j['filament_colour']=[('#4B3F9E','#22203A','#C43A7C','#3C4A78','#8FB8DE')[$n-1]]; json.dump(j,open('$TMP/f$n.json','w'))"; done
OUTF=case/fit_check_slicer.txt; : > $OUTF
slice() {   # slice <label> <filament ids> <files...>
  local label=$1 ids=$2; shift 2; rm -f $TMP/result.json
  "$BS" --debug 1 --load-settings "$TMP/machine.json;$TMP/process.json" \
    --load-filaments "$TMP/f1.json;$TMP/f2.json;$TMP/f3.json;$TMP/f4.json;$TMP/f5.json" ${ids:+--load-filament-ids "$ids"} \
    $([ -n "$ids" ] && echo --assemble) --arrange 1 --orient 0 --ensure-on-bed --slice 0 \
    --export-3mf out.gcode.3mf --outputdir $TMP "$@" > $TMP/log 2>&1 || { echo "$label: slicer failed" | tee -a $OUTF; tail -5 $TMP/log; return; }
  python3 - "$label" $TMP/result.json >> $OUTF <<'PY'
import json, sys
p = json.load(open(sys.argv[2]))["sliced_plates"][0]; t = p["total_predication"]; f = p["filaments"]
print("%-28s %3dm%02ds  %5.2f g  %d filament changes  warning: %s" % (sys.argv[1], t // 60, t % 60,
      sum(x["total_used_g"] for x in f), p.get("filament_change_times", 0), p["warning_message"] or "none"))
PY
  tail -1 $OUTF
}
echo "Bambu Studio $(defaults read /Applications/BambuStudio.app/Contents/Info.plist CFBundleShortVersionString), A1 0.4 nozzle, 0.20mm Standard, Generic PLA, no supports" >> $OUTF
slice "base.stl" "" docs/case/base.stl
slice "lid-buttons.stl" "" docs/case/lid-buttons.stl
slice "lid-mark.stl" "" docs/case/lid-mark.stl
slice "base + lid-buttons" "" docs/case/base.stl docs/case/lid-buttons.stl
M=docs/case/multicolour
slice "multicolour/buttons (4 col.)" "1,1,2,3,4" $M/buttons/base.stl $M/buttons/lid.stl $M/buttons/logo-dpad.stl $M/buttons/logo-ab.stl $M/buttons/logo-screen.stl
slice "multicolour/mark (4 col.)" "2,2,1,3,5" $M/mark/base.stl $M/mark/lid.stl $M/mark/logo-body.stl $M/mark/logo-pink.stl $M/mark/logo-light.stl
rm -rf $TMP
