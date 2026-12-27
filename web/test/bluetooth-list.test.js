import assert from 'node:assert/strict';
import test from 'node:test';
import { h, render } from 'preact';
import { act } from 'preact/test-utils';
import { useScaleData } from '../src/pages/Settings/tabs/useScaleData.js';

test('successful info without list data settles without state-driven renders', () => {
  const root = { childNodes: [] };
  const info = { saved: 'a', savedName: 'Scale' };
  const renders = [];
  function Probe({ list }) {
    renders.push(useScaleData(info, list));
    if (renders.length > 4) throw Error('render loop');
    return null;
  }
  act(() => render(h(Probe, {}), root));
  assert.equal(renders.length, 1);
  assert.equal(renders[0][0].outOfRange, true);
  act(() => render(h(Probe, {}), root));
  assert.equal(renders[1], renders[0]);
  act(() => render(h(Probe, { list: [{ uuid: 'b' }, { uuid: 'a' }] }), root));
  assert.deepEqual(renders[2][0], { uuid: 'a', saved: true });
  render(null, root);
});
