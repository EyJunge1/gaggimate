import { useLayoutEffect, useRef, useState } from 'preact/hooks';

// The parent keys this hook by machine and profile, not by connection.
export function useProfileDraft(id, connected, api, createProfile, invalidate, done) {
  const [data, update] = useState(() => (id === 'new' ? createProfile() : null));
  const [saving, setSaving] = useState(false);
  const [loading, setLoading] = useState(id !== 'new');
  const [error, setError] = useState(null);
  const [saveError, setSaveError] = useState(null);
  const [attempt, setAttempt] = useState(0);
  const dirty = useRef(false);
  const revision = useRef(0);
  const pending = useRef(false);
  useLayoutEffect(
    () => () => {
      revision.current++;
      pending.current = false;
    },
    [api],
  );
  useLayoutEffect(() => {
    let current = true;
    if (id === 'new' || dirty.current) return;
    if (!connected) {
      setError('load');
      setLoading(false);
      return;
    }
    async function load() {
      setError(null);
      setLoading(true);
      try {
        const response = await api.request({ tp: 'req:profiles:load', id });
        if (response?.error || !response?.profile) throw new Error('Missing profile');
        const { profile } = response;
        if (current && !dirty.current)
          update({ ...profile, phases: Array.isArray(profile.phases) ? profile.phases : [] });
      } catch {
        if (current && !dirty.current) setError('load');
      } finally {
        if (current) setLoading(false);
      }
    }
    load();
    return () => {
      current = false;
    };
  }, [id, connected, api, attempt]);
  function setData(value) {
    dirty.current = true;
    revision.current++;
    setError(null);
    update(value);
  }
  async function onSave(profile) {
    if (pending.current) return;
    const version = revision.current;
    dirty.current = true;
    const token = Symbol();
    pending.current = token;
    setSaving(true);
    setError(null);
    try {
      const response = await api.request({ tp: 'req:profiles:save', profile });
      if (!response || response.error) throw new Error(response?.error);
      if (version !== revision.current) return;
      await invalidate();
      if (version === revision.current) done();
    } catch (cause) {
      if (pending.current === token) {
        setSaveError(cause instanceof Error ? cause : null);
        setError('save');
      }
    } finally {
      if (pending.current === token) {
        pending.current = false;
        setSaving(false);
      }
    }
  }
  return {
    data,
    setData,
    loading,
    saving,
    error,
    saveError: error === 'save' ? saveError : null,
    onSave,
    retry: () => setAttempt(n => n + 1),
  };
}
