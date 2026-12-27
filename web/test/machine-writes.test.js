import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';

const stubs = new Map([
  ['./platform.js', 'export const isApp = true'],
  ['@lingui/core/macro', 'export const t = String.raw'],
  ['@capacitor/preferences', 'export const Preferences = globalThis.preferences'],
]);
registerHooks({
  resolve(id, context, next) {
    if (!stubs.has(id)) return next(id, context);
    return { url: 'data:text/javascript,' + encodeURIComponent(stubs.get(id)), shortCircuit: true };
  },
});
const { loadMachines, machines, renameMachine, updateMachineVersion, activeMachineId } =
  await import('../src/app/machines.js');

test('concurrent rename and firmware update survive reload and a rejected write does not block the queue', async () => {
  let value = JSON.stringify({ machines: [{ id: 'a', name: 'old' }], activeId: 'a' });
  const writing = Promise.withResolvers();
  const gate = Promise.withResolvers();
  globalThis.preferences = {
    get: () => ({ value }),
    async set(entry) {
      writing.resolve();
      await gate.promise;
      value = entry.value;
    },
  };
  await loadMachines();
  const rename = renameMachine('a', 'new');
  await writing.promise;
  const update = updateMachineVersion('a', '2');
  gate.resolve();
  await Promise.all([rename, update]);
  await loadMachines();
  assert.deepEqual(machines.value, [{ id: 'a', name: 'new', version: '2' }]);
  assert.equal(activeMachineId.value, 'a');
  const set = preferences.set;
  preferences.set = () => {
    preferences.set = set;
    throw Error('full');
  };
  await Promise.all([
    assert.rejects(renameMachine('a', 'lost'), /full/),
    updateMachineVersion('a', '3'),
  ]);
  await loadMachines();
  assert.deepEqual(machines.value, [{ id: 'a', name: 'new', version: '3' }]);
});
