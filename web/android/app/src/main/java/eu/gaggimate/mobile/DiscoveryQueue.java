package eu.gaggimate.mobile;

import java.util.LinkedHashMap;
import java.util.Map;

// Guarded by MachineDiscoveryPlugin. NSD before API 34 allows only one outstanding resolve,
// even across stop/start. Invalidate its result but wait for its callback before advancing.
final class DiscoveryQueue<T> {
    private final Map<String, T> pending = new LinkedHashMap<>();
    private String resolving;
    private boolean visible;

    void found(String name, T service) {
        pending.put(name, service);
    }

    void lost(String name) {
        pending.remove(name);
        if (name.equals(resolving)) visible = false;
    }

    void clear() {
        pending.clear();
        visible = false;
    }

    T next() {
        if (resolving != null || pending.isEmpty()) return null;
        resolving = pending.keySet().iterator().next();
        visible = true;
        return pending.remove(resolving);
    }

    boolean complete() {
        resolving = null;
        return visible;
    }
}
