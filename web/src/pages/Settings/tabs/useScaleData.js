import { useMemo } from 'preact/hooks';

export function useScaleData(connectedScale, fetchedScales) {
  return useMemo(() => {
    if (!connectedScale) {
      return [];
    }
    if (connectedScale.connected) {
      return [{ ...connectedScale, saved: true }];
    }
    const saved = connectedScale.saved;
    const scales = (fetchedScales ?? []).map(scale => ({ ...scale, saved: scale.uuid === saved }));
    if (saved && !scales.some(scale => scale.saved)) {
      // Saved but not advertising: keep it listed so it can still be forgotten.
      scales.push({
        uuid: saved,
        name: connectedScale.savedName || '',
        saved: true,
        outOfRange: true,
      });
    }
    scales.sort((a, b) => Number(b.saved) - Number(a.saved));
    return scales;
  }, [connectedScale, fetchedScales]);
}
