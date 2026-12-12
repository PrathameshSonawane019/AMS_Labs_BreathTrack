# BreathTrack Rev A PCBs

| Board | Editable KiCad 9 project | Existing fabrication and assembly files |
|---|---|---|
| ESP32 main controller | [BNO085_Main_Controller_CAN_RevA.kicad_pro](main-controller/BNO085_Main_Controller_CAN_RevA.kicad_pro) | [Main controller production folder](main-controller/production/) |
| Three-sensor STM32 hub | [BreathTrack_3Sensor_Hub_RevA.kicad_pro](sensor-hub/BreathTrack_3Sensor_Hub_RevA.kicad_pro) | [Sensor hub production folder](sensor-hub/production/) |

Open the `.kicad_pro` file in KiCad 9 with the standard KiCad libraries installed.
Keep the board's directory together when copying it. Each project includes its
hierarchical schematic sheets, board layout, project footprint table, JST-GH
connector footprints and their STEP models.

Each `production/` folder holds the saved Gerber and drill ZIP, bill of
materials, component positions, designator list and IPC netlist from the local
board project. These exports are preserved as supplied.

The [pin map](../../docs/hardware-pin-map.md) and
[hardware study](../../docs/rev-a-hardware-study-notes.md) describe the earlier
archived Rev A snapshot. The editable directories here contain the later saved
project files.
