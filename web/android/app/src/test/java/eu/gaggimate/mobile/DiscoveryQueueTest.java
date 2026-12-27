package eu.gaggimate.mobile;

import static org.junit.Assert.*;
import org.junit.Test;

public class DiscoveryQueueTest {
    @Test public void lostWhileResolvingOrQueued() {
        DiscoveryQueue<String> queue = new DiscoveryQueue<>();
        queue.found("a", "old");
        assertEquals("old", queue.next());
        queue.found("b", "queued");
        queue.lost("b");
        queue.lost("a");
        queue.found("a", "new");
        assertFalse(queue.complete());
        assertEquals("new", queue.next());
        assertTrue(queue.complete());
        assertNull(queue.next());
    }

    @Test public void restartBeforeResolution() {
        DiscoveryQueue<String> queue = new DiscoveryQueue<>();
        queue.found("a", "old");
        queue.next();
        queue.clear();
        queue.found("a", "new");
        assertNull(queue.next());
        assertFalse(queue.complete());
        assertEquals("new", queue.next());
        assertTrue(queue.complete());
    }
}
