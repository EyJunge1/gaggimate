# MQTT identity upgrade

The broker client ID is now GaggiMate followed by the station MAC without separators.
Update broker ACLs keyed to the old client ID before rollout. Topics, device IDs and
Home Assistant unique IDs stay unchanged in the default build.

For multiple machines use `-DGAGGIMATE_MQTT_SCOPED_DISCOVERY` on new machines
before first pairing. At most one machine per HA instance may keep the legacy IDs.
The flag prefixes boiler0Tmp, boiler0TargetTmp and mode with the underscored MAC
and an underscore. Keep the same setting on subsequent builds.

To migrate a paired machine, back up HA, note entity IDs, customizations and
automations, then stop the machine. Remove its discovery config by publishing
an empty retained payload to `<discovery-prefix>/device/<underscored-MAC>/config`.
Verify removal in HA and clear orphan registry entries for that machine only.
Start the scoped build, verify three new unique IDs and restore previous entity
names/automation references. History continuity is not guaranteed. To roll back,
repeat removal before booting the legacy build; do not run two legacy machines.
