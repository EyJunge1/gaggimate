import test from 'node:test';
import assert from 'node:assert/strict';
import { h, render } from 'preact';
import { act } from 'preact/test-utils';
import { useProfileDraft } from '../src/pages/ProfileEdit/useProfileDraft.js';
function editor() {
  const root = { childNodes: [] },
    requests = [];
  let draft,
    done = 0;
  const api = {
    request() {
      const pending = Promise.withResolvers();
      requests.push(pending);
      return pending.promise;
    },
  };
  function Probe({ id, connected }) {
    draft = useProfileDraft(
      id,
      connected,
      api,
      () => ({ label: 'New' }),
      async () => {},
      () => done++,
    );
    return null;
  }
  return {
    requests,
    get draft() {
      return draft;
    },
    get done() {
      return done;
    },
    open: (id, connected = true) => act(() => render(h(Probe, { key: id, id, connected }), root)),
  };
}
test('new and modified profiles survive reconnect, stale loads ignored', async () => {
  const e = editor();
  for (const id of ['new', 'a']) {
    e.open(id);
    if (id === 'a') {
      e.open(id, false);
      e.open(id);
      await act(async () => e.requests[1].resolve({ profile: { label: 'fresh' } }));
      await act(async () => e.requests[0].resolve({ profile: { label: 'old' } }));
      assert.equal(e.draft.data.label, 'fresh');
    }
    act(() => e.draft.setData({ label: 'dirty' }));
    const count = e.requests.length;
    e.open(id, false);
    e.open(id);
    assert.equal(e.requests.length, count);
    assert.equal(e.draft.data.label, 'dirty');
  }
});
test('load and save failures allow retry, late save cannot navigate another profile', async () => {
  const e = editor();
  e.open('a');
  for (const fail of [p => p.reject(Error()), p => p.resolve({})]) {
    await act(async () => fail(e.requests.at(-1)));
    assert.equal(e.draft.loading, false);
    assert.equal(e.draft.error, 'load');
    act(e.draft.retry);
  }
  await act(async () => e.requests.at(-1).resolve({ profile: { label: 'draft' } }));
  await act(async () => {
    const save = e.draft.onSave(e.draft.data);
    e.requests.at(-1).reject(Error());
    await save;
  });
  assert.equal(e.draft.saving, false);
  assert.equal(e.draft.error, 'save');
  assert.equal(e.draft.data.label, 'draft');
  act(() => {
    e.draft.onSave(e.draft.data);
  });
  const old = e.requests.at(-1);
  e.open('new');
  await act(async () => old.resolve({}));
  assert.equal(e.done, 0);
  await act(async () => {
    const save = e.draft.onSave(e.draft.data);
    e.requests.at(-1).resolve({});
    await save;
  });
  assert.equal(e.done, 1);
});

test('oversize and machine save errors preserve the draft and clear on retry', async () => {
  const e = editor();
  e.open('new');
  const profile = e.draft.data;
  for (const result of [new RangeError(), { error: 'Rejected' }, {}]) {
    await act(async () => {
      const save = e.draft.onSave(profile);
      const request = e.requests.at(-1);
      if (result instanceof Error) request.reject(result);
      else request.resolve(result);
      await save;
    });
    assert.equal(e.draft.data, profile);
    assert.equal(e.draft.saving, false);
    if (result instanceof Error) assert.equal(e.draft.saveError, result);
    else if (result.error) assert.equal(e.draft.saveError.message, result.error);
    else assert.equal(e.draft.saveError, null);
  }
  assert.equal(e.done, 1);
});
