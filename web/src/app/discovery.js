import { signal } from '@preact/signals';

// Native mDNS browser for _gaggimate._tcp (ios/App/App/MachineDiscoveryPlugin.swift, android MachineDiscoveryPlugin.java).
let MachineDiscovery = null;

// Loads @capacitor/core lazily so the firmware bundle never includes it; never return the plugin proxy from here.
async function loadPlugin() {
  if (MachineDiscovery) return;
  const { registerPlugin } = await import('@capacitor/core');
  MachineDiscovery = registerPlugin('MachineDiscovery');
}

// Machines currently visible on the network: [{ name, host, version }].
export const discoveredMachines = /* @__PURE__ */ signal([]);
// False when the platform has no native browser (e.g. the app build running in a desktop browser).
export const discoveryAvailable = /* @__PURE__ */ signal(true);

let listeners = [];
let generation = 0;
let pending = Promise.resolve();

async function cleanup() {
  await Promise.allSettled(listeners.splice(0).map(async listener => listener.remove()));
  if (!MachineDiscovery) return;
  try {
    await MachineDiscovery.stop();
  } catch {
    // Not running or unavailable on this platform.
  }
}

export function startDiscovery() {
  const session = ++generation;
  discoveredMachines.value = [];
  pending = pending.then(async () => {
    try {
      await cleanup();
      if (session !== generation) return;
      await loadPlugin();
      if (session !== generation) return;
      listeners.push(
        await MachineDiscovery.addListener('machineFound', machine => {
          if (session !== generation) return;
          discoveredMachines.value = [
            ...discoveredMachines.value.filter(m => m.name !== machine.name),
            machine,
          ];
        }),
      );
      if (session !== generation) return;
      listeners.push(
        await MachineDiscovery.addListener('machineLost', ({ name }) => {
          if (session !== generation) return;
          discoveredMachines.value = discoveredMachines.value.filter(m => m.name !== name);
        }),
      );
      if (session !== generation) return;
      await MachineDiscovery.start();
      if (session === generation) discoveryAvailable.value = true;
    } catch {
      await cleanup();
      if (session === generation) discoveryAvailable.value = false;
    }
  });
  return pending;
}

export function stopDiscovery() {
  ++generation;
  pending = pending.then(cleanup);
  return pending;
}
