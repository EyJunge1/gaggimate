import test from 'node:test';
import assert from 'node:assert/strict';
import { recordStream } from '../src/pages/ShotAnalyzer/services/recordStream.js';
import { observeChartResize } from '../src/components/observeChartResize.js';
test('resize burst coalesces, unmount cancels orientation and frame', () => {
  const frames = new Set(),
    timers = new Set();
  let updates = 0;
  const view = Object.assign(new EventTarget(), {
    visualViewport: new EventTarget(),
    requestAnimationFrame: f => {
      frames.add(f);
      return f;
    },
    cancelAnimationFrame: f => frames.delete(f),
    setTimeout: f => {
      timers.add(f);
      return f;
    },
    clearTimeout: f => timers.delete(f),
  });
  const dispose = observeChartResize(view, () => updates++);
  view.dispatchEvent(new Event('resize'));
  view.visualViewport.dispatchEvent(new Event('resize'));
  assert.equal(frames.size, 1);
  for (const frame of frames) frame();
  frames.clear();
  assert.equal(updates, 1);
  view.dispatchEvent(new Event('orientationchange'));
  view.dispatchEvent(new Event('resize'));
  dispose();
  view.dispatchEvent(new Event('resize'));
  assert.equal(frames.size + timers.size, 0);
});
for (const failure of ['constructor', 'start', 'async', 'render', 'none'])
  test('recording cleanup: ' + failure, async () => {
    let stopped = 0;
    const stream = { getTracks: () => [1, 2].map(() => ({ stop: () => stopped++ })) };
    const error = new Error(failure);
    class Recorder extends EventTarget {
      constructor() {
        super();
        if (failure === 'constructor') throw error;
      }
      start() {
        if (failure === 'start') throw error;
        this.state = 'recording';
        if (failure === 'async')
          setTimeout(() => this.dispatchEvent(Object.assign(new Event('error'), { error })), 0);
      }
      stop() {
        this.state = 'inactive';
        this.dispatchEvent(Object.assign(new Event('dataavailable'), { data: new Blob(['ok']) }));
        this.dispatchEvent(new Event('stop'));
      }
    }
    const result = recordStream(stream, Recorder, null, async signal => {
      if (failure === 'render') throw error;
      if (failure === 'async')
        await new Promise((_, reject) =>
          signal.addEventListener('abort', () => reject(signal.reason)),
        );
    });
    if (failure === 'none') assert.equal(await (await result).text(), 'ok');
    else await assert.rejects(result, error);
    assert.equal(stopped, 2);
  });
