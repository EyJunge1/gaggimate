import test, { after } from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'vite';
import preact from '@preact/preset-vite';
import { i18n } from '@lingui/core';
i18n.loadAndActivate({ locale: 'en', messages: {} });
const server = await createServer({
  configFile: false,
  plugins: [preact({ babel: { plugins: ['@lingui/babel-plugin-lingui-macro'] } })],
  server: { middlewareMode: true, hmr: false, watch: null },
  optimizeDeps: { noDiscovery: true },
});
after(() => server.close());
const load = path => server.ssrLoadModule('/src/pages/ShotAnalyzer/' + path + '.js');
const { calculateShotMetrics, getDelayReviewSummary } = await load(
  'services/analyzer/shotAnalysis',
);
const { getAnalysisTableResults } = await load('components/analysisTable/analysisTablePhases');
const { buildPhaseOverviewRows, findResultPhaseForTransition } = await load(
  'components/shotChart/model/phaseAnnotations',
);
test('Pump -> Bloom -> Pump uses the right stop even before a fourth phase', () => {
  const phases = ['Pump', 'Bloom', 'Pump', 'Finish'].map((name, number) => ({
    number: String(number),
    name,
    profilePhase: { name },
    profilePhaseIndex: number,
    exit: {
      reason: number === 0 ? 'Time Limit' : 'Pressure Stop',
      type: number === 0 ? 'duration' : 'pressure',
    },
  }));
  const results = { phases };
  assert.deepEqual(
    buildPhaseOverviewRows({ results }).map(row => row.phaseNumber),
    [1, 2, 3, 4],
  );
  assert.equal(
    findResultPhaseForTransition(results, { phaseName: 'Pump', phaseNumber: 2 }).exit.type,
    'pressure',
  );
  assert.equal(findResultPhaseForTransition(results, { phaseName: 'Pump' }), undefined);
  assert.equal(findResultPhaseForTransition(results, { phaseName: 'Bloom' }), phases[1]);
});
test('eligible delay maximum preserves table position irrespective of skipped tail', () => {
  const phases = [
    { delayReviewMs: 1500, delayReviewHint: true },
    { delayReviewMs: 2300, delayReviewHint: true, isFinalExecuted: true },
  ];
  for (const rows of [
    phases,
    [...phases, { skipped: true, delayReviewMs: 3000, delayReviewHint: true }],
  ]) {
    const r = getDelayReviewSummary(rows);
    assert.equal(r.delayReviewMs, 1500);
    assert.equal(r.delayReviewPhaseNumber, 1);
  }
});
for (const finalExitReason of [0, 7])
  test('brew ends at 25s, not 27.5s, exit ' + finalExitReason, () => {
    const samples = [0, 24000, 25000, 27500].map((t, i) => ({
      t,
      phaseNumber: 0,
      cp: i < 2 ? 9 : 0,
      v: [0, 34, 35, 36][i],
      wp: t / 1000,
      systemInfo: { extendedRecording: i >= 2 },
    }));
    const result = calculateShotMetrics(
      { samples, phaseTransitions: [{ phaseNumber: 0, phaseName: 'Pump' }], finalExitReason },
      { phases: [{ name: 'Pump', duration: 27, targets: [] }] },
      { scaleDelayMs: 0, sensorDelayMs: 0, isAutoAdjusted: false },
    );
    const phase = result.phases[0];
    assert.equal(phase.exit.type, finalExitReason ? 'manual' : null);
    assert.equal(phase.duration, 25);
    assert.equal(phase.stats.p.avg, 9);
    assert.equal(result.total.p.avg, 9);
    assert.equal(phase.weight, 36);
    assert.equal(result.total.weight, 36);
    assert.equal(phase.water, 25);
    const table = getAnalysisTableResults(result);
    assert.equal(table.total.water, 25);
    assert.equal(table.extendedTotal.water, 27.5);
    assert.equal(table.extendedTotal.weight, 36);
    assert.equal(table.phases.at(-1).duration, 2.5);
  });
