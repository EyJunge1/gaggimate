import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';
import {
  startDiscovery,
  stopDiscovery,
  discoveredMachines,
  discoveryAvailable,
} from '../src/app/discovery.js';

const loading = Promise.withResolvers();
const ready = Promise.withResolvers();
globalThis.discoveryStub = { loading, ready };
registerHooks({
  resolve(id, context, next) {
    if (id !== '@capacitor/core') return next(id, context);
    const stub = `discoveryStub.loading.resolve(); await discoveryStub.ready.promise;
    export const registerPlugin = () => discoveryStub.plugin;`;
    return { url: 'data:text/javascript,' + encodeURIComponent(stub), shortCircuit: true };
  },
});

test('unmount during import, partial registration failure and late events', async () => {
  let starts = 0,
    removed = 0,
    found;
  const plugin = (discoveryStub.plugin = {
    start() {
      starts++;
    },
    stop() {},
    addListener(event, callback) {
      if (event === 'machineLost') throw Error('unavailable');
      found = callback;
      return {
        remove() {
          removed++;
        },
      };
    },
  });
  const start = startDiscovery();
  await loading.promise;
  const stopped = stopDiscovery();
  ready.resolve();
  await Promise.all([start, stopped]);
  assert.equal(found, undefined);
  await startDiscovery();
  assert.equal(removed, 1);
  assert.equal(discoveryAvailable.value, false);
  const late = found;
  plugin.addListener = () => ({
    remove() {
      removed++;
    },
  });
  await startDiscovery();
  late({ name: 'old' });
  assert.deepEqual(discoveredMachines.value, []);
  assert.equal(discoveryAvailable.value, true);
  assert.equal(starts, 1);
  await stopDiscovery();
  assert.equal(removed, 3);
});
