#!/bin/sh
# VicTouch battery bridge: run this once on the Victron GX device (Cerbo GX, Ekrano, Venus GX...).
#
#   ssh root@<GX address>
#   wget -qO - https://mrdinte.github.io/victron_esp_display/cerbo/install.sh | sh
#
# It installs dbus-mqtt-devices (freakent/dbus-mqtt-devices, MIT), the community driver that
# lets the bridge add the WattCycle batteries to the GX as battery devices, and teaches it the
# extra battery values the bridge sends: cell voltages, balancing, temperatures, cycles, health
# and BMS alarms. Run it again after a big Venus OS update if the cells stop showing.
# Nothing else on the GX is changed; the bridge never sends anything that steers the chargers.
set -e
VER=0.9.0
DIR=/data/drivers/dbus-mqtt-devices-$VER
MARK="# VicTouch battery bridge paths"

[ -d /opt/victronenergy ] || { echo "This isn't a Victron GX device (Venus OS)."; exit 1; }

if [ ! -x "$DIR/bin/setup.sh" ]; then
  echo "== Installing dbus-mqtt-devices $VER"
  mkdir -p /data/drivers
  cd /data/drivers
  wget -O dbus-mqtt-devices.zip "https://github.com/freakent/dbus-mqtt-devices/archive/refs/tags/v$VER.zip"
  unzip -oq dbus-mqtt-devices.zip
  rm -f dbus-mqtt-devices.zip
  "$DIR/bin/setup.sh"
else
  echo "== dbus-mqtt-devices $VER is already installed"
fi

YML="$DIR/services.yml"
if grep -q "$MARK" "$YML"; then
  echo "== The battery paths are already there"
else
  echo "== Adding the battery paths (cells, temperatures, BMS alarms)"
  cp "$YML" "$YML.before-victouch"
  cat > /tmp/victouch-paths.yml <<'PATHS'
  __MARK__
  Soh: {format: "{} %", description: "State of health"}
  TimeToGo: {format: "{} s", description: "Time to go"}
  History/ChargeCycles: {format: "{}", description: "Charge cycles"}
  Serial: {description: "Serial number"}
  Voltages/Cell1: {format: "{} V", description: "Cell 1"}
  Voltages/Cell2: {format: "{} V", description: "Cell 2"}
  Voltages/Cell3: {format: "{} V", description: "Cell 3"}
  Voltages/Cell4: {format: "{} V", description: "Cell 4"}
  Voltages/Cell5: {format: "{} V", description: "Cell 5"}
  Voltages/Cell6: {format: "{} V", description: "Cell 6"}
  Voltages/Cell7: {format: "{} V", description: "Cell 7"}
  Voltages/Cell8: {format: "{} V", description: "Cell 8"}
  Voltages/Sum: {format: "{} V", description: "Sum of the cells"}
  Voltages/Diff: {format: "{} V", description: "Highest - lowest cell"}
  Balances/Cell1: {description: "Cell 1 balancing"}
  Balances/Cell2: {description: "Cell 2 balancing"}
  Balances/Cell3: {description: "Cell 3 balancing"}
  Balances/Cell4: {description: "Cell 4 balancing"}
  Balances/Cell5: {description: "Cell 5 balancing"}
  Balances/Cell6: {description: "Cell 6 balancing"}
  Balances/Cell7: {description: "Cell 7 balancing"}
  Balances/Cell8: {description: "Cell 8 balancing"}
  System/MinVoltageCellId: {description: "Lowest cell"}
  System/MaxVoltageCellId: {description: "Highest cell"}
  System/MOSTemperature: {format: "{} °C", description: "BMS switch temperature"}
  System/PcbTemperature: {format: "{} °C", description: "BMS board temperature"}
  System/Temperature1: {format: "{} °C", description: "Cell temperature 1"}
  System/Temperature2: {format: "{} °C", description: "Cell temperature 2"}
  Alarms/HighCellVoltage: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/LowCellVoltage: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/HighVoltage: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/LowVoltage: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/HighChargeCurrent: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/HighDischargeCurrent: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/InternalFailure: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/HighChargeTemperature: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/LowChargeTemperature: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/HighTemperature: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/LowTemperature: {description: "0 ok, 1 warning, 2 alarm"}
  Alarms/CellImbalance: {description: "0 ok, 1 warning, 2 alarm"}
  Bms/Protection1: {description: "BMS protection bits"}
  Bms/Protection2: {description: "BMS temperature protection bits"}
  Bms/Fault: {description: "BMS fault bits"}
  Bms/Warning1: {description: "BMS warning bits"}
  Bms/Warning2: {description: "BMS temperature warning bits"}
  Bms/DesignCapacity: {format: "{} Ah", description: "Design capacity"}
PATHS
  sed -i "s|__MARK__|$MARK|" /tmp/victouch-paths.yml
  # straight after "battery:", so they belong to the battery service
  sed -i '/^battery:$/r /tmp/victouch-paths.yml' "$YML"
  rm -f /tmp/victouch-paths.yml
fi

echo "== Restarting dbus-mqtt-devices"
svc -t /service/dbus-mqtt-devices 2>/dev/null || true
echo
echo "Done. Also check on the GX: Settings, Integrations, MQTT access is on."
echo "If there's no SmartShunt, pick 'WattCycle bank' as the battery monitor:"
echo "Settings, System setup, Battery monitor."
