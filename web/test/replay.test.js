import test from 'node:test';
import assert from 'node:assert/strict';
import {
  advanceReplayDataset as advance,
  buildShotChartReplayModel as build,
} from '../src/pages/ShotAnalyzer/components/shotChart/helpers/chartReplay.js';
test('late start, temporary endpoint, early end, rewind and lazy preparation', () => {
  const data = [
    { x: 2, y: 7 },
    { x: 3, y: 9 },
  ];
  const model = build({
    shotStartSec: 0,
    maxTime: 5,
    frameDurationSec: 1 / 30,
    mainDatasets: [{ data }],
  });
  assert.equal(model.mainReplayDatasets, undefined);
  model.prepareDatasets();
  const [d] = model.mainReplayDatasets;
  assert.deepEqual(advance(d, 0), []);
  assert.deepEqual(advance(d, 2.5), [data[0], { x: 2.5, y: 8 }]);
  assert.equal(advance(d, 2.9).length, 2);
  assert.deepEqual(advance(d, 5), data);
  assert.deepEqual(advance(d, 1, true), []);
});
test('pressure retains first, extrema and last per occupied interval across skipped frames', () => {
  const data = [1, 5, 3, 0, 2, 7].map((y, i) => ({ x: i === 5 ? 600 : (i + 1) / 1000, y }));
  const m = build({
    shotStartSec: 0,
    maxTime: 600,
    frameDurationSec: 1 / 30,
    tempDatasets: [{ data, label: 'Pressure' }],
  });
  m.prepareDatasets();
  assert.deepEqual(
    advance(m.tempReplayDatasets[0], 600).map(p => p.y),
    [1, 5, 0, 2, 7],
  );
});
