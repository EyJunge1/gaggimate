import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';
import 'fake-indexeddb/auto';
import { openDB } from 'idb';
import { h, render } from 'preact';
import { act } from 'preact/test-utils';

registerHooks({
  resolve(id, context, next) {
    if (id === '@lingui/core/macro')
      return { url: 'data:text/javascript,export const t = String.raw', shortCircuit: true };
    if (id.endsWith('/utils/analyzerUtils')) {
      const stub = `export const getShotStorageKey = shot => shot.storageKey,
      cleanName = name => name, getProfileDisplayLabel = p => p.label,
      isProfilePinned = () => false, isShotPinnedAnywhere = shot => shot.id === '1',
      loadFromStorage = () => null;`;
      return { url: 'data:text/javascript,' + encodeURIComponent(stub), shortCircuit: true };
    }
    if (
      id.startsWith('.') &&
      !id.endsWith('.js') &&
      context.parentURL.includes('/src/pages/ShotAnalyzer/')
    )
      return next(id + '.js', context);
    return next(id, context);
  },
});
const { indexedDBService: store } = await import(
  '../src/pages/ShotAnalyzer/services/IndexedDBService.js'
);
const { notesService } = await import('../src/pages/ShotAnalyzer/services/NotesService.js');
const { libraryService } = await import('../src/pages/ShotAnalyzer/services/LibraryService.js');
const { buildImportedShot } = await import(
  '../src/pages/ShotAnalyzer/components/library/libraryImport.js'
);
const { useLibraryRefresh } = await import(
  '../src/pages/ShotAnalyzer/components/library/useLibraryPanelState.js'
);

test('v3 upgrade indexes existing shots without changing their keys or notes', async () => {
  const old = await openDB('gaggimate-analyzer', 3, {
    upgrade(db) {
      db.createObjectStore('shots', { keyPath: 'name' });
      db.createObjectStore('profiles', { keyPath: 'label' });
      db.createObjectStore('notes', { keyPath: 'id' });
    },
  });
  await old.put('shots', { name: 'old.json', samples: [{ t: 1 }], data: { samples: [{ t: 1 }] } });
  await old.put('notes', { id: 'old.json', rating: 4 });
  old.close();
  const [meta] = await store.getShotMetadata();
  assert.equal(meta.storageKey, 'old.json');
  assert.equal(meta.data, undefined);
  assert.equal(meta.samples, undefined);
  const { exportData } = await libraryService.exportItem(meta, true);
  assert.equal(exportData.samples[0].t, 1);
  assert.equal(exportData.notes.rating, 4);
  await libraryService.deleteShot(meta.storageKey, 'browser');
  assert.deepEqual(await store.getShotMetadata(), []);
  assert.equal(await store.getNotes(meta.storageKey), undefined);
  assert.equal(await store.getShot(meta.storageKey), undefined);
});

for (const importMode of ['temp', 'browser'])
  test('same filename keeps independent notes: ' + importMode, async () => {
    const file = { name: 'shot-000001.json' };
    const first = await buildImportedShot({
      file,
      importMode,
      data: { id: '1', samples: [{ t: 1 }], notes: { notes: 'first' } },
    });
    const second = await buildImportedShot({
      file,
      importMode,
      data: { id: '1', samples: [{ t: 2 }] },
    });
    assert.notEqual(first.storageKey, second.storageKey);
    assert.equal((await notesService.loadNotes(second.storageKey, importMode)).notes, '');
    assert.equal((await notesService.loadNotes(first.storageKey, importMode)).notes, 'first');
    if (importMode === 'browser') {
      const list = await libraryService.getBrowserShots();
      assert.equal(list.length, 2);
      for (const meta of list) {
        assert.equal(meta.name, file.name);
        const { exportData } = await libraryService.exportItem(meta, true);
        assert.equal(exportData.notes.notes, exportData.samples[0].t === 1 ? 'first' : '');
      }
      await store.clearAll();
      assert.deepEqual(await store.getShotMetadata(), []);
    }
  });

test('500 shots: searches, sorting and pin changes use local metadata until explicit refresh', async t => {
  const root = { childNodes: [] };
  const samples = [{ t: 1 }];
  await Promise.all(
    Array.from({ length: 500 }, (_, i) =>
      store.saveShot({
        name: 'shot-' + i,
        id: String(i),
        timestamp: i,
        samples,
        data: { samples },
      }),
    ),
  );
  const reads = t.mock.method(IDBObjectStore.prototype, 'getAll');
  const fetchIndex = t.mock.method(globalThis, 'fetch', async () => ({ status: 404, ok: false }));
  let shots, refresh, done;
  const props = {
    shotsSourceFilter: 'all',
    profilesSourceFilter: 'browser',
    shotsSort: { key: 'shotDate', order: 'desc' },
    profilesSort: { key: 'name' },
    setLoading: loading => {
      if (!loading) done.resolve();
    },
  };
  function Probe(options) {
    ({ refreshLibraries: refresh, shots } = useLibraryRefresh(options));
    return null;
  }
  const draw = changes => act(() => render(h(Probe, { ...props, ...changes }), root));
  done = Promise.withResolvers();
  draw({});
  await act(async () => {
    await done.promise;
  });
  assert.equal(shots.length, 500);
  assert.ok(shots.every(s => !('samples' in s || 'data' in s)));
  draw({ debouncedShotsSearch: 'shot-49' });
  assert.equal(shots.length, 11);
  draw({ shotsSort: { key: 'shotDate', order: 'asc' } });
  assert.equal(shots[0].id, '0');
  draw({ shotsPinnedFirst: true });
  assert.equal(shots[0].id, '1');
  assert.equal(fetchIndex.mock.callCount(), 1);
  assert.deepEqual(reads.mock.calls.map(call => call.this.name).sort(), [
    'profiles',
    'shotMetadata',
  ]);
  await act(async () => {
    await refresh();
  });
  assert.equal(fetchIndex.mock.callCount(), 2);
  render(null, root);
});
