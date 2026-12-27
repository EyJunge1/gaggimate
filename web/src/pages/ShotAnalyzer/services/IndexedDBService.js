/**
 * IndexedDBService.js
 *
 * Browser-side storage for uploaded shots and profiles
 * These are temporary uploads for analysis and NOT saved to GaggiMate controller
 */

import { t } from '@lingui/core/macro';
import { openDB } from 'idb';

const DB_NAME = 'gaggimate-analyzer';
const DB_VERSION = 4;

// The original shots store is keyed by name. Keep that key for existing pins and notes,
// but expose the original filename separately for imports with a generated storage key.
function restoreShot(shot) {
  const { displayName, ...stored } = shot;
  return {
    ...stored,
    name: displayName || shot.name,
    storageKey: shot.storageKey || shot.name,
    source: 'browser',
  };
}

function shotMetadata(shot) {
  const metadata = {};
  for (const field of [
    'storageKey',
    'source',
    'id',
    'name',
    'label',
    'title',
    'fileName',
    'exportName',
    'profile',
    'profileName',
    'profileId',
    'timestamp',
    'shotDate',
    'uploadedAt',
    'duration',
    'volume',
    'rating',
    'incomplete',
  ]) {
    if (Object.hasOwn(shot, field)) metadata[field] = shot[field];
  }
  return metadata;
}

function normalizeStoredProfile(profile = {}) {
  const label = String(
    profile.label || profile.name || profile.fileName || profile.exportName || '',
  ).trim();
  if (!label) return null;

  const normalized = {
    ...profile,
    label,
    source: 'browser',
  };
  delete normalized.name;
  return normalized;
}

class IndexedDBService {
  db = null;
  _initPromise = null;

  /**
   * Initialize the database.
   * Caches the init promise to prevent concurrent openDB calls.
   */
  async init() {
    if (this.db) return this.db;
    if (this._initPromise) return this._initPromise;

    this._initPromise = openDB(DB_NAME, DB_VERSION, {
      async upgrade(db, oldVersion, newVersion, transaction) {
        if (!db.objectStoreNames.contains('shots')) {
          db.createObjectStore('shots', { keyPath: 'name' });
        }
        if (oldVersion < 4) {
          const metadata = db.createObjectStore('shotMetadata', { keyPath: 'storageKey' });
          // Backfill one record at a time; never materialize the entire sample history.
          let cursor = await transaction.objectStore('shots').openCursor();
          while (cursor) {
            await metadata.put(shotMetadata(restoreShot(cursor.value)));
            cursor = await cursor.continue();
          }
        }
        if (!db.objectStoreNames.contains('profiles')) {
          db.createObjectStore('profiles', { keyPath: 'label' });
        } else if (oldVersion < 3) {
          const existingProfiles = await transaction.objectStore('profiles').getAll();
          db.deleteObjectStore('profiles');
          const profileStore = db.createObjectStore('profiles', { keyPath: 'label' });

          existingProfiles.forEach(profile => {
            const normalizedProfile = normalizeStoredProfile(profile);
            if (normalizedProfile) profileStore.put(normalizedProfile);
          });
        }
        // v2: Dedicated notes store (same JSON format as GaggiMate API)
        if (!db.objectStoreNames.contains('notes')) {
          db.createObjectStore('notes', { keyPath: 'id' });
        }
      },
    })
      .then(db => {
        this.db = db;
        return db;
      })
      .catch(err => {
        this._initPromise = null;
        throw err;
      });

    return this._initPromise;
  }

  /**
   * Save a shot to browser storage
   * @param {Object} shot - Shot data with metadata
   */
  async saveShot(shot) {
    const db = await this.init();
    const storageKey = String(shot.storageKey || shot.name || shot.id || Date.now());

    // Add source tag and storage timestamp
    const shotWithMeta = {
      ...shot,
      name: shot.name || storageKey,
      storageKey,
      source: 'browser',
      uploadedAt: Date.now(),
    };

    const tx = db.transaction(['shots', 'shotMetadata'], 'readwrite');
    await Promise.all([
      tx
        .objectStore('shots')
        .put({ ...shotWithMeta, name: storageKey, displayName: shotWithMeta.name }),
      tx.objectStore('shotMetadata').put(shotMetadata(shotWithMeta)),
      tx.done,
    ]);
    return shotWithMeta;
  }

  async getShotMetadata() {
    const db = await this.init();
    return db.getAll('shotMetadata');
  }

  /**
   * Get a single shot by name
   * @param {string} name - Shot filename/ID
   */
  async getShot(name) {
    const db = await this.init();
    const shot = await db.get('shots', name);
    return shot && restoreShot(shot);
  }

  /**
   * Delete a shot from browser storage
   * @param {string} name - Shot filename/ID
   */
  async deleteShot(name) {
    const db = await this.init();
    const tx = db.transaction(['shots', 'shotMetadata', 'notes'], 'readwrite');
    await Promise.all([
      tx.objectStore('shots').delete(name),
      tx.objectStore('shotMetadata').delete(name),
      tx.objectStore('notes').delete(name),
      tx.done,
    ]);
  }

  /**
   * Save a profile to browser storage
   * @param {Object} profile - Profile data
   */
  async saveProfile(profile) {
    const db = await this.init();
    const normalizedProfile = normalizeStoredProfile(profile);
    if (!normalizedProfile) {
      throw new Error(t`Profile label is required for browser storage`);
    }

    // Add source tag and storage timestamp
    const profileWithMeta = {
      ...normalizedProfile,
      source: 'browser',
      uploadedAt: Date.now(),
    };

    await db.put('profiles', profileWithMeta);
    return profileWithMeta;
  }

  /**
   * Get all browser-uploaded profiles
   * @returns {Promise<Array>} List of profiles
   */
  async getAllProfiles() {
    const db = await this.init();
    const profiles = await db.getAll('profiles');

    // Ensure all have source tag
    return profiles
      .map(normalizeStoredProfile)
      .filter(Boolean)
      .map(profile => ({
        ...profile,
        source: 'browser',
      }));
  }

  /**
   * Get a single profile by label
   * @param {string} label - Profile label
   */
  async getProfile(label) {
    const db = await this.init();
    return db.get('profiles', label);
  }

  /**
   * Delete a profile from browser storage
   * @param {string} label - Profile label
   */
  async deleteProfile(label) {
    const db = await this.init();
    await db.delete('profiles', label);
  }

  /**
   * Save notes for a shot
   * @param {Object} notes - Notes object with id, rating, beanType, etc.
   */
  async saveNotes(notes) {
    const db = await this.init();
    await db.put('notes', notes);
  }

  /**
   * Get notes for a shot by ID
   * @param {string} id - Shot ID
   * @returns {Object|undefined} Notes object or undefined
   */
  async getNotes(id) {
    const db = await this.init();
    return db.get('notes', id);
  }

  /**
   * Delete notes for a shot
   * @param {string} id - Shot ID
   */
  async deleteNotes(id) {
    const db = await this.init();
    await db.delete('notes', id);
  }

  /**
   * Clear all browser storage (for reset/cleanup)
   */
  async clearAll() {
    const db = await this.init();
    const tx = db.transaction(['shots', 'shotMetadata', 'profiles', 'notes'], 'readwrite');
    await Promise.all([
      tx.objectStore('shots').clear(),
      tx.objectStore('shotMetadata').clear(),
      tx.objectStore('profiles').clear(),
      tx.objectStore('notes').clear(),
      tx.done,
    ]);
  }

  /**
   * Get storage stats
   * @returns {Object} Count of shots and profiles
   */
  async getStats() {
    const db = await this.init();
    const shotCount = await db.count('shots');
    const profileCount = await db.count('profiles');

    return {
      shots: shotCount,
      profiles: profileCount,
      total: shotCount + profileCount,
    };
  }
}

// Export singleton instance
export const indexedDBService = new IndexedDBService();
