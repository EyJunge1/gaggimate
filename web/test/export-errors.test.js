import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';

const stubs = new Map([
  ['@lingui/core/macro', 'export const t = String.raw'],
  ['../app/platform.js', 'export const isApp = true'],
  ['../../../utils/download', new URL('../src/utils/download.js', import.meta.url).href],
  ['./LibraryService', 'export const libraryService = {exportItem: item => item}'],
  ['@capacitor/core', 'export const Capacitor = {isPluginAvailable: () => true}'],
  [
    '@capacitor/filesystem',
    'export const Directory = {}; export const Filesystem = globalThis.fsStub',
  ],
  ['@capacitor/share', 'export const Share = globalThis.shareStub'],
]);
registerHooks({
  resolve(id, context, next) {
    const stub = stubs.get(id);
    if (!stub) return next(id, context);
    return {
      url: stub.startsWith('file:') ? stub : 'data:text/javascript,' + encodeURIComponent(stub),
      shortCircuit: true,
    };
  },
});
const { exportLibraryItems } = await import(
  '../src/pages/ShotAnalyzer/services/LibraryExportService.js'
);

test('single and batch exports reject on write and share failures, not sheet dismissal', async () => {
  globalThis.FileReader = class {
    readAsDataURL() {
      this.result = 'data:,abc';
      this.onload();
    }
  };
  globalThis.fsStub = {
    async writeFile() {
      throw Error('disk full');
    },
  };
  globalThis.shareStub = {
    async share() {
      throw Error('Share canceled');
    },
  };
  const item = { item: { exportData: {}, filename: 'shot.json' }, isShot: true };
  for (const items of [[item], [item, item]])
    await assert.rejects(exportLibraryItems(items), /disk full/);
  fsStub.writeFile = async () => ({ uri: 'file://shot.json' });
  await exportLibraryItems([item]);
  shareStub.share = async () => {
    throw Error('cannot cancel pending operation');
  };
  await assert.rejects(exportLibraryItems([item]), /pending operation/);
});
